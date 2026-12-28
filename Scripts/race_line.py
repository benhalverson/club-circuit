"""Translate a cyclic driving policy into waypoints for the B74.2 Chaos driver.

Everything here is in Unreal centimetres and seconds. The policy is referenced
to arc length on the *original* circuit, even if a candidate shortens a corner.
"""
from bisect import bisect_right
from copy import deepcopy
import csv
import hashlib
import heapq
import json
import math
from pathlib import Path


def geometry_signature(course):
    """Fingerprint only the original UE course, independently of board edits."""
    fields = ("room", "start", "center", "gates", "rails", "dots", "jumps", "bank_width")
    if not course or not all(key in course for key in fields):
        return None
    geometry = {key: course[key] for key in fields}
    return hashlib.sha256(json.dumps(geometry, sort_keys=True).encode()).hexdigest()


def _nearest(p, a, b):
    dx, dy = b[0]-a[0], b[1]-a[1]
    t = ((p[0]-a[0])*dx + (p[1]-a[1])*dy) / max(dx*dx+dy*dy, 1e-12)
    t = max(0., min(t, 1.))
    return math.hypot(p[0]-a[0]-t*dx, p[1]-a[1]-t*dy), t


def _hull_gap(corners, half_length):
    """Signed separating distance between a convex hull and a rail in rail coordinates."""
    axes = [(1., 0.), (0., 1.)]
    for i, (x, y) in enumerate(corners):
        # Any hull edge joins two of the eight corners. Including diagonals
        # too is harmless and avoids constructing a polygon at each sample.
        axes.extend((y-b, a-x) for a, b in corners[:i])
        # When two vertices are closest, their joining vector gives the
        # Euclidean clearance. Face normals alone underestimate these gaps.
        if abs(x) > half_length and abs(y) > 5.:
            axes.append((x-math.copysign(half_length, x), y-math.copysign(5., y)))
    gap = -math.inf
    for u, v in axes:
        length = math.hypot(u, v)
        if length:
            projections = [x*u+y*v for x, y in corners]
            support = half_length*abs(u) + 5.*abs(v)
            gap = max(gap, (max(min(projections), -max(projections))-support)/length)
    return gap


# The editor rectangle is a minimum. Use the four actual projected tire
# cylinder supports if available, keeping separate front/rear and left/right.
_EDITOR_BOX = (18., 18., 13., 13.)
_EXTENTS = tuple(f"{side}_extent_cm" for side in ("front", "back", "left", "right"))


def _footprints(rows):
    if not set(rows[0]).intersection(_EXTENTS):
        return [_EDITOR_BOX] * len(rows)
    if not set(_EXTENTS) <= rows[0].keys():
        raise ValueError("Incomplete fitted tire footprint")
    boxes = []
    for row in rows:
        values = tuple(float(row[k]) for k in _EXTENTS)
        if not all(math.isfinite(x) and x > 0 for x in values):
            raise ValueError("Invalid fitted tire footprint")
        boxes.append(tuple(max(a, b) for a, b in zip(_EDITOR_BOX, values)))
    return boxes


def _cover(a, b):
    return tuple(max(x, y) for x, y in zip(a, b))


def _rail_clearance(points, yaw, rails, bound, radius, max_step, boxes):
    """Bound the full interpolated tire rectangle against each CarpetRail::Segment."""
    for rail in rails:
        for (ax, ay), (bx, by) in zip(rail, rail[1:]):
            length = math.hypot(bx-ax, by-ay)
            u, v = ((bx-ax)/length, (by-ay)/length) if length else (1., 0.)
            cx, cy = (ax+bx)/2, (ay+by)/2
            half = length/2 + .1  # 1 mm axial padding at each end, 5 cm half-width.
            # Expand the box to include the farthest tire at any heading and
            # one full sample step so even a crossing between samples is seen.
            reach = radius + max_step + max(0., bound)
            w, h = half*abs(u)+5*abs(v)+reach, half*abs(v)+5*abs(u)+reach
            left, right, top, bottom = cx-w, cx+w, cy-h, cy+h

            def corners(x, y, angle, box):
                x, y = (x-cx)*u+(y-cy)*v, (y-cy)*u-(x-cx)*v
                c, s = math.cos(angle), math.sin(angle)
                c, s = c*u+s*v, s*u-c*v
                front, back, left_side, right_side = box
                return [(x+a*c-b*s, y+a*s+b*c) for a in (-back, front) for b in (-left_side, right_side)]

            for i, (x, y) in enumerate(points):
                if not (i and left <= x <= right and top <= y <= bottom):
                    continue
                x0, y0 = points[i-1]
                angle = yaw[i-1]
                turn = math.remainder(yaw[i]-angle, math.tau)
                # Each point on the rotating tire box follows its chord up
                # to radius * turn²/8 by the linear interpolation error bound.
                # Subdivide large yaw changes to keep that error below 0.01 cm.
                n = max(1, math.ceil(abs(turn)/.05))
                error = radius*(turn/n)**2/8
                box = _cover(boxes[i-1], boxes[i])
                start = corners(x0, y0, angle, box)
                for j in range(1, n+1):
                    t = j/n
                    end = corners(x0+t*(x-x0), y0+t*(y-y0), angle+t*turn, box)
                    bound = min(bound, _hull_gap(start + end, half)-error)
                    start = end
    return bound


def _clearance(points, track, yaw, boxes):
    """Bound interpolated heading and position using the larger supports at each end of each step."""
    w, h = (length/2 for length in track["room"])
    bank = track.get("bank_width", 0.)
    free = math.inf
    if bank:
        # Chords inside the two quarter-ellipses of CarpetWallRide.cpp.
        for rise, sign in ((8*30.48, 1), (5*30.48, -1)):
            free = min(free, min((w+x)*rise + (h+sign*y)*bank for x, y in points)/math.hypot(bank, rise))
    # On the bank keep the enclosing circle for any heading between samples.
    steps = list(map(math.dist, points, points[1:]))
    max_step = max(steps)
    radius = math.hypot(max(max(f, b) for f, b, _, _ in boxes), max(max(left, right) for _, _, left, right in boxes))
    bound = free-radius-max_step/2
    dots = track.get("dots", [])

    def margin(x, y, angle, box):
        # Use the tighter rectangular tire envelope near walls and markers.
        c, s = math.cos(angle), math.sin(angle)
        front, back, left, right = box
        length, width = (front+back)/2, (left+right)/2
        # Recenter this asymmetric footprint along the car's heading axes.
        x += ((front-back)*c - (right-left)*s)/2
        y += ((front-back)*s + (right-left)*c)/2
        d = min(min(w-x, w+x+bank)-length*abs(c)-width*abs(s), h-abs(y)-length*abs(s)-width*abs(c))
        for a, b in dots:
            along = abs((a-x)*c+(b-y)*s)
            across = abs((b-y)*c-(a-x)*s)
            d = min(d, math.hypot(max(0., along-length), max(0., across-width))-15)
        return d

    # Endpoints bound both adjoining intervals. A large steering angle on
    # one turn should not pad the car for an entire straight.
    margins = [margin(x, y, angle, _cover(boxes[i], _cover(boxes[max(i-1, 0)], boxes[min(i+1, len(boxes)-1)])))
               for i, ((x, y), angle) in enumerate(zip(points, yaw))]
    # A bound using just the two end poses can lose nearly a centimetre at
    # 240 Hz. Refine the closest approaches to a dot or wall so a fast pass
    # parallel to a marker is distinguishable from a clip between samples.
    best = min(margins)
    intervals = []
    for i, step in enumerate(steps):
        turn = math.remainder(yaw[i+1]-yaw[i], math.tau)
        travel = step + abs(turn)*radius
        low = (margins[i]+margins[i+1]-travel)/2
        if low < best:
            intervals.append((low, i, 0., 1., margins[i], margins[i+1], travel, turn))
    heapq.heapify(intervals)
    while intervals:
        low, i, a, b, da, db, travel, turn = heapq.heappop(intervals)
        if low >= best-.01:  # 0.1 mm precision on the interpolated poses
            bound = min(bound, best, low)
            break
        x, y = points[i]
        dx, dy = points[i+1][0]-x, points[i+1][1]-y
        t = (a+b)/2
        mid = margin(x+t*dx, y+t*dy, yaw[i]+t*turn, _cover(boxes[i], boxes[i+1]))
        best = min(best, mid)
        for left, right, d0, d1 in ((a, t, da, mid), (t, b, mid, db)):
            # For any point on this interval the distances from the two
            # end poses sum to at most translation plus corner arc length.
            possible = (d0+d1-travel/2)/2
            if possible < best:
                heapq.heappush(intervals, (possible, i, left, right, d0, d1, travel/2, turn))
    else:
        bound = min(bound, best)
    return _rail_clearance(points, yaw, track.get("rails", []), bound, radius, max_step, boxes), max_step


def _visits(points, polygon):
    xs, ys = zip(*polygon)
    left, right, top, bottom = min(xs), max(xs), min(ys), max(ys)
    edges = list(zip(polygon, polygon[1:]+polygon[:1]))
    for i, (x, y) in enumerate(points):
        if left <= x <= right and top <= y <= bottom:
            if sum(x < ax + (y-ay)*(bx-ax)/(by-ay)
                   for (ax, ay), (bx, by) in edges if (ay > y) != (by > y)) % 2:
                yield i


def _landing_masks(rows, contacts, jumps):
    """Decode four impact bits per jump, retaining legacy center-only traces."""
    if "landing_mask" not in rows[0]:
        return None
    doubles = [j for j, jump in enumerate(jumps) if jump["type"] == "double"]
    # A wheel must be in contact to set its bit in a double's landing field.
    allowed = [sum(wheels << (4*j) for j in doubles) for wheels in range(16)]
    masks = []
    for row, wheels in zip(rows, contacts):
        mask = int(row["landing_mask"])
        if wheels not in range(16) or mask < 0 or mask & ~allowed[wheels]:
            raise ValueError("Invalid landing mask for this track or wheel contact")
        masks.append(mask)
    return masks


def audit_lap(csv_path, track):
    """Describe a measured lap on the fitted Nor-Cal jumps without scoring it.

    Areas are zero-based UE footprint indices. Contacts are the wheel mask
    at each chassis position. New traces also identify the wheels whose
    suspension traces hit inside each landing footprint. A negative clearance
    bound alone cannot establish a collision.
    """
    with csv_path.open(encoding="utf-8-sig", newline="") as stream:
        rows = list(csv.DictReader(stream))
    if len(rows) < 2:
        raise ValueError("Expected a measured lap")
    points = [(float(row["x_cm"]), float(row["y_cm"])) for row in rows]
    contacts = [int(row["contacts"]) for row in rows]
    landings = _landing_masks(rows, contacts, track["jumps"])
    yaw = [math.radians(float(row["yaw_deg"])) for row in rows]
    boxes = _footprints(rows)
    clearance, step = _clearance(points, track, yaw, boxes)
    jumps, visits = [], []
    for index, jump in enumerate(track["jumps"]):
        hits = sorted((i, area) for area, poly in enumerate(jump["areas"]) for i in _visits(points, poly))
        areas = []
        for i, area in hits:
            if not areas or area != areas[-1]:
                areas.append(area)
            visits.append((i, index))
        info = dict(type=jump["type"], areas=areas)
        jumps.append(info)
        if jump["type"] == "tabletop":
            info["deck_all_wheels_samples"] = sum(area == 1 and contacts[i] == 15 for i, area in hits)
            continue
        if jump["type"] == "double":
            # Fitted doubles export the takeoff, landing, then the gap.
            info.update(gap_samples=sum(area == 2 for _, area in hits),
                        gap_contact_samples=sum(area == 2 and bool(contacts[i]) for i, area in hits),
                        landing_contact_samples=sum(area == 1 and bool(contacts[i]) for i, area in hits),
                        touchdown_on_landing=None, touchdown_mask=None)
        info["touchdown_cm"] = None
        if not hits:
            continue
        angle = math.radians(jump["yaw"])
        x, y = jump["position"]

        def station(i):
            return (points[i][0]-x)*math.cos(angle) + (points[i][1]-y)*math.sin(angle)

        lip = min(hits, key=lambda hit: abs(station(hit[0])))[0]
        info["lip_z_cm"] = float(rows[lip]["z_cm"])
        # Match the section tests' one-foot window for wheel departure.
        air = lip
        while air < len(points) and abs(station(air)) < 30.48 and contacts[air]:
            air += 1
        if air == len(points) or abs(station(air)) >= 30.48:
            continue
        touchdown = next((i for i in range(air+1, len(points)) if contacts[i]), None)
        if touchdown is not None:
            info["touchdown_cm"] = station(touchdown)
            info["departure_sample"] = air
            info["touchdown_sample"] = touchdown
            if jump["type"] == "double":
                on_landing = (touchdown, 1) in hits
                if landings is not None:
                    # Check the first contacting sample. A later bounce onto
                    # the landing cannot rescue an initial touch on carpet.
                    info["touchdown_mask"] = (landings[touchdown] >> (4*index)) & 15
                    on_landing = on_landing and bool(info["touchdown_mask"])
                info["touchdown_on_landing"] = on_landing
    visits.sort()
    order = [j for n, (_, j) in enumerate(visits) if not n or visits[n-1][1] != j]
    return dict(visit_order=order, jumps=jumps, clearance_lower_bound_cm=clearance, max_sample_step_cm=step,
                fitted_footprint=_EXTENTS[0] in rows[0], landing_masks=landings is not None)


def verify_lap(path, gates, sectors):
    """Replay the exported lap against the finite, directed timing stripes."""
    if not gates or len(gates) != len(sectors) or not all(math.isfinite(t) and t > 0 for t in sectors):
        raise ValueError("Incomplete sector times")
    rows = []
    with path.open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.reader(stream)
        keys = next(reader, [])
        it, ix, iy = (keys.index(key) for key in ("time_s", "x_cm", "y_cm"))
        for values in reader:
            row = list(map(float, values))
            if len(row) != len(keys) or not all(map(math.isfinite, row)):
                raise ValueError("Invalid lap sample")
            if rows and not 0 < row[it]-rows[-1][0] <= .010 + 1e-12:
                raise ValueError("Gap or non-increasing lap timestamp")
            rows.append((row[it], (row[ix], row[iy])))
    if len(rows) < 3 or rows[0][0] != 0 or abs(rows[-1][0]-sum(sectors)) > 1e-4:
        raise ValueError("Trace does not cover exactly one timed lap")

    # UE exports gate endpoints left to right in forward race order. The
    # clipper has already placed the first/last samples on the timing loop.
    # Allow 0.001 cm for rounding the CSV, then snap those two sides to zero.
    hits = [(0., 0)]
    for gate, (a, b) in enumerate(gates):
        dx, dy = b[0]-a[0], b[1]-a[1]
        if not math.isfinite(math.hypot(dx, dy)) or not (dx or dy):
            raise ValueError("Invalid timing stripe")
        if gate == 0 and any(_nearest(p, a, b)[0] > .001 for _, p in (rows[0], rows[-1])):
            raise ValueError("Trace endpoints miss the timing loop")
        previous = None
        for i, (time, (x, y)) in enumerate(rows):
            side = (x-a[0])*dy - (y-a[1])*dx
            if gate == 0 and (i == 0 or i == len(rows)-1):
                side = 0.
            if previous is not None and (previous < 0) != (side < 0):
                t0, (x0, y0) = rows[i-1]
                alpha = previous/(previous-side)
                point = (x0 + alpha*(x-x0), y0 + alpha*(y-y0))
                if _nearest(point, a, b)[0] <= .001:
                    if side < 0:
                        raise ValueError(f"Reverse crossing at gate {gate}")
                    hits.append((t0 + alpha*(time-t0), gate))
            previous = side
    hits.sort()
    if [gate for _, gate in hits] != [*range(len(gates)), 0]:
        raise ValueError("Missed, duplicated or out-of-order timing gate")
    for i, duration in enumerate(sectors):
        if abs(hits[i+1][0]-hits[i][0]-duration) > 1e-4:
            raise ValueError(f"Sector {i+1} differs from the practice clock")


def _curvature(a, b, c):
    """Signed inverse circumradius, positive for a right turn in the editor."""
    cross = (b[0]-a[0])*(c[1]-b[1]) - (b[1]-a[1])*(c[0]-b[0])
    return 2*cross / max(math.dist(a, b)*math.dist(b, c)*math.dist(a, c), 1e-12)


def _blend(values, position):
    """Periodic cubic B-spline. Positive weights avoid overshooting the knots."""
    i = math.floor(position)
    t = position-i
    n = len(values)
    return (values[(i-1) % n]*(1-t)**3 + values[i % n]*(4-6*t*t+3*t**3)
            + values[(i+1) % n]*(1+3*t+3*t*t-3*t**3) + values[(i+2) % n]*t**3)/6


def _launch_speed(jump):
    # Ballistic seed aiming 20 cm past the crown. The actual tire departure,
    # airborne pitch, and landing are determined by Chaos on each trial.
    angle = math.radians(jump["lip"])
    distance = jump["gap"] + 20.
    fall = distance*math.tan(angle) + jump["height"] - jump["landing"]
    if not (0 < angle < math.pi/2 and fall > 0):
        raise ValueError("Unreachable double landing")
    # FDriver tracks horizontal speed. Flight time is sqrt(2*fall/g).
    return distance*math.sqrt(980./(2*fall))


def _interpolate(edges, arc, distance):
    i = bisect_right(arc, distance)-1
    a, b = edges[i]
    t = (distance-arc[i])/(arc[i+1]-arc[i])
    return (a[0]+t*(b[0]-a[0]), a[1]+t*(b[1]-a[1]))


class Track:
    def __init__(self, track):
        self._geometry = geometry_signature(track)
        self._unavailable = {key for key, value in track.get("board", {}).items() if value == "N/A"}
        self._references = None
        points = [tuple(p) for p in track["center"]]
        if len(points) < 4 or points[0] != points[-1]:
            raise ValueError("Expected a closed centerline from Unreal")
        self._edges = list(zip(points, points[1:]))
        self._arc = [0.]
        for a, b in self._edges:
            self._arc.append(self._arc[-1] + math.dist(a, b))
        self.length = self._arc[-1]
        if not math.isfinite(self.length) or self.length < 150:
            raise ValueError("Expected a closed carpet circuit")
        self._start = self._project(track["start"])
        # Preserve the clock's order. The timing gate need not coincide with
        # the spawn, and a sector can wrap back across station zero.
        self.gate_stations = [self.station((a[0]+b[0])/2, (a[1]+b[1])/2)
                              for a, b in track.get("gates", [])]
        self.count = max(4, round(self.length / 175.))
        n = round(self.length / 14.)
        ds = self.length/n
        self._path = [_interpolate(self._edges, self._arc, (self._start + i*ds) % self.length)
                      for i in range(n)]
        self.turns = [self._turn(self._path, round(i*n/self.count)) for i in range(self.count)]

        # A circle enclosing the editor's 18 x 13 cm half-extents. Reserve
        # one sample of margin for interpolation and path tracking. Distances
        # use actual rail chords and dots. CarpetRailGeometry.h gives the 5 cm
        # rail half-width, 0.1 cm end padding and 15 cm dot radius.
        rails = [(a, b) for rail in track.get("rails", []) for a, b in zip(rail, rail[1:])]
        dots = track.get("dots", [])
        w, h = track["room"]
        self._room = w, h
        self.bank_width = track.get("bank_width", 0.)
        self._normal = []
        self._limit = []
        for i, p in enumerate(self._path):
            a, b = self._path[i-1], self._path[(i+1) % n]
            chord = math.dist(a, b)
            if chord < 1e-6:
                raise ValueError("Centerline folds onto itself")
            self._normal.append(((a[1]-b[1])/chord, (b[0]-a[0])/chord))
            space = min(w/2-abs(p[0]), h/2-abs(p[1]),
                        min((_nearest(p, u, v)[0] - 5.1 for u, v in rails), default=math.inf),
                        min((math.dist(p, dot) - 15 for dot in dots), default=math.inf))
            # Avoid folding an offset curve back on itself at a tight apex.
            turn = abs(self._turn(self._path, i))
            self._limit.append(max(0., min(65., space-math.hypot(18, 13)-ds, .42/max(turn, 1e-9))))

        self._jumps = []
        for jump in track.get("jumps", []):
            s = self.station(*jump["position"])
            kind = jump["type"]
            launch = _launch_speed(jump) if kind == "double" else None
            self._jumps.append((s, kind, jump.get("gap", 0.), launch))

    def _project(self, p):
        (_, t), i = min((_nearest(p, a, b), i) for i, (a, b) in enumerate(self._edges))
        return self._arc[i] + t*(self._arc[i+1]-self._arc[i])

    def station(self, x, y):
        """Nearest centerline station, in race order from the saved start."""
        return (self._project((x, y)) - self._start) % self.length

    def _bank(self, path, scales, targets):
        """Try Tests/barriers.py's high route without moving the timing gates."""
        if not self.bank_width > 0:
            raise ValueError("A bank line needs the Nor-Cal wall ride")
        w, h = self._room

        def floor(x, y):
            # Photo coordinates in feet. Negative X climbs the left bank.
            width = self.bank_width/7.25 if x < 0 else 30.48
            return x*width-w/2, y*30.48-h/2

        first = round(self.station(*floor(22, 4))*len(path)/self.length)
        last = round(self.station(*floor(12.2, 28))*len(path)/self.length)
        if not 0 <= first < last < len(path):
            raise ValueError("Expected the Nor-Cal CCW bank approach and exit")
        anchors = [(13, 4), (7, 4.4), (2, 5), (-1.6, 7), (-3.6, 10), (-4, 14),
                   (-4, 19), (-4, 24), (-4, 28), (-3, 31), (-1, 34), (2.5, 35.6),
                   (5, 36), (8.15, 36), (10.5, 35.3), (12, 33)]
        # Clamp the spline to the two join points. Keep the sample count fixed
        # so a failed approach maps to the same portion of the learned policy.
        control = [path[first]]*3 + [floor(*p) for p in anchors] + [path[last]]*3
        xs, ys = zip(*control)
        curve = [(_blend(xs, i/8), _blend(ys, i/8)) for i in range(8, 8*(len(control)-2)+1)]
        edges = list(zip(curve, curve[1:]))
        arc = [0.]
        for a, b in edges:
            arc.append(arc[-1]+math.dist(a, b))
        for i in range(first+1, last):
            x, y = _interpolate(edges, arc, arc[-1]*(i-first)/(last-first))
            path[i] = x, y
            # Start near the tested wall speed, easing off before turning
            # back around the green marker. The same pace controls still apply.
            if x < floor(13, 4)[0]:
                targets[i] = (310. if y < floor(0, 28)[1] else 185.)*scales[i]

    @staticmethod
    def _turn(path, i):
        # Span roughly two wheelbases each way to suppress spline sample noise.
        return _curvature(path[i-4], path[i], path[(i+4) % len(path)])

    def initial(self):
        return {"pace": 1., "offsets": [0.]*self.count, "speeds": [1.]*self.count}

    def _reference(self, motor):
        if self.count != 64 or self._geometry is None or motor not in ("17.5", "13.5"):
            return None
        if self._references is None:
            try:
                path = Path(__file__).with_name("norcal_ccw.json")
                data = json.loads(path.read_text(encoding="utf-8"))
            except FileNotFoundError:
                data = {}
            self._references = data if isinstance(data, dict) and data.get("geometry") == self._geometry else {}
        seed = self._references.get(motor)
        if seed is not None and (not isinstance(seed, dict) or not isinstance(seed.get("setup"), dict)
                                 or seed["setup"].get("Wind T", motor) != motor):
            raise ValueError("Invalid Nor-Cal reference setup for this motor")
        return seed

    def race_seed(self, motor):
        """Return an independent starting policy and board edits for an exact course match."""
        seed = self._reference(motor)
        if seed is None:
            return None
        # The same course can have a different saved drivetrain. Open and
        # spool diffs, for example, cannot accept a gear diff's oil setting.
        setup = {k: deepcopy(v) for k, v in seed["setup"].items() if k not in self._unavailable}
        policy = self.initial() | {"reference": motor}
        if "air_pitch_deg" in seed:
            policy["air_pitch_deg"] = deepcopy(seed["air_pitch_deg"])
            self.check_pitch(policy)
        return {"policy": policy, "setup": setup}

    def comparison_line(self, motor):
        """A more forgiving line to measure the two boards on identical targets."""
        seed = self._reference(motor)
        if not seed or "comparison" not in seed:
            return None
        changes = seed["comparison"]
        if not isinstance(changes, dict) or changes.keys() - {"offsets", "speeds", "pace", "air_pitch_deg"}:
            raise ValueError("Invalid Nor-Cal comparison targets")
        # The two classes share a control path, with their own pace and
        # corner corrections. It carries no equipment or motor settings.
        if "control_line" in self._references:
            policy = self.initial() | {"reference": motor, "control_line": True}
        else:
            policy = self.race_seed(motor)["policy"]
        policy.update(deepcopy(changes))
        self.plan(policy)
        return policy

    def check_pitch(self, policy):
        if "air_pitch_deg" in policy:
            angles = policy["air_pitch_deg"]
            if (not isinstance(angles, list) or len(angles) != len(self._jumps)
                    or any(type(a) not in (int, float) or not -24 <= a <= 3 for a in angles)):
                raise ValueError("Expected a pitch cue in degrees for each jump")

    def flight_trials(self, policy):
        """Compare trigger timing during the doubles at identical approach speeds."""
        default = [-12]*len(self._jumps)
        current = policy.get("air_pitch_deg", default)
        doubles = [i for i, ramp in enumerate(self._jumps) if ramp[1] == "double"]
        proposals = []
        for low in (-18, -8, -12):
            proposals.append([low if i in doubles else cue for i, cue in enumerate(current)])
        # The final double feeds a long straight. A correction there can help
        # even when the same input at the infield doubles spoils their exits.
        if len(doubles) > 1:
            for low in (-5, -16, -9, -12):
                for i in reversed(doubles):
                    angles = current.copy()
                    angles[i] = low
                    proposals.append(angles)

        seen = {tuple(current)}
        for angles in proposals:
            if tuple(angles) in seen:
                continue
            seen.add(tuple(angles))
            trial = policy.copy()
            if angles == default:
                trial.pop("air_pitch_deg", None)
            else:
                trial["air_pitch_deg"] = angles
            yield trial

    def _reference_plan(self, motor, offsets, speeds, pace, control=False):
        seed = self._reference(motor)
        if seed is None:
            raise ValueError("Unknown motor or mismatched Nor-Cal reference geometry")
        line = self._references.get("control_line") if control else seed.get("line")
        if (not isinstance(line, list) or len(line) != 801
                or any(not isinstance(p, list) or len(p) != 3
                       or not all(isinstance(v, (int, float)) and math.isfinite(v) for v in p)
                       or not 0 < p[2] <= 1800 for p in line)):
            raise ValueError("Invalid Nor-Cal reference line")
        # Preserve the actual training commands exactly. Blending even a
        # constant spline can introduce tiny changes to the controller input.
        if pace == 1 and not any(offsets) and all(v == 1 for v in speeds):
            return [p.copy() for p in line]

        result = []
        for i, (x, y, v) in enumerate(line):
            station = i*self.count/len(line)
            shift = _blend(offsets, station)
            if shift:
                # The driven line can differ substantially from the sketch.
                # Compute its own right normal without the speed coordinate.
                a, b = line[i-1], line[(i+1) % len(line)]
                dx, dy = b[0]-a[0], b[1]-a[1]
                chord = math.hypot(dx, dy)
                if chord < 1e-6:
                    raise ValueError("Reference line folds onto itself")
                x -= shift*dy/chord
                y += shift*dx/chord
            result.append([x, y, min(1800., v*pace*_blend(speeds, station))])
        return result

    def plan(self, policy):
        """Return [world x, world y, target speed] rows for one circuit, no seam duplicate."""
        self.check_pitch(policy)
        offsets, speeds, pace = policy["offsets"], policy["speeds"], policy["pace"]
        if (len(offsets) != self.count or len(speeds) != self.count
                or not all(math.isfinite(x) for x in offsets)
                or not all(math.isfinite(v) and v > 0 for v in [pace, *speeds])):
            raise ValueError("Expected one finite offset and positive speed scale per knot")
        if "reference" in policy:
            if policy.get("bank"):
                raise ValueError("Cannot combine the learned reference with the bank route")
            return self._reference_plan(policy["reference"], offsets, speeds, pace, policy.get("control_line", False))

        n = len(self._path)
        shifts = [_blend(offsets, i*self.count/n) for i in range(n)]
        scales = [pace*_blend(speeds, i*self.count/n) for i in range(n)]
        jumps = [None]*n
        for s, kind, gap, launch in self._jumps:
            for i in range(n):
                delta = (i*self.length/n-s+self.length/2) % self.length-self.length/2
                if kind == "tabletop" and -110 <= delta <= 135:
                    jumps[i] = min(300., 205.*scales[i])
                elif kind == "drop" and -120 <= delta <= 60:
                    jumps[i] = max(260., min(650., 435.*scales[i]))
                elif kind == "double" and -145 <= delta <= gap+100:
                    # A lateral correction cannot steer the buggy in flight.
                    # Hold one offset over the jump, blending on either side.
                    weight = min(1., (delta+145)/85, (gap+100-delta)/85)
                    shifts[i] += weight*(_blend(offsets, s*self.count/self.length)-shifts[i])
                    if -135 <= delta <= gap:
                        # Learn takeoff speed in a smaller band than flat pace.
                        scale = _blend(speeds, s*self.count/self.length)
                        jumps[i] = launch*max(.93, min(1.1, 1 + .35*(scale-1) + .12*(pace-1)))

        path = []
        for (x, y), (nx, ny), shift, limit in zip(self._path, self._normal, shifts, self._limit):
            offset = min(limit, max(-limit, shift))
            path.append((x+offset*nx, y+offset*ny))
        if policy.get("bank"):
            self._bank(path, scales, jumps)

        # Lateral acceleration v²/r. The seed uses ~0.72 g, below the peak
        # 0.87 g observed at 3.1 m/s in Tests/b74_corner.py on flat carpet.
        # These are target speeds. Only the practice clock scores an attempt.
        targets = []
        for i in range(n):
            k = abs(self._turn(path, i))
            speed = min(760., math.sqrt(710./max(k, 1e-9))) * scales[i]
            targets.append(max(120., min(1350., jumps[i] if jumps[i] is not None else speed)))

        # Limit entry speed by the distance to the next slower point. Two
        # backward sweeps propagate braking across the closed circuit seam.
        brake = max(450., min(950., 650.*pace))
        for _ in range(2):
            for i in reversed(range(n)):
                j = (i+1) % n
                targets[i] = min(targets[i], math.sqrt(targets[j]**2 + 2*brake*math.dist(path[i], path[j])))
        return [[x, y, v] for (x, y), v in zip(path, targets)]
