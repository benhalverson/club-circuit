"""Flat Nor-Cal corner measurements, independent of the editor and frame rate."""
from math import dist
from typing import NamedTuple


class Crossing(NamedTuple):
    line_ft: float
    speed: float
    time: float


class Gate(NamedTuple):
    axis: int
    station: float
    direction: int
    low: float
    high: float

    def cross(self, a, b):
        # Interpolate the physics samples, not the next rendered frame.
        if not (a and self.direction*(a[self.axis]-self.station) < 0 <=
                self.direction*(b[self.axis]-self.station)):
            return None
        fraction = (self.station-a[self.axis])/(b[self.axis]-a[self.axis])
        point = Crossing(*(a[i]+fraction*(b[i]-a[i]) for i in (1-self.axis, 2, 3)))
        return point if self.low <= point.line_ft <= self.high else None


def line_samples(path):
    # Compare location by distance driven, independent of elapsed time and
    # substep count. Sample every tenth of a foot from the turn-in gate.
    station = traveled = 0.
    for a,b in zip(path,path[1:]):
        length = dist(a,b)
        while station < traveled+length:
            fraction = (station-traveled)/length
            yield tuple(x+fraction*(y-x) for x,y in zip(a,b))
            station += .1
        traveled += length


def nor_cal():
    # Entry, apex, exit approach and exit. Coordinates are measured in
    # feet from the back-left corner, just like the driving waypoints.
    return (Turn("90", (Gate(0,10,-1,2,7), Gate(1,6,1,1,7),
                        Gate(1,11,1,1,7), Gate(1,17,1,1,7))),
            Turn("hairpin", (Gate(1,31,1,1,7), Gate(0,9,1,31,40),
                             Gate(1,31,-1,9,16), Gate(1,20,-1,9,16))))


class Turn:
    def __init__(self, name, gates):
        self.name, self.gates = name, gates
        self.crossings = []
        self.path = []
        self.peak_roll = self.peak_slip = self.peak_gap = 0.
        self.min_load = float("inf")
        self.lifts = []
        self.recoveries = []
        self.gaps = [None]*4
        self.down = None
        self.rolled = False
        self.left_exit = False

    @property
    def complete(self):
        return len(self.crossings) == len(self.gates)

    @property
    def lifted(self):
        return len(self.lifts) > len(self.recoveries)

    def step(self, previous, point, sample, mesh):
        if self.complete or self.rolled:
            return
        crossing = self.gates[len(self.crossings)].cross(previous, point)
        if crossing:
            self.crossings.append(crossing)
        if not self.crossings:
            return
        self.path.append(point[:2])
        self.peak_roll = max(self.peak_roll, abs(sample.roll))
        self.min_load = min(self.min_load, *sample.load_n)
        for i in (2,3):
            if sample.load_n[i] > 0 and sample.speed > 100:
                self.peak_slip = max(self.peak_slip, abs(sample.slip_degrees[i]))

        # Do not carry a lost contact from the approach into a corner exit.
        if len(self.crossings) < 2:
            return
        exit_gate = self.gates[-1]
        if not exit_gate.low <= point[1-exit_gate.axis] <= exit_gate.high:
            self.left_exit = True
        if self.left_exit:
            return
        if abs(sample.roll) >= 90:
            self.rolled = self.lifted
            return
        self.observe_lift(sample,mesh)

    def observe_lift(self, sample, mesh):
        self.peak_gap = max(self.peak_gap, *sample.wheel_bottom_mm)
        supported = max(sample.load_n) > 0
        for i in range(4):
            if not supported or sample.contacts & (1 << i):
                self.gaps[i] = None
            elif self.gaps[i] is None:
                self.gaps[i] = sample.time
            elif (not self.lifted and sample.time-self.gaps[i] >= .025 and
                  sample.wheel_bottom_mm[i] > 3 and mesh and mesh[i] > 3):
                self.lifts.append((i, self.gaps[i], mesh[i]))
        if sample.contacts != 15 or min(sample.load_n) <= 0:
            self.down = None
        elif self.down is None:
            self.down = sample.time
        elif (self.lifted and sample.time-self.down >= .025 and mesh and
              all(abs(mm) < 3 for mm in (*sample.wheel_bottom_mm, *mesh))):
            self.recoveries.append(sample.time)

    def same_line(self, other):
        # A rollover may stop before the last gate. Require both entry and
        # apex, then compare every station reached by both runs.
        if self.left_exit or other.left_exit or self.name != other.name:
            return False
        if min(len(self.crossings), len(other.crossings)) < 2:
            return False
        if any(abs(a.line_ft-b.line_ft) > .5 for a,b in zip(self.crossings, other.crossings)):
            return False
        a,b = list(line_samples(self.path)),list(line_samples(other.path))
        if self.complete and other.complete and abs(len(a)-len(b)) > 5:
            return False
        return all(dist(p,q) <= .5 for p,q in zip(a,b))

    def matched_pair(self, other):
        return (self.complete and other.complete and self.same_line(other)
                and abs(self.crossings[0].speed-other.crossings[0].speed) <= 5)

    def faster_roll(self, other):
        return (self.complete and bool(self.recoveries) and not self.lifted and other.rolled
                and self.same_line(other) and other.crossings[0].speed > self.crossings[0].speed+5)

    def report(self):
        entry, exit_gate = self.crossings[0], self.crossings[-1]
        return (f"{entry.speed:.1f}→{exit_gate.speed:.1f} cm/s {exit_gate.time-entry.time:.4f} s "
                f"roll={self.peak_roll:.3f}° loadedRearSlip={self.peak_slip:.2f}° "
                f"minLoad={self.min_load:.3f}N exitGap={self.peak_gap:.2f}mm "
                f"lifts={self.lifts} recovered={self.recoveries}")
