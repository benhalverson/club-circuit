"""Flat Nor-Cal corner measurements, independent of the editor and frame rate."""
from collections import deque
from math import dist, sqrt
from typing import NamedTuple


TIRE_RADIUS_MM = 32.5
CONTACT_WINDOW_S = .025
# Six single-precision physics steps at 240 Hz can exceed 25 ms by 1.3 ns.
STEP_TOLERANCE_S = 1.e-8


def tire_clearance_mm(front, center_z_mm, axis_z):
    # A cylinder enclosing every LOD of Art/B74/wheels.py. The shoulder
    # moves down with camber even as the projected radius decreases.
    half_width_mm = 12.5 if front else 18.
    return center_z_mm-TIRE_RADIUS_MM*sqrt(max(0.,1-axis_z**2))-half_width_mm*abs(axis_z)


class PresentedSamples:
    """Keep late poses paired with their actual recorded physics step."""
    def __init__(self):
        self.pending = deque()

    def collect(self, samples, presented_time_s, mesh, hit_count, finished=False):
        # Collisions are reported per game frame. A hit in the frame that
        # flushes this queue must not rewrite the history of earlier batches.
        self.pending.extend((sample,hit_count) for sample in samples)
        while self.pending and (finished or self.pending[0][0].time <= presented_time_s):
            sample, hits = self.pending.popleft()
            yield sample, mesh if sample.time == presented_time_s else None, hits


class TrackPoint(NamedTuple):
    x_ft: float
    y_ft: float
    speed_cm_s: float
    time_s: float


class Crossing(NamedTuple):
    line_ft: float
    speed_cm_s: float
    time_s: float


class Lift(NamedTuple):
    wheel: int
    trace_lost_s: float
    visible_s: float
    clearance_mm: float


class Gate(NamedTuple):
    axis: int
    station: float
    direction: int
    low: float
    high: float

    def location(self, crossing):
        return (self.station, crossing.line_ft) if self.axis == 0 else (crossing.line_ft, self.station)

    def cross(self, a, b):
        # Interpolate the physics samples, not the next rendered frame.
        if not (a and self.direction*(a[self.axis]-self.station) < 0 <=
                self.direction*(b[self.axis]-self.station)):
            return None
        fraction = (self.station-a[self.axis])/(b[self.axis]-a[self.axis])
        point = Crossing(*(a[i]+fraction*(b[i]-a[i]) for i in (1-self.axis, 2, 3)))
        return point if self.low <= point.line_ft <= self.high else None


def line_samples(path, limit_ft):
    # Compare location by distance driven, independent of elapsed time and
    # substep count. Sample every tenth of a foot from the turn-in gate.
    station = traveled = 0.
    for a,b in zip(path,path[1:]):
        length = dist(a,b)
        if not length:
            continue
        while min(station,limit_ft) <= traveled+length:
            fraction = (min(station,limit_ft)-traveled)/length
            yield tuple(x+fraction*(y-x) for x,y in zip(a,b))
            if station >= limit_ft:
                return
            station += .1
        traveled += length


def nor_cal():
    # Entry, apex, exit approach and exit. Coordinates are measured in
    # feet from the back-left corner, just like the driving waypoints.
    return (Turn("90", (Gate(0,10,-1,2,7), Gate(1,6,1,1,7),
                        Gate(1,11,1,1,7), Gate(1,17,1,1,7))),
            Turn("hairpin", (Gate(1,31,1,1,7), Gate(0,9,1,31,40),
                             Gate(1,31,-1,9,16), Gate(1,20,-1,9,16))))


class Observation(NamedTuple):
    setup: str
    fps: int
    paced: bool
    turn: "Turn"

    @property
    def conditions(self):
        return self.fps, self.paced


def valid_exit(clean, flat_roll, *, matrix=False):
    # Only the stud comparison can use a verified roll instead of a clean exit.
    return clean or (flat_roll and not matrix)


def handling_evidence(observations):
    """Only stock/+1 pairs with matching trajectories enter this comparison."""
    matches, missing = [], []
    for corner in nor_cal():
        by_setup = {}
        for setup in ("stock","+1 mm"):
            label = f"{setup} {corner.name}"
            attempts = [o for o in observations if o.setup == setup and o.turn.name == corner.name]
            recovered = [o for o in attempts if o.turn.complete and o.turn.recoveries and not o.turn.lifted]
            rolled = [o for o in attempts if o.turn.rolled]
            pairs = [(a,b) for a in recovered for b in rolled
                     if a.conditions == b.conditions and a.turn.faster_roll(b.turn)]
            if pairs:
                by_setup[setup] = pairs
                continue
            reasons = []
            if not attempts:
                reasons.append("no matched setup pair")
            elif not any(o.turn.lifts for o in attempts):
                reasons.append("no visible lift")
            if not recovered:
                reasons.append("no clean recovery")
            if not rolled:
                reasons.append("no flat roll")
            if recovered and rolled:
                reasons.append("roll lacks a faster entry on the same line, FPS and approach")
            missing.append(f"{label} {', '.join(reasons)}")
        if len(by_setup) < 2:
            continue
        shared = set.intersection(*({a.conditions for a,_ in pairs} for pairs in by_setup.values()))
        if not shared:
            missing.append(f"{corner.name} no common FPS and approach across setups")
            continue
        for setup,pairs in by_setup.items():
            matches.append((f"{setup} {corner.name}",
                            [(a.turn.crossings[0].speed_cm_s,b.turn.crossings[0].speed_cm_s,a.fps,a.paced)
                             for a,b in pairs if a.conditions in shared]))
    return matches, missing


class Turn:
    def __init__(self, name, gates):
        self.name, self.gates = name, gates
        self.crossings = []
        self.path = []
        self.peak_roll = self.peak_slip = self.peak_gap = 0.
        self.min_load = float("inf")
        self.lifts = []
        self.lifted = False
        self.recoveries = []
        self.gaps = [None]*4
        self.down = None
        self.previous_roll = 0.
        self.last_supported_rotation = None
        self.roll_until = None
        self.rolled = False
        self.left_exit = False
        self.visible_samples = 0

    @property
    def complete(self):
        return len(self.crossings) == len(self.gates)

    def step(self, previous, point, sample, mesh):
        if self.complete or self.rolled:
            return
        gate = self.gates[len(self.crossings)]
        crossing = gate.cross(previous, point)
        if crossing:
            if not self.crossings:
                self.path.append(gate.location(crossing))
            self.crossings.append(crossing)
        if not self.crossings:
            return
        # Both runs must start and finish at the exact gates. Even one
        # extra fraction of a substep changes every station downstream.
        self.path.append(gate.location(crossing) if self.complete else point[:2])
        if self.complete and point[gate.axis] != gate.station:
            # This step supplied the exit interpolation but any measured
            # lift or rollover at its endpoint happened after the gate.
            return
        self.peak_roll = max(self.peak_roll, abs(sample.roll))
        self.min_load = min(self.min_load, *sample.load_n)
        for i in (2,3):
            if sample.load_n[i] > 0 and sample.speed > 100:
                self.peak_slip = max(self.peak_slip, abs(sample.slip_degrees[i]))

        # Do not carry a lost contact from the approach into a corner exit.
        if len(self.crossings) < 2:
            return
        exit_gate = self.gates[-1]
        if not exit_gate.low <= self.path[-1][1-exit_gate.axis] <= exit_gate.high:
            self.left_exit = True
        if self.left_exit:
            return
        # Rotation can carry the chassis through 90 degrees just after the
        # last tire loses support. Apply the same rule on the threshold
        # sample and on the approach, independent of physics step boundaries.
        supported = sample.contacts != 0 and max(sample.load_n) > 0
        outward = (sample.roll*self.previous_roll > 0 and
                   abs(sample.roll) > abs(self.previous_roll))
        self.previous_roll = sample.roll
        if not supported and self.lifted:
            # A wheel touching down cannot restart the window. Only a
            # fresh, sustained lift can qualify a new roll or recovery.
            if self.last_supported_rotation is not None:
                self.roll_until = self.last_supported_rotation + CONTACT_WINDOW_S
            self.lifted = False
        self.last_supported_rotation = sample.time if supported and outward else None
        if self.roll_until is not None and (not outward or sample.time > self.roll_until + STEP_TOLERANCE_S):
            self.roll_until = None
        if abs(sample.roll) >= 90:
            self.rolled = self.lifted or self.roll_until is not None
            return
        self.observe_lift(sample,mesh,supported)

    def observe_lift(self, sample, mesh, supported):
        if mesh is not None:
            self.visible_samples += 1
        self.peak_gap = max(self.peak_gap, *sample.wheel_bottom_mm)
        for i in range(4):
            if not supported or sample.contacts & (1 << i):
                self.gaps[i] = None
            elif self.gaps[i] is None:
                self.gaps[i] = sample.time
            elif (not self.lifted and sample.time-self.gaps[i] >= CONTACT_WINDOW_S and
                  sample.wheel_bottom_mm[i] > 3 and mesh and mesh[i] > 3):
                self.lifts.append(Lift(i, self.gaps[i], sample.time, mesh[i]))
                self.lifted = True
        if sample.contacts != 15 or min(sample.load_n) <= 0:
            self.down = None
        elif self.down is None:
            self.down = sample.time
        elif (self.lifted and sample.time-self.down >= CONTACT_WINDOW_S and mesh and
              all(abs(mm) < 3 for mm in (*sample.wheel_bottom_mm, *mesh))):
            self.recoveries.append(sample.time)
            self.lifted = False

    def line_mismatch(self, other):
        # A rollover may stop before the last gate. Require both entry and
        # apex, then compare every station reached by both runs.
        if self.name != other.name:
            return "different turns"
        if self.left_exit or other.left_exit:
            return "left the exit lane"
        if min(len(self.crossings), len(other.crossings)) < 2:
            return "missing entry or apex"
        for i,(a,b) in enumerate(zip(self.crossings, other.crossings)):
            if abs(a.line_ft-b.line_ft) > .5:
                return f"gate {i+1} offset {abs(a.line_ft-b.line_ft):.3f} ft"
        lengths = [sum(dist(a,b) for a,b in zip(path,path[1:])) for path in (self.path,other.path)]
        if self.complete and other.complete and abs(lengths[0]-lengths[1]) > .5:
            return f"length difference {abs(lengths[0]-lengths[1]):.3f} ft"
        limit_ft = min(lengths)
        for i,(p,q) in enumerate(zip(line_samples(self.path,limit_ft),line_samples(other.path,limit_ft))):
            if dist(p,q) > .5:
                return f"line offset {dist(p,q):.3f} ft at {min(.1*i,limit_ft):.3f} ft"
        return None

    def same_line(self, other):
        return self.line_mismatch(other) is None

    def pair_mismatch(self, other):
        if not all(t.complete or t.rolled for t in (self,other)):
            return "incomplete turn without a flat roll"
        reason = self.line_mismatch(other)
        if reason:
            return reason
        delta = abs(self.crossings[0].speed_cm_s-other.crossings[0].speed_cm_s)
        return f"entry speeds differ by {delta:.2f} cm/s" if delta > 5 else None

    def matched_pair(self, other):
        return self.pair_mismatch(other) is None

    def faster_roll(self, other):
        return (self.complete and bool(self.recoveries) and not self.lifted and other.rolled
                and self.same_line(other) and other.crossings[0].speed_cm_s > self.crossings[0].speed_cm_s+5)

    def report(self):
        entry, exit_gate = self.crossings[0], self.crossings[-1]
        end = "roll" if self.rolled else f"{exit_gate.speed_cm_s:.1f} cm/s {exit_gate.time_s-entry.time_s:.4f} s"
        return (f"{entry.speed_cm_s:.1f}→{end} "
                f"roll={self.peak_roll:.3f}° loadedRearSlip={self.peak_slip:.2f}° "
                f"minLoad={self.min_load:.3f}N exitGap={self.peak_gap:.2f}mm "
                f"visibleSamples={self.visible_samples} lifts={self.lifts} recovered={self.recoveries}")
