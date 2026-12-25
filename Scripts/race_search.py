"""Seeded, episode-by-episode policy search against the Unreal lap clock.

A proposal changes either the path/speed profile or a physical setup adjustment.
The reward is signed course progress until a clean lap exists, then lap time.
Validation uses fresh starts and never feeds times back into the search.
"""
from dataclasses import dataclass
from math import isfinite
from random import Random
from statistics import median

from race_setup import FRONT_BARS, norcal_prep, pill_grid, screening, starting_edits


MOTOR_CLASSES = ("17.5", "13.5")


def _study_motor(board, initial, requested):
    """A motor class applies to every lap, including the saved-setup controls."""
    saved = board.get("Wind T")
    if requested is not None and requested not in MOTOR_CLASSES:
        raise ValueError("Select a 17.5T or 13.5T motor")
    if initial is None:
        return requested or saved

    # Winners have a fitted board. Older checkpoints have only edits and a
    # fingerprint of the original board, so no wind edit means the saved motor.
    setup = initial["setup"]
    fitted = initial.get("board", {})
    previous = setup.get("Wind T", fitted.get("Wind T", initial.get("motor", saved)))
    if (previous != fitted.get("Wind T", previous) or previous != initial.get("motor", previous)
            or (previous != saved and previous not in MOTOR_CLASSES)
            or (requested is not None and requested != previous)):
        raise ValueError("Resume file uses a different or inconsistent motor class")
    return previous


# B74Fields edit keys, steps around the saved setting and mechanical limits.
# Equal deltas on both sides preserve intentional left/right asymmetry.
_ADJUSTMENTS = (
    (("Pinion T",), 1, 15, 40),
    (("Front shock Oil wt",), 2.5, 5, 150),
    (("Rear shock Oil wt",), 2.5, 5, 150),
    (("Front diff oil",), 5, 1, 200),
    (("Rear diff oil",), 5, 1, 200),
    (("FL Inner stack mm", "FR Inner stack mm"), 1, 0, 3),
    (("Front bar mm",), .1, 1.3, 2.1),
    (("Rear bar mm",), .1, 0, 2.5),
    (("FL Toe trim °", "FR Toe trim °"), .2, -12, 12),
    (("RL Toe trim °", "RR Toe trim °"), .2, -4, 4),
    (("Offset mm",), .5, -4.1, .88),
    (("Front shock Tower hole",), 1, 1, 3),
    (("Rear shock Tower hole",), 1, 1, 3),
    (("Front shock Arm (1=A)",), 1, 1, 2),
    (("Rear shock Arm (1=A)",), 1, 1, 3),
    (("RL Inner hole", "RR Inner hole"), 1, 1, 3),
    (("FL Rack hole", "FR Rack hole"), 1, 1, 2),
    (("FL Caster block °", "FR Caster block °"), 1, 8, 10),
    (("Left EPA %", "Right EPA %"), 3, 80, 100),
)
_CAMBER_PAIR = {"Front camber delta deg": "-2", "Rear camber delta deg": "-2"}


def _adjustments(board):
    # Change one board field per comparison, always retaining the saved
    # choice as a possible reversion. These tires change cornering response.
    for key, values in (("Brake EPA %", ("90", "100")),
                        ("Throttle EPA %", ("95", "90", "100")),
                        ("Front insert", ("Closed cell",)),
                        ("Rear insert", ("Closed cell",)),
                        ("Rear tread", ("Mini Dart yellow U6835",))):
        saved = board.get(key)
        if saved in (None, "N/A", "?"):
            continue
        alternatives = [{key: v} for v in values if v != saved]
        if alternatives:
            yield (key,), [{}] + alternatives
    if board.get("Center drive") in ("Slipper", "Decoupled"):
        other = "Slipper" if board["Center drive"] == "Decoupled" else "Decoupled"
        yield ("Center drive",), [{}, {"Center drive": other}]
        key = "Turns from locked"
        if board.get(key) not in (None, "N/A"):
            yield (key,), [{}] + [{key: t} for t in ("0.5", "0.625", "0.75") if board[key] != t]

    # Use the board's axle solver to change both turnbuckles or collars.
    # These are *changes* from the saved measurements, not absolute readings.
    for field, adjuster, deltas in (
            ("camber delta deg", "link", ("-1", "-2", "0.5", "-3")),
            ("height delta mm", "collar", ("-0.5", "0.5", "-1", "1"))):
        for axle in ("Front", "Rear"):
            if all(f"{axle[0]}{side} {adjuster}" in board for side in ("L", "R")):
                key = f"{axle} {field}"
                yield (key,), [{}] + [{key: d} for d in deltas]

    # The run snapshot names the stud spacers differently from the edit API.
    # '?' bars use the simulator's reference demand (B74Geometry::BarScale).
    reference = {"Front bar mm": "1.7", "Rear bar mm": "1.9"}
    for keys, step, low, high in _ADJUSTMENTS:
        values = []
        for key in keys:
            raw = board.get(key.replace(" Inner stack mm", " spacers"), "N/A")
            if raw == "?":
                raw = reference.get(key, "N/A")
            if raw == "N/A":
                break
            values.append(float(raw.removesuffix("K")))
        if len(values) != len(keys):
            continue
        suffix = "K" if keys[0].endswith("diff oil") else ""
        options = [{}]  # No override always means the actual saved value.
        for delta in (-step, step, -2*step, 2*step):
            changed = [round(value + delta, 10) for value in values]
            if all(low <= value <= high for value in changed):
                options.append({k: f"{v:.12g}{suffix}" for k, v in zip(keys, changed)})
        if len(options) > 1:
            yield keys, options


def _clamp(value, low, high):
    return min(high, max(low, value))


def _apex(policy, turns, shift):
    # Signed curvature relative to entry and exit, two knots upstream and
    # downstream. Positive means a right turn. This shifts inward at the
    # apex and outward at entry/exit, including linked opposite turns.
    offsets = []
    for i, turn in enumerate(turns):
        adjacent = (turns[i-2] + turns[(i+2) % len(turns)]) * .5
        direction = _clamp(100*(turn-adjacent), -1, 1)
        offsets.append(_clamp(policy["offsets"][i] + shift*direction, -65, 65))
    return policy | {"offsets": offsets}


def _move(policy, knot, *, shift=0, speed=0, pace=0):
    # Move entry/exit outward for an inward apex. Blend the speed change
    # upstream so the controller has braking distance before the problem.
    offsets, speeds = policy["offsets"][:], policy["speeds"][:]
    for j, weight in enumerate((-.55, .1, 1, .1, -.55)):
        i = (knot + j - 2) % len(offsets)
        offsets[i] = _clamp(offsets[i] + shift*weight, -65, 65)
        speeds[i] = _clamp(speeds[i] + speed*(.5, 1, 1, .5, .15)[j], .7, 1.4)
    return policy | {"offsets": offsets, "speeds": speeds,
                     "pace": _clamp(policy["pace"] + pace, .7, 1.65)}


@dataclass
class _Attempt:
    policy: dict
    setup: dict
    result: dict

    @property
    def clean(self):
        t = self.result.get("seconds")
        return self.result["valid"] and t is not None and isfinite(t) and t > 0

    def rank(self):
        if self.clean:
            return 1, -self.result["seconds"]
        return 0, self.result["progress"], self.result.get("fraction", 0)


def _knot(track, best, history, rng):
    """Target bends in sectors with the largest observed time still available."""
    weights = [abs(t) + .0005 for t in track.turns]
    times = best.result["sectors"]
    gates = track.gate_stations
    if times and len(times) == len(gates):
        for i, start in enumerate(gates):
            span = (gates[(i+1) % len(gates)] - start) % track.length
            fastest = min(a.result["sectors"][i] for a in history if a.clean)
            # Keep exploring every sector even when all times match.
            for j in range(track.count):
                if (j*track.length/track.count - start) % track.length < span:
                    weights[j] *= 1 + 20*(times[i] - fastest)/times[i]
    return rng.choices(range(track.count), weights=weights)[0]


def _recover(track, attempt, n, rng):
    """Probe the failed approach from both sides, including faster jump entries."""
    location = attempt.result.get("fraction", attempt.result["progress"])
    knot = round(location * track.count) % track.count
    policy = attempt.policy
    if n == 0:
        return _move(policy, knot, speed=-.17)
    if n == 1:
        return _move(policy, knot, pace=-.12)
    if n == 2:
        return _move(policy, knot, speed=.15)
    if n in (3, 4):
        return _move(policy, knot, shift=28 if n == 3 else -28, speed=-.1)
    return _move(policy, knot + rng.choice((-1, 0, 0, 1)),
                 shift=rng.uniform(-50, 50), speed=rng.uniform(-.3, .2),
                 pace=rng.uniform(-.16, .1))


def _options(setup, adjustment):
    keys, options = adjustment
    fixed = {k: v for k, v in setup.items() if k not in keys}
    return [fixed | option for option in options if (fixed | option) != setup]


def _combine_sectors(track, base, attempts, owner):
    """Build targets for another full trial, never a clock time from mixed laps."""
    usable = [base] + [a for a in attempts if a.clean]
    n = len(track.gate_stations)
    if n < 2 or any(len(a.result["sectors"]) != n for a in usable):
        return None

    def cost(a, sector):
        times = a.result["sectors"]
        # A late braking point can simply push the lost time into the next turn.
        return times[sector] + .40*times[(sector+1) % n] + .15*times[sector-1]

    donor = [min(usable, key=lambda a: cost(a, i)) for i in range(n)]
    return base.policy | {
        key: [donor[i].policy[key][j] for j, i in enumerate(owner)] for key in ("offsets", "speeds")
    }


def _race_line_trials(track, base, history, rng):
    """Learn from several corners in one rollout at a fixed motor and hardware fit."""
    gates = track.gate_stations
    if not gates:
        return
    owner = [min(range(len(gates)), key=lambda i: (j*track.length/track.count-gates[i]) % track.length)
             for j in range(track.count)]
    start = len(history)
    for _ in range(4):
        moves = []
        for sector in range(len(gates)):
            keys = [j for j, i in enumerate(owner) if i == sector]
            if not keys:
                continue
            knot = rng.choices(keys, [abs(track.turns[j]) + .0005 for j in keys])[0]
            moves.append((knot, rng.uniform(-12, 12), rng.uniform(-.09, .09)))
        for sign in (-1, 1):
            trial = base.policy
            for knot, shift, speed in moves:
                trial = _move(trial, knot, shift=sign*shift, speed=sign*speed)
            yield trial, base.setup, "explore"
    merged = _combine_sectors(track, base, history[start:], owner)
    if merged:
        yield merged, base.setup, "crossover"


def _shared_targets(track, original, history):
    """Give the saved setup a measured comparison when the fast targets are marginal."""
    if not original.clean or not original.setup:
        return
    # Both cars get the same jump cues, even on a resumed search.
    if hasattr(track, "comparison_line"):
        shared = track.comparison_line(original.policy["reference"])
        if shared:
            yield shared, {}, "control"
            if history[-1].clean:
                yield shared, original.setup, "paired"
                if history[-1].clean:
                    return
    if history[0].clean:
        return
    # Avoid scaling the whole lap down, which can leave a car short on
    # the doubles. Keep the approach and flight targets at their trained speeds.
    if track.count != 64:
        return
    for scale in (.965, .94, .91):
        speeds = [v if k in (21, 22, 23, 27, 28, 56, 57, 58) else v*scale
                  for k, v in enumerate(original.policy["speeds"])]
        safer = original.policy | {"speeds": speeds}
        yield safer, {}, "control"
        if history[-1].clean:
            yield safer, original.setup, "paired"
            if history[-1].clean:
                return


def _local_trials(track, history, rng, *, fine=False):
    """Compare both sides of one corner, then adjust braking on the best line."""
    base = max(history, key=_Attempt.rank)
    if base.clean:
        knot = _knot(track, base, history, rng)
    else:
        location = base.result.get("fraction", base.result["progress"])
        knot = round(location * track.count) % track.count
    step = rng.uniform(1.5, 5.) if fine else rng.uniform(4., 16.)
    for delta in (step, -step):
        yield _move(base.policy, knot, shift=delta), base.setup, "line"
    base = max(history, key=_Attempt.rank)
    speed = rng.uniform(.012, .04) if fine else rng.uniform(.035, .11)
    for delta in (speed, -speed):
        yield _move(base.policy, knot, speed=delta), base.setup, "sector"


def _refine(track, adjustments, history, rng, board):
    """Keep the observed jump entries while testing the board and nearby turns."""
    # Try both approach speeds before changing any hardware. The faster
    # reference needs much smaller steps than a first drive on the sketch.
    original = history[-1]
    for scale in (1.015, .98, .95):
        yield original.policy | {"pace": original.policy["pace"]*scale}, original.setup, "pace"
    yield from _shared_targets(track, original, history)
    # Include a seeded line and braking experiment even on a short restart.
    yield from _local_trials(track, history, rng, fine=True)
    # Hold every other board setting and the entire guide constant. Include
    # the incumbent's measured run when comparing the nine fitted diameters.
    if any(keys == ("Front bar mm",) for keys, _ in adjustments):
        for diameter in FRONT_BARS:
            yield original.policy, original.setup | {"Front bar mm": diameter}, "front-bar"

    def experiments():
        yield from screening(board, original.setup)
        for edits in pill_grid(board, full=True):
            yield "pills", original.setup | edits

    scans = experiments()
    for _ in range(12):
        probe = next(scans, None)
        if probe:
            label, setup = probe
            yield original.policy, setup, label
    if original.clean and hasattr(track, "flight_trials"):
        for policy in track.flight_trials(original.policy):
            yield policy, original.setup, "flight"

    # Undo one hardware change at a time. Preserve each clean improvement
    # so the eventual setup need only include changes that help together.
    for keys, _ in adjustments:
        best = max(history, key=_Attempt.rank)
        if any(k in best.setup for k in keys):
            yield best.policy, {k: v for k, v in best.setup.items() if k not in keys}, "revert"

    cycle = 0
    while True:
        for _ in range(16):
            probe = next(scans, None)
            if not probe:
                break
            label, setup = probe
            yield original.policy, setup, label
        base = max(history, key=_Attempt.rank)
        if not base.clean:
            # Try local repairs before falling back to the generic path on
            # a different saved board with the same course and wind.
            if cycle == 6:
                yield track.initial(), {}, "recover"
            else:
                yield _recover(track, base, cycle, rng), base.setup, "recover"
        elif cycle % 4 == 0 and base.policy.get("reference"):
            yield from _race_line_trials(track, base, history, rng)
        else:
            yield from _local_trials(track, history, rng)
        if adjustments:
            base = max(history, key=_Attempt.rank)
            choices = _options(base.setup, adjustments[cycle % len(adjustments)])
            if cycle >= len(adjustments):
                rng.shuffle(choices)
            for setup in choices[:2]:
                yield base.policy, setup, "setup"
        cycle += 1


def _straight(track, history):
    # Corner-weighted moves rarely touch the long opening straight. Test
    # extra throttle there while leaving the last three knots for braking.
    end = next((i for i, turn in enumerate(track.turns) if abs(turn) >= .0002), 0)
    if end < 6:
        return
    base = max(history, key=_Attempt.rank)
    for scale in (1.1, 1.15, 1.22, 1.35):
        speeds = base.policy["speeds"][:]
        speeds[:end-3] = [min(1.4, v*scale) for v in speeds[:end-3]]
        yield base.policy | {"speeds": speeds}, base.setup, "straight"


def _clearance(track, history):
    # A close cut can work on the tuned buggy and clip a dot on the original
    # one. Locate the first such cut in a fresh training run, then ease off
    # the apex offset. Try each target on both boards for a fair comparison.
    best = max(history, key=_Attempt.rank)
    if not best.setup:
        return
    yield best.policy, {}, "control"
    control = history[-1].result
    if control["valid"] or control.get("reason") != "Barrier clearance":
        return
    knot = round(control.get("fraction", control["progress"]) * track.count) % track.count
    for step in (.25, .5, .75):
        offsets = best.policy["offsets"][:]
        offsets[knot] *= 1-step
        offsets[(knot+1) % track.count] *= 1-.3*step
        policy = best.policy | {"offsets": offsets}
        yield policy, best.setup, "clearance"
        if history[-1].clean:
            yield policy, {}, "control"


def _proposals(track, adjustments, history, rng):
    resumed = len(history) > 1 and history[-1].clean and history[-1] != history[0]
    if resumed:
        yield from _straight(track, history)
        # A new straight speed can change the preferred gearing.
        for adjustment in adjustments:
            if adjustment[0] == ("Pinion T",):
                best = max(history, key=_Attempt.rank)
                for setup in _options(best.setup, adjustment):
                    yield best.policy, setup, "setup"
        yield from _clearance(track, history)
        # Revert each change in turn. A setting that helped a slower line
        # can be unnecessary once the speed targets have changed.
        best = max(history, key=_Attempt.rank)
        for keys, _ in adjustments:
            if any(k in best.setup for k in keys):
                yield best.policy, {k: v for k, v in best.setup.items() if k not in keys}, "revert"

    bank = getattr(track, "bank_width", 0) > 0
    if bank:
        yield history[0].policy | {"bank": True}, {}, "bank"

    # Test a mirrored pair around the same incumbent before choosing the next
    # parent. A change to either member can win on its own merits.
    stalled = 0
    while not any(a.clean for a in history):
        best = max(history, key=_Attempt.rank)
        if adjustments and stalled % 6 == 5:
            # Give a persistently blocked line a hardware alternative too.
            options = _options(best.setup, adjustments[(stalled//6) % len(adjustments)])
            yield best.policy, rng.choice(options), "setup"
        else:
            yield _recover(track, best, stalled, rng), best.setup, "recover"
        stalled = 0 if history[-1].rank() > best.rank() else stalled + 1

    # Probe the two axles together once. The separate moves below can
    # retain the response of one axle and reverse the other.
    if _CAMBER_PAIR.keys() <= {keys[0] for keys, _ in adjustments}:
        base = max(history, key=_Attempt.rank)
        yield base.policy, base.setup | _CAMBER_PAIR, "setup"

    # Try a coordinated line before tuning isolated turns. If a tighter
    # line loses clearance, back off halfway to the last clean one.
    base = max(history, key=_Attempt.rank)
    previous = 0
    for strength in (24, 44, 60):
        yield _apex(base.policy, track.turns, strength), base.setup, "line"
        if not history[-1].clean:
            yield _apex(base.policy, track.turns, (previous+strength)/2), base.setup, "line"
            break
        previous = strength

    # Find a useful envelope quickly. If acceleration loses a corner, keep
    # the straight-line gain and take speed out of that approach first.
    step = .12
    for _ in range(5):
        best = max(history, key=_Attempt.rank)
        if best.policy["pace"] >= 1.65:
            break
        yield _move(best.policy, 0, pace=step), best.setup, "pace"
        if not history[-1].clean:
            yield _recover(track, history[-1], 0, rng), best.setup, "recover"
        if history[-1].rank() <= best.rank():
            step *= .5

    if bank:
        best = max(history, key=_Attempt.rank)
        alternate = not best.policy.get("bank", False)
        yield best.policy | {"bank": alternate}, best.setup, "bank"

    cycle = 0
    while True:
        best = max(history, key=_Attempt.rank)
        if adjustments:
            choices = _options(best.setup, adjustments[cycle % len(adjustments)])
            if cycle >= len(adjustments):
                rng.shuffle(choices)
            for setup in choices[:2]:
                yield best.policy, setup, "setup"

        best = max(history, key=_Attempt.rank)
        knot = _knot(track, best, history, rng)
        sign = 1 if track.turns[knot] > 0 else -1
        shift = sign * rng.uniform(14, 40)
        for delta in (shift, -shift):
            yield _move(best.policy, knot, shift=delta), best.setup, "line"

        best = max(history, key=_Attempt.rank)
        if cycle % 3 == 2 and best.policy["pace"] < 1.65:
            yield _move(best.policy, 0, pace=rng.uniform(.025, .085)), best.setup, "pace"
        else:
            yield _move(best.policy, knot, speed=rng.uniform(.06, .17)), best.setup, "sector"
        if not history[-1].clean:
            yield _recover(track, history[-1], 0, rng), best.setup, "recover"
        cycle += 1


def _validate(history, evaluate, repeats, initial):
    # The saved car on the exact same target line isolates a setup change.
    # Reuse identical control groups, never a lap seen during training.
    candidates = [(history[0].policy, {})]
    controls = [0]
    # Keep the previous result as a finalist on a warm start. Always rerun
    # its validation stints, even if it lost the single-lap ranking.
    incumbent = None
    if initial and (initial["policy"], initial["setup"]) != candidates[0]:
        incumbent = len(candidates)
        candidates.append((initial["policy"], initial["setup"]))
        controls.append(None)
    ordered = sorted(history, key=_Attempt.rank, reverse=True)
    for trial in ordered:
        pair = trial.policy, trial.setup
        if pair in candidates:
            continue
        candidates.append(pair)
        controls.append(None)
        if len(candidates) == 3:
            break
    if initial:
        # A single clean training lap on the saved board can still fail
        # a repeated start. Retain a separate shared fallback in that case.
        measured = [a.policy for a in history if a.clean and not a.setup]
        common = next((a for a in ordered if a.clean and a.setup and a.policy in measured
                       and all(a.policy != p for p, s in candidates if s)), None)
        if common:
            candidates.append((common.policy, common.setup))
            controls.append(None)
    for i, (policy, _) in enumerate(candidates[:]):
        saved = policy, {}
        if saved not in candidates:
            controls.append(len(candidates))
            candidates.append(saved)
        controls[i] = candidates.index(saved)

    runs = [[] for _ in candidates]
    for variant in range(repeats):
        for i, (policy, setup) in enumerate(candidates):
            result = evaluate(policy, setup, "validation", variant)
            runs[i].append(_Attempt(policy, setup, result))

    groups = [[a.result["id"] for a in group] for group in runs]
    times = {i: [a.result["seconds"] for a in group]
             for i, group in enumerate(runs) if all(a.clean for a in group)}

    def beats(i, other):
        if other not in times or i == other:
            return True
        # A lucky best lap, or a delta smaller than the paired scatter, is
        # not sufficient evidence to change a driver's setup. The scatter
        # is the median absolute deviation, not a confidence interval.
        gains = [b-a for a, b in zip(times[i], times[other])]
        paired = median(gains)
        scatter = median(abs(g-paired) for g in gains)
        margin = max(.010, scatter)
        return (median(times[other]) - median(times[i]) >= margin
                and paired >= margin and 2*sum(g > 0 for g in gains) > repeats)

    eligible = [i for i in times if beats(i, 0) and beats(i, controls[i])]
    eligible.sort(key=lambda i: (median(times[i]), len(candidates[i][1])))
    decision = {"groups": groups, "baseline": groups[0], "matched": [], "winner": []}
    if eligible:
        # Only protect a starting setup that requalified against both
        # controls. It always passes its own comparison if no rival does.
        if incumbent in eligible:
            winner = next(i for i in eligible if beats(i, incumbent))
        else:
            winner = eligible[0]
        decision.update(matched=groups[controls[winner]], winner=groups[winner])
        # If the fastest line is unfinishable on the saved board, keep a
        # separate measured setup comparison on the quickest shared line.
        if controls[winner] not in times:
            for other in eligible:
                if other != controls[other] and controls[other] in times:
                    decision["comparison"] = dict(winner=groups[other], matched=groups[controls[other]])
                    break
    return decision


def search(track, board, evaluate, budget, repeats, seed, initial=None, motor=None):
    """Run budget simulator proposals, then validate the finalists separately."""
    if budget < 1 or repeats < 2:
        raise ValueError("Search needs a baseline lap and at least two validation repeats")
    wind = _study_motor(board, initial, motor)
    # Keep the fixed class outside the search. An empty setup still denotes
    # the control on the selected motor, including during paired validation.
    fixed = {"Wind T": wind} if motor is not None or wind != board.get("Wind T") else {}
    prep = norcal_prep(board)
    board = board | prep
    if initial is None and hasattr(track, "race_seed"):
        initial = track.race_seed(wind)
    if initial is not None:
        initial = dict(initial, setup=starting_edits(board, initial["setup"]))
    learned = initial and "reference" in initial["policy"]
    if learned and initial["policy"]["reference"] != wind:
        raise ValueError("The racing line uses a different motor class")

    def run(policy, setup, phase, variant):
        return evaluate(policy, prep | setup | fixed, phase, variant)

    adjustments = list(_adjustments(board))
    rng = Random(seed)
    history = []
    seen = {}
    baseline = track.initial()
    if learned:
        baseline["reference"] = wind
        if "air_pitch_deg" in initial["policy"]:
            baseline["air_pitch_deg"] = initial["policy"]["air_pitch_deg"][:]
    pending = [(baseline, {}, "baseline")]
    if initial is not None:
        pending.append((initial["policy"], initial["setup"], "resume"))
    proposals = (_refine(track, adjustments, history, rng, board) if learned else
                 _proposals(track, adjustments, history, rng))
    while len(seen) < budget:
        policy, setup, phase = pending.pop(0) if pending else next(proposals)
        # A bracket can revisit an earlier pace, and undoing a hardware
        # change can reproduce a previous board. Spend the budget on new
        # proposals. Validation below always reruns each actual variant.
        key = (policy.get("reference"), policy.get("control_line", False), policy.get("bank", False), policy["pace"],
               tuple(policy["speeds"]), tuple(policy["offsets"]),
               tuple(policy.get("air_pitch_deg", ())),
               tuple(sorted(setup.items())))
        if key not in seen:
            seen[key] = _Attempt(policy, setup, run(policy, setup, phase, 0))
        history.append(seen[key])
    decision = _validate(history, run, repeats, initial)
    if prep:
        decision["control_prep"] = prep
    if wind is not None:
        decision["motor"] = wind
    return decision
