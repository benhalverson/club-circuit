"""Standalone Nor-Cal report. All traces are measured laps, never the target waypoints."""
from collections import Counter
import csv
from html import escape
import json
from math import floor, hypot, isfinite
from statistics import median

from race_setup import ESC_DEFAULTS, ESC_MANUAL, ESC_NAME, norcal_prep


CHANNELS = ("time_s", "x_cm", "y_cm", "z_cm", "speed_m_s", "steering", "throttle",
            "brake", "pitch_deg", "roll_deg", "contacts", "fl_deg", "fr_deg")


def _trace(path, channels=None):
    if not path.is_file():
        return [], []
    with path.open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream)
        fields = reader.fieldnames or []
        if channels is None:
            channels = CHANNELS + (("yaw_deg",) if "yaw_deg" in fields else ())
        return fields, [[float(row[key]) for key in channels] for row in reader]


def _valid(run):
    t = run.get("seconds")
    return run["valid"] and t is not None and isfinite(t) and t > 0


def _time(t):
    return f"{t:.3f} s" if t is not None else "—"


def _table(headings, rows):
    def display(cell):
        if isinstance(cell, tuple):
            original, selected = cell
            return f"<small>{escape(original)}</small>{escape(selected)}"
        return escape(str(cell))

    body = "".join("<tr>" + "".join(f"<td>{display(cell)}</td>" for cell in row) + "</tr>"
                   for row in rows)
    head = "".join(f"<th>{escape(title)}</th>" for title in headings)
    return f'<div class="scroll"><table><thead><tr>{head}</tr></thead><tbody>{body}</tbody></table></div>'


def _pace(runs):
    return median(r["seconds"] for r in runs) if runs and all(map(_valid, runs)) else None


def _same_targets(runs):
    # Older studies recorded policies without a hash of the actual waypoints.
    key = "targets_sha256" if any("targets_sha256" in r for r in runs) else "policy"
    first = runs[0].get(key)
    return bool(first) and all(r.get(key) == first for r in runs)


def _starts(runs, count):
    return (count >= 2 and len(runs) == count and len({r["id"] for r in runs}) == count
            and {r.get("variant") for r in runs} == set(range(count))
            and all(r.get("phase") == "validation" for r in runs))


def _group(runs, repeats, saved, *, control=False, prep=None):
    """Keep incomplete controls for failure counts, but reject mixed or reused trials."""
    if not _starts(runs, repeats) or not _same_targets(runs):
        return []
    board = saved if control else runs[0].get("board")
    if not board or board.get("Wind T") != saved.get("Wind T"):
        return []
    for r in runs:
        # A failed fit can return before a board snapshot exists.
        if control:
            edits = r.get("setup", {})
            allowed = {"Wind T": saved.get("Wind T")} | (prep or {})
            if not (prep or {}).items() <= edits.items() <= allowed.items():
                return []
        if (r["valid"] or "board" in r) and r.get("board") != board:
            return []
    return runs


def _paired(selected, reference, *, shared=False):
    if (not _starts(selected, len(selected)) or not _starts(reference, len(selected))
            or _pace(selected) is None or _pace(reference) is None):
        return False
    if selected == reference:
        return True
    return ({r["id"] for r in selected}.isdisjoint(r["id"] for r in reference)
            and (not shared or (selected[0]["board"] != reference[0]["board"]
                                and _same_targets(selected + reference))))


def _comparison(selected, reference):
    if not _paired(selected, reference):
        return "—"
    if selected == reference:
        return "Unchanged"
    a, b = _pace(selected), _pace(reference)
    if abs(a - b) < .0005:
        return "Even to 1 ms"
    return f"{abs(a-b):.3f} s " + ("faster" if a < b else "slower")


def _evidence(selected, baseline, matched):
    groups = {}
    if baseline and baseline != selected:
        groups["Original"] = baseline
    if matched and matched not in (baseline, selected):
        groups["Line only"] = matched
    if selected:
        groups["Selected"] = selected
    rows = []
    for label, group in groups.items():
        times = [r["seconds"] for r in group if _valid(r)]
        span = f"{min(times):.3f}–{max(times):.3f} s" if len(times) > 1 else "—"
        rows.append((label, f"{len(times)} / {len(group)}", _time(_pace(group)), span))
    if not rows:
        return ""
    text = '<h2>Validation laps</h2>' + _table(("Test", "Valid", "Median", "Range"), rows)
    text += ('<p>Each timed validation lap follows a clean warm-up lap. Repeats vary the starting pose '
             'and steering response slightly. Comparisons require clean repeats on the same set of starts.</p>'
             '<p>The original uses your saved board with the selected motor, Nor-Cal preparation, '
             'zero electronic timing and initial driving targets. '
             'The setup comparison holds '
             'the new line and speed targets fixed while changing the board. Actual paths can differ.</p>')
    if selected and baseline and baseline != matched and _pace(baseline) is None:
        text += ('<p>The saved board failed at least one repeat on the original targets. '
                 'There is no overall lap time difference to report.</p>')
    if selected and not matched:
        text += '<p>No matching saved-board group was available for a setup-only comparison.</p>'
    elif selected and _pace(matched) is None:
        text += ('<p>The saved board did not pass every validation repeat on the selected targets. '
                 'There is no setup-only time difference for this line.</p>')
    if selected and all("audit" in r for r in selected):
        audits = [r["audit"] for r in selected]
        coverage = "the selected laps"
        if all("audit" in r.get("warmup", {}) for r in selected):
            audits.extend(r["warmup"]["audit"] for r in selected)
            coverage = "all selected warm-up and timed laps"
        doubles = [j for a in audits for j in a["jumps"] if j["type"] == "double"]
        landed = sum(j["gap_samples"] > 0 and not j["gap_contact_samples"] and
                     j["touchdown_on_landing"] is True for j in doubles)
        bound = min(a["clearance_lower_bound_cm"] for a in audits)
        text += '<h2>Line checks</h2>'
        if doubles:
            landing = ('first tire contact inside the landing ramp with the chassis above it'
                       if all(a.get("landing_masks") for a in audits)
                       else 'first contact with the chassis over the landing ramp')
            text += (f'<p>Across {coverage}, {landed} of {len(doubles)} doubles showed no wheel '
                     f'contact over the gap and {landing}.</p>')
        if all(a.get("fitted_footprint") for a in audits):
            text += ("<p>The clearance test expands the editor’s 36 × 26 cm box at each step to include "
                     "the fitted tire positions, steering, pitch and roll.</p>")
        else:
            text += "<p>Clearance uses the editor’s nominal 36 × 26 cm box.</p>"
        if bound > 0:
            text += (f'<p>The interpolated buggy footprint cleared walls, rails and dots by at least '
                     f'{floor(bound*10)/10:.1f} cm across {coverage}. This is a conservative estimate.</p>')
        else:
            text += ('<p>All recorded samples cleared the barriers. The margins are too small to rule '
                     'out contact between samples with the conservative footprint estimate.</p>')
    comparable = {label: group for label, group in groups.items() if _paired(selected, group)}
    if len(comparable) > 1:
        counts = {len(r["sectors"]) for group in comparable.values() for r in group}
        if len(counts) == 1 and 0 not in counts:
            times = []
            for i in range(len(selected[0]["sectors"])):
                splits = [median(r["sectors"][i] for r in group) for group in comparable.values()]
                times.append((f"S{i+1}", *map(_time, splits)))
            text += "<h2>Sector medians</h2>" + _table(("Sector", *comparable), times)
    return text


def _changes(saved, board, setup):
    """Distinguish what to enter from the adjuster positions solved by the board."""
    changes, adjustments, solved = [], [], []
    for key, value in sorted(board.items()):
        if key not in saved or saved[key] == value:
            continue
        if key.endswith((" link", " collar")):
            solved.append((key + " · mm", f"{float(saved[key]):.3f}", f"{float(value):.3f}"))
        else:
            label = "Battery offset · mm" if key == "Offset mm" else key.replace(" spacers", " inner stack · mm")
            changes.append((label, saved[key], value))
    on_grid = True
    for field, label, unit in (("height delta mm", "ride height", "mm"), ("camber delta deg", "camber", "°")):
        for axle in ("Front", "Rear"):
            key = f"{axle} {field}"
            if key in setup:
                change = float(setup[key])
                on_grid &= abs(10 * change - round(10 * change)) < 1e-8
                adjustments.append((f"{axle} {label}", f"{change:+g} {unit}"))
    if board == saved:
        return "<p>The selected lap uses your saved setup unchanged.</p>"
    if not changes and not solved:
        return "<p>The applied board snapshot is incomplete.</p>"
    text = _table(("Board field", "Saved", "Selected"), changes) if changes else ""
    if adjustments:
        start = "Apply the hardware changes above first." if changes else "Start with your saved board."
        if on_grid:
            text += (f"<p>{start} On the F3 suspension page, select <b>Both</b> and use <b>− / +</b> for these "
                     "relative changes in order. Typing a number sets an absolute target.</p>")
        else:
            text += (f"<p>{start} The F3 height and camber buttons move in 0.1 steps. For this setup, "
                     "select <b>Left</b> and <b>Right</b> separately on each axle. Type the absolute collar "
                     "and link lengths from <b>Selected B74.2 setup</b> below at full precision. "
                     "The relative changes here are for reference. Drive.cmd loads the exact board.</p>")
        text += _table(("Adjustment", "Change"), adjustments)
    if solved:
        text += _table(("Resulting positions", "Saved", "Selected"), solved)
    return text


def _survey(folder, results):
    """Export the single-lap setup screens separately from flying validation."""
    names = {"front-bar": "Front bar", "hex": "Wheel hexes", "axle": "Axle inserts",
             "pills": "Arm mount inserts", "esc": "ESC"}
    reference = next((r for r in results if r.get("phase") == "resume"), None)
    probes = [r for r in results if r.get("phase") in names]
    if not probes or reference is None:
        return ""
    if not _same_targets([reference, *probes]):
        raise ValueError("Hardware screening requires the same driving targets")
    if any(r.get("variant") != reference.get("variant") or
           ("board" in r and norcal_prep(r["board"])) for r in [reference, *probes]):
        raise ValueError("Hardware screening requires the same start and Nor-Cal preparation")
    columns = ("Wind T", "Front sidewall glue", "Rear sidewall glue", "Front bar mm", "Rear bar mm",
               "FL Hex mm", "FR Hex mm", "RL Hex mm", "RR Hex mm",
               "FL Axle height", "FR Axle height", "RL Axle height", "RR Axle height",
               "FL A out", "FL A up", "FL B out", "FL B up", "RL C out", "RL C up", "RL D out", "RL D up",
               "Boost °", "Turbo °", *ESC_DEFAULTS)
    headers = ("Trial", "Screen", "Result", "Valid seconds", "Clearance bound cm",
               "Front centers mm", "Rear centers mm", *columns, "Edits from reference", "Target hash")
    rows = []
    for r in [reference, *probes]:
        readings = r.get("readings", {})
        board = r.get("board", {})
        widths = []
        for axle in "FR":
            ll, rr = [readings.get(axle+s, {}).get("center_y_mm") for s in "LR"]
            widths.append("" if ll is None or rr is None else f"{rr-ll:.3f}")
        changed = {k: v for k, v in r["setup"].items() if reference["setup"].get(k) != v}
        for k in reference["setup"].keys() - r["setup"].keys():
            changed[k] = "saved"
        status = "Clean" if _valid(r) else r.get("reason") or "Rejected"
        rows.append((r["id"], names.get(r["phase"], "Reference"), status,
                     f'{r["seconds"]:.6f}' if _valid(r) else "",
                     r.get("audit", {}).get("clearance_lower_bound_cm", ""), *widths,
                     *(board.get(k, "") for k in columns),
                     json.dumps(changed, ensure_ascii=False, sort_keys=True), r.get("targets_sha256", "")))
    with (folder / "setup-tests.csv").open("w", encoding="utf-8-sig", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(headers)
        writer.writerows(rows)
    summary = []
    for phase, name in names.items():
        group = [r for r in probes if r["phase"] == phase]
        if not group:
            continue
        clean = [r for r in group if _valid(r)]
        best = min(clean, key=lambda r: r["seconds"]) if clean else None
        summary.append((name, f"{len(clean)} / {len(group)}", _time(best["seconds"]) if best else "—",
                        best["id"] if best else "—"))
    ref = _time(reference["seconds"]) if _valid(reference) else "incomplete"
    return ('<h2>Setup tests</h2><p>Each trial used the same driving targets. '
            f'The reference was trial {reference["id"]} ({ref}). The table counts additional attempts. '
            'These are single laps. Use the repeated flying laps above to choose a setup.</p>'
            + _table(("Change", "Clean", "Best", "Trial"), summary)
            + '<p><a href="setup-tests.csv">All settings, wheel spacing and rejected attempts · CSV</a></p>')



def _hardware(board, readings):
    """Translate the applied board into hardware measurements and stock ESC controls."""
    if not board or not all(key in board for key in ("Front bar mm", "Front sidewall glue", "Rear sidewall glue")):
        return ""
    text = "<h2>Nor-Cal preparation</h2>"
    rows = []
    for label, key in (("Sidewall glue", "sidewall glue"), ("Sway bar · mm", "bar mm"),
                       ("Tire", "tread"), ("Insert", "insert")):
        if "Front " + key in board and "Rear " + key in board:
            rows.append((label, board["Front " + key], board["Rear " + key]))
    for label, key in (("Hex per side · mm", "Hex mm"), ("Axle insert", "Axle height")):
        if all(f"{c} {key}" in board for c in ("FL", "FR", "RL", "RR")):
            def setting(axle):
                left, right = (board[f"{axle}{s} {key}"] for s in "LR")
                return left if left == right else f"L {left} · R {right}"

            rows.append((label, setting("F"), setting("R")))
    if readings and all("center_y_mm" in readings.get(c, {}) for c in ("FL", "FR", "RL", "RR")):
        widths = [readings[k+"R"]["center_y_mm"] - readings[k+"L"]["center_y_mm"] for k in "FR"]
        rows.append(("Wheel centers · mm", *(f"{x:.2f}" for x in widths)))
    text += _table(("Item", "Front", "Rear"), rows)
    blocks = []
    for block, axle in zip("ABCD", "FFRR"):
        keys = [f"{axle}{side} {block} {axis}" for side in "LR" for axis in ("out", "up")]
        if all(k in board for k in keys):
            blocks.append((block, *(board[k] for k in keys)))
    if blocks:
        text += "<h2>Arm mount inserts</h2>"
        text += _table(("Block", "L out", "L up", "R out", "R up"), blocks)
        text += ("<p>Numbers are insert positions in the F3 board. Zero is centered. "
                 "Positive values move the pin out or up. Match the grid positions on the car. "
                 "These values are not millimeters.</p>")
    if board.get("ESC model") == ESC_NAME and all(k in board for k in ESC_DEFAULTS):
        text += f"<h2>{escape(ESC_NAME)}</h2>"
        if board.get("Boost °") == board.get("Turbo °") == "0":
            text += (f'<p><strong>Blinky · Profile 1, Zero Timing</strong> · 4A boost 0° · 5A turbo 0°. '
                     f'Check for a slow red blink at neutral. <a href="{ESC_MANUAL}">Hobbywing manual</a></p>')
        labels = ("3D Max brake force", "3A Drag brake force", "Sim punch", "Sim response")
        units = ("%", "%", "%", " ms")
        rows = []
        for (key, default), label, unit in zip(ESC_DEFAULTS.items(), labels, units):
            source = "Simulator default" if board[key] == "?" else "Applied"
            rows.append((label, (default if board[key] == "?" else board[key]) + unit, source))
        text += _table(("Control", "Value", "Source"), rows)
        text += ("<p>Max brake and drag use the ESC’s percentage scale. The app’s punch and response "
                 "settings have no verified conversion to the controller’s rate levels. "
                 "The motor’s mechanical timing is separate.</p>")
    return text



def _setup(track, run):
    saved = track["board"]
    board = run.get("board", {}) if run else saved
    text = ""
    if run:
        text = "<h2>Setup changes</h2>" + _changes(saved, board, run.get("setup", {}))
        if "Throttle EPA %" in board and "Brake EPA %" in board:
            throttle, brake = (escape(str(board[k])) for k in ("Throttle EPA %", "Brake EPA %"))
            text += (f"<h2>Flysky endpoints</h2><p>The test driver uses {throttle}% throttle and "
                     f"{brake}% brake travel. With a linear simulator profile calibrated at full travel, "
                     "set the transmitter endpoints after calibration. Press N and check the mapped "
                     f"readings at full trigger travel. Aim for {throttle}% throttle and {brake}% brake. "
                     "Recalibrating at reduced travel maps that endpoint back to 100%. "
                     "Release the controls before pressing U. Keyboard and Xbox use a different "
                     "ground throttle curve.</p>")
            if all(k in board for k in ("Left EPA %", "Right EPA %")):
                left, right = (escape(str(board[k])) for k in ("Left EPA %", "Right EPA %"))
                text += (f"<p>Steering travel is {left}% left and {right}% right. Live USB steering "
                         "uses the transmitter endpoints and clips at 100% of calibrated travel.</p>")
    corners = ("FL", "FR", "RL", "RR")
    readings = run.get("readings") if run else track.get("readings")
    if run:
        text += _hardware(board, readings)
    if readings and all(k in readings for k in corners):
        fields = (("height", "Ride height · mm"), ("camber", "Camber · °"),
                  ("toe", "Toe in · °"), ("load", "Load · N"))
        def measured(source):
            return [[f"{source[k][field]:.2f}" for k in corners] for field, _ in fields]

        current = measured(readings)
        original = measured(track.get("readings") or readings)
        text += '<h2>Settled suspension</h2>'
        if current != original:
            text += '<p>Saved readings appear above the selected values. Check toe again after adjusting camber.</p>'
            current = [list(zip(a, b)) for a, b in zip(original, current)]
        rows = [(label, *values) for (_, label), values in zip(fields, current)]
        text += _table(("Corner", *corners), rows)
    title = "Selected" if run else "Saved"
    text += f"<details><summary>{title} B74.2 setup</summary>"
    text += _table(("Board field", "Value"), sorted(board.items())) + "</details>"
    return text


JUMP_NAMES = ("Corner tabletop", "Outbound double", "Return double", "Dark drop", "Red drop", "Far-right double")


def _jump_entries(jumps, lap):
    """Locate the first physics sample at or beyond each finite ramp entrance."""
    entries = []
    for name, jump in zip(JUMP_NAMES, jumps):
        # In FJumpFootprint::Outline, the first surface closes from the right
        # edge of the toe to its left edge for all six Nor-Cal CCW jumps.
        if not jump.get("areas") or len(jump["areas"][0]) < 4:
            continue
        area = jump["areas"][0]
        (x, y), (end_x, end_y) = area[0], area[-2]
        dx, dy = end_x - x, end_y - y
        width = hypot(dx, dy)
        if not width:
            continue
        side = [(row[1]-x)*dy - (row[2]-y)*dx for row in lap]
        for i, (before, after) in enumerate(zip(side, side[1:]), 1):
            if not before < 0 <= after:
                continue
            a, b = lap[i-1], lap[i]
            t = -before/(after-before)
            u, v = a[1]-x + t*(b[1]-a[1]), a[2]-y + t*(b[2]-a[2])
            across = (u*dx + v*dy)/width
            if 0 <= across <= width:
                entries.append((i, name, (across-width/2)/2.54))
                break
    return sorted(entries)


def _jump_guide(jumps, lap):
    buttons = []
    for i, name, offset in _jump_entries(jumps, lap):
        aim = "Center" if abs(offset) < .5 else f"{abs(offset):.0f} in " + ("right" if offset > 0 else "left")
        buttons.append(f'<button data-sample="{i}">{name}<span>{lap[i][4]:.2f} m/s · {aim}</span>'
                       f'<small>{_time(lap[i][0]-lap[0][0])}</small></button>')
    if not buttons:
        return ""
    return ('<h2>Jump entries</h2><p>Select a ramp to see the first sample as the chassis center crosses its base. '
            'Offsets are measured from the middle of the ramp, facing the direction of travel.</p>'
            '<div id="entries">' + "".join(buttons) + '</div>')


def _flight_guide(run, lap):
    """First loss of wheel contact near each lip, then first ground contact."""
    jumps = run.get("audit", {}).get("jumps", [])
    cues = run.get("policy", {}).get("air_pitch_deg", [-12]*len(jumps))
    rows = []
    for name, jump, cue in zip(JUMP_NAMES, jumps, cues):
        start, end = jump.get("departure_sample"), jump.get("touchdown_sample")
        if start is None or end is None or not 0 <= start < end < len(lap):
            continue
        mask = jump.get("touchdown_mask") or 0
        wheels = " + ".join(c for i, c in enumerate(("FL", "FR", "RL", "RR")) if mask & (1 << i))
        rows.append((name, f"{lap[start][4]:.2f} m/s", f"{lap[end][0]-lap[start][0]:.3f} s",
                     f"{cue:+g}°", f"{lap[end][8]:+.1f}°", f"{jump['touchdown_cm'] / 30.48:.2f} ft",
                     wheels or "—"))
    if not rows:
        return ""
    return ('<details><summary>Takeoff and landing</summary>'
            '<p>Speed is horizontal at wheel departure. The driver adds throttle if predicted pitch drops '
            'below the cue. Landing pitch is measured at first contact. Negative angles mean nose down. '
            'Distance follows the ramp axis from the lip to the chassis center. The last column '
            'lists tires that hit the landing ramp on the first contact sample of each double.</p>'
            + _table(("Ramp", "Takeoff", "Air time", "Throttle cue", "Landing pitch", "Distance", "Tires"), rows)
            + '</details>')


def _overlay(folder, selected, baseline, matched):
    if selected != matched and _paired(selected, matched, shared=True):
        name = "baseline.csv" if matched == baseline else "matched.csv"
        points = _trace(folder / name, ("x_cm", "y_cm"))[1]
        if len(points) > 1:
            return points, "Saved · same targets · dashed"
    if selected != baseline and _paired(selected, baseline):
        return _trace(folder / "baseline.csv", ("x_cm", "y_cm"))[1], "Saved · initial targets · dashed"
    return [], ""


def _viewer(track, run, lap, baseline, fields, overlay_label):
    geometry = {key: track[key] for key in ("room", "gates", "rails", "dots", "jumps")}
    payload = dict(geometry, bank=track.get("bank_width", 0), samples=lap, baseline=baseline, sectors=run["sectors"])
    # No HTML or executable code in the payload, even for a modified input file.
    data = json.dumps(payload, allow_nan=False, separators=(",", ":")).replace("<", r"\u003c")
    caption = f'Trial {int(run["id"])} · {_time(run["seconds"])}'
    note = "Throttle and brake show values after the ESC."
    if {"esc_throttle", "esc_brake"}.issubset(fields):
        note = "Throttle and brake show requested trigger inputs. The CSV also includes values after the ESC."
    note += (" The arrow shows the recorded nose direction." if "yaw_deg" in fields
             else " This trace has no body yaw. The arrow follows the path.")
    guide = _jump_guide(track["jumps"], lap) + _flight_guide(run, lap)
    return (f'<script id="data" type="application/json">{data}</script>' +
            VIEWER.replace("{caption}", caption).replace("{triggers}", note)
            .replace("{guide}", guide).replace("{overlay_label}", overlay_label))


def write_report(folder, track, results, decision):
    """Write a self-contained file usable from disk without an Unreal session."""
    by_id = {r["id"]: r for r in results}
    selected, baseline, matched = ([by_id[i] for i in decision.get(key, [])]
                                   for key in ("winner", "baseline", "matched"))
    run = by_id.get(decision.get("representative"))
    title = escape(track.get("layout", "Nor-Cal Hobbies CCW"))
    motor = decision.get("motor")
    saved_board = dict(track["board"])
    prep = decision.get("control_prep", {})
    if prep and prep != norcal_prep(saved_board):
        raise ValueError("Unexpected setup change in the stock-class control")
    saved_board.update(prep)
    if motor:
        title += f" · {escape(str(motor))}T"
        saved_board["Wind T"] = motor
    repeats = decision.get("repeats", len(selected) or len(baseline))
    selected = _group(selected, repeats, saved_board)
    baseline = _group(baseline, repeats, saved_board, control=True, prep=prep)
    matched = _group(matched, repeats, saved_board, control=True, prep=prep)
    if matched and (not selected or not _same_targets(selected + matched)
                    or (_pace(matched) is not None and not _paired(selected, matched, shared=True))):
        matched = []
    body = f"""<div class="bar"><div><strong class="brand">Club Circuit</strong>
        <h1>{title}</h1></div><span class="meta">B74.2 4WD &nbsp; / &nbsp; Unreal Engine</span></div>"""
    if _pace(selected) is None or run not in selected:
        run = None
        selected = []
        body += "<section><h2>No validated setup and line</h2><p>No recommendation is available for this run.</p></section>"
    else:
        setup_metric = ("Setup only", _comparison(selected, matched))
        if matched and _pace(matched) is None:
            setup_metric = ("Saved on this line", f"{sum(map(_valid, matched))} / {len(matched)} valid")
        metrics = (("Median lap", _time(_pace(selected))), ("Overall vs saved", _comparison(selected, baseline)),
                   setup_metric, ("Valid repeats", f"{len(selected)} / {len(selected)}"))
        body += '<dl class="summary">' + "".join(
            f"<div><dt>{label}</dt><dd>{value}</dd></div>" for label, value in metrics) + "</dl>"
        best = min(lap["seconds"] for lap in selected)
        if motor in ("13.5", "17.5"):
            goal = ("All repeats below 15 s" if max(lap["seconds"] for lap in selected) < 15
                    else "Some repeats below 15 s" if best < 15 else "Target of under 15 s still open")
            body += f'<p>Best clean flying lap <strong>{best:.3f} s</strong> · {goal}</p>'
        fields, lap = _trace(folder / "line.csv")
        if len(lap) > 1:
            overlay, label = _overlay(folder, selected, baseline, matched)
            body += _viewer(track, run, lap, overlay, fields, label)
        else:
            body += "<p>Measured lap trace unavailable.</p>"
    body += '<div class="columns"><section>' + _evidence(selected, baseline, matched)
    if prep:
        body += ("<p>Both the saved control and the tuned buggy used the same Nor-Cal preparation "
                 "and stock-class timing limits. Fixed control settings are listed below.</p>")
        body += _table(("Control field", "Applied"), sorted(prep.items()))
    if selected and "comparison" in decision:
        other = decision["comparison"]
        car, saved = ([by_id[i] for i in other[key]] for key in ("winner", "matched"))
        car = _group(car, repeats, saved_board)
        saved = _group(saved, repeats, saved_board, control=True, prep=prep)
        if car != saved and _paired(car, saved, shared=True):
            setup = "the selected setup" if car[0]["board"] == selected[0]["board"] else "a different setup"
            targets = "the selected targets" if _same_targets(car + selected) else "different driving targets"
            body += ('<h2>Separate setup comparison</h2><p>On a line both boards completed, '
                     f'the saved setup ran {_time(_pace(saved))} and the adjusted setup ran {_time(_pace(car))} '
                     f'({_comparison(car, saved)}). This test used {setup} with {targets}. '
                     '<a href="comparison/report.html">See this line and setup</a></p>')
    body += _survey(folder, results)
    failures = Counter(r.get("reason") or "No valid lap" for r in results if not _valid(r))
    body += f"<h2>All trials</h2><p>{len(results)-sum(failures.values())} of {len(results)} passed their checks.</p>"
    if failures:
        body += _table(("Rejected trial", "Count"), failures.most_common())
    body += '</section><section>' + _setup(track, run) + '</section></div>'
    body += """<footer>These results apply to the fresh Nor-Cal CCW preset. Track dimensions are estimates.
    Tire grip, suspension and powertrain responses are provisional. A question mark on the board indicates
    an unmeasured value. Verify changes on the real buggy before relying on the simulated pace.</footer>"""
    html = f"""<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1"><title>Club Circuit · {title}</title>
<style>{STYLE}</style></head><body><main>{body}</main></body></html>"""
    (folder / "report.html").write_text(html, encoding="utf-8")


STYLE = """
:root{color-scheme:dark;--base:#0c1216;--panel:#131d23;--ink:#f3f7f8;--dim:#b0bfc7;--mint:#81f3c3;--rule:#32424b}
*{box-sizing:border-box}
body{background:var(--base);color:var(--ink);margin:0;font:15px/1.45 "Segoe UI",system-ui,sans-serif;font-variant-numeric:tabular-nums}
main{width:min(94%,1420px);margin:2rem auto}
a{color:var(--mint)}
h1,h2,p,dl,dd,figure{margin:0}
h1{font-size:clamp(26px,3vw,42px);letter-spacing:-.04em;line-height:1.2}
h2{font-size:21px;letter-spacing:-.025em;font-weight:600;margin-bottom:.65rem}
h2:not(:first-child),details{margin-top:1.5rem}
p,footer,.meta,label,#legend{color:var(--dim);font-size:14px}
p{margin:.6rem 0}
.brand,dt,.meta{font:600 12px/1.6 Consolas,monospace;letter-spacing:.08em;text-transform:uppercase}
.brand{color:var(--mint)}
.brand:before{content:"";display:inline-block;transform:skew(-25deg);width:28px;height:10px;margin-right:10px;
background:repeating-linear-gradient(90deg,var(--mint) 0 6px,transparent 6px 10px)}
.bar,.tools,nav,#legend,.player{display:flex;align-items:center;flex-wrap:wrap;gap:10px}
.bar{justify-content:space-between}
.summary{display:grid;grid-template-columns:repeat(4,1fr);padding:1rem 0;border-block:1px solid var(--rule);margin:1.4rem 0}
.summary div+div{border-left:1px solid var(--rule);padding-left:1.6rem}
dt{color:var(--dim)}
dd{font-size:clamp(20px,2.1vw,28px);letter-spacing:-.03em;font-weight:600}
.summary div:first-child dd,#speed{color:var(--mint)}
figure,section{background:var(--panel);padding:1.25rem;min-width:0;border:1px solid var(--rule);border-radius:9px}
figure .bar h2{margin:0}
.tools,nav{gap:4px}
label{display:flex;gap:5px;align-items:center;margin-right:.65rem}
button,input,summary{cursor:pointer;accent-color:var(--mint)}
button,summary{font:inherit;color:var(--ink);font-weight:550}
button{font-size:14px;padding:6px 12px;border-radius:5px;border:1px solid var(--rule);background:transparent}
button:hover{background:var(--rule)}
button[aria-pressed=true],#play{background:var(--mint);color:var(--base)}
#play{min-width:74px}
:focus-visible{outline:2px solid var(--mint);outline-offset:3px}
.maprow,.columns{display:grid;grid-template-columns:minmax(0,1fr) 245px;gap:1.35rem;margin-top:1.2rem}
.columns{grid-template-columns:1fr 1fr}
svg{display:block;width:100%}
#map{cursor:crosshair;background:var(--base);border-radius:5px}
#legend{gap:8px;min-height:26px;font-size:13px}
#legend i{width:12px;height:10px;border-radius:2px}
#legend span{display:inline-flex;align-items:center;gap:5px;margin-right:8px}
aside{display:flex;flex-direction:column;justify-content:center;gap:12px}
aside .bar{gap:3px;font-weight:600}
#speed{font-size:29px;letter-spacing:-.04em}
progress{display:block;width:100%;height:9px;accent-color:var(--mint)}
#stopbar{accent-color:#ff796a}
aside dl{display:grid;grid-template-columns:1fr 1fr;gap:.8rem .4rem;border-top:1px solid var(--rule);padding-top:.6rem}
aside dd{font-size:17px}
#scrub{flex:1;min-width:80px}
.player{margin-top:.8rem}
#clock{font-family:Consolas,monospace}
#splits{margin-top:.7rem;gap:6px}
#splits button{font-variant-numeric:tabular-nums}
#entries{display:grid;grid-template-columns:repeat(6,1fr);gap:7px}
#entries button{text-align:left;padding:10px;font-variant-numeric:tabular-nums}
#entries span,#entries small{display:block;color:var(--mint);font-weight:500}
#entries small{color:var(--dim)}
#entries button[aria-pressed=true] *{color:inherit}
@media(max-width:1170px){#entries{grid-template-columns:repeat(3,1fr)}}
.scroll{overflow:auto}
table{border-collapse:collapse;width:100%;font-size:14px}
td,th{text-align:right;padding:9px 7px;border-bottom:1px solid var(--rule)}
th:first-child,td:first-child{text-align:left;padding-left:0}
td:not(:first-child){white-space:nowrap}
details td:last-child{white-space:normal;overflow-wrap:anywhere}
th{font-weight:500;color:var(--dim);font-size:13px}
td small{display:block;color:var(--dim);font-size:.9em}
details .scroll{max-height:25rem}
footer{margin-top:1.2rem;max-width:110ch}
@media(max-width:980px){
.maprow,.columns{grid-template-columns:1fr}
aside{display:grid;grid-template-columns:1fr 1fr;gap:8px 24px}
aside dl{grid-column:1/-1;grid-template-columns:repeat(4,1fr)}
}
@media(max-width:650px){
#entries{grid-template-columns:repeat(2,1fr)}
#entries button{font-size:13px;padding:7px}
main{margin:1rem auto}
.summary{grid-template-columns:1fr 1fr;gap:12px 4px}
.summary div+div{padding-left:0;border:0}
figure,section{padding:.75rem}
.tools{gap:8px}
aside{gap:8px 12px}
aside dl{grid-template-columns:repeat(2,1fr)}
#speed{font-size:22px}
label{width:100%}
button{padding:6px 9px}
td,th{font-size:12px;padding:8px 3px}
dt,.meta{font-size:11px}
}
"""

VIEWER = """
<figure>
 <div class="bar">
   <div><h2>Driven line</h2><span class="meta">{caption}</span></div>
   <div class="tools"><label id="overlay"><input id="compare" type="checkbox" checked> {overlay_label}</label>
   <nav aria-label="Line colour"><button>Speed</button><button>Inputs</button><button>Wheel traces</button></nav></div>
 </div>
 <div class="maprow">
  <div>
   <svg id="map" role="img" aria-label="Measured lap on the Nor-Cal circuit, driver’s stand at the bottom">
    <defs><linearGradient id="bank"><stop stop-color="#536f80"/><stop offset="1" stop-color="#1d2b34"/></linearGradient>
    <pattern id="ramp" width="21" height="21" patternUnits="userSpaceOnUse" patternTransform="rotate(35)">
      <rect width="21" height="21" fill="#2f4250"/><path stroke="#475c68" stroke-width="6" d="M0 0V21"/>
    </pattern></defs>
    <g id="terrain" fill="none" stroke-linejoin="round"></g>
    <polyline id="saved" fill="none" stroke="white" stroke-width="9" stroke-dasharray="14 18" opacity=".8"/>
    <g id="line" fill="none" stroke-linecap="round" stroke-width="13"></g>
    <g id="cursor"><circle r="30" fill="#071620" stroke="white" stroke-width="5"/>
      <path fill="white" d="M19 0L-13 15L-7 0L-13 -15Z"/></g>
   </svg>
   <div id="legend"></div>
  </div>
  <aside aria-label="Physics sample">
    <div class="bar"><span id="speed"></span><span id="contact"></span></div>
    <div class="bar">Steering <b id="steer"></b></div>
    <div><div class="bar">Throttle <b id="gas"></b></div><progress aria-label="Throttle" id="gasbar"></progress></div>
    <div><div class="bar">Brake <b id="stop"></b></div><progress aria-label="Brake" id="stopbar"></progress></div>
    <dl><div><dt>Front L</dt><dd id="fl"></dd></div><div><dt>Front R</dt><dd id="fr"></dd></div>
      <div><dt>Pitch</dt><dd id="pitch"></dd></div><div><dt>Roll</dt><dd id="roll"></dd></div>
      <div><dt>Body yaw</dt><dd id="yaw"></dd></div><div><dt>Travel angle</dt><dd id="travel"></dd></div>
      <div><dt>Chassis Z</dt><dd id="height"></dd></div><div><dt>Lap distance</dt><dd id="distance"></dd></div>
      <div><dt>From left</dt><dd id="left"></dd></div><div><dt>From back</dt><dd id="back"></dd></div></dl>
  </aside>
 </div>
 <div class="player"><button id="play">Play</button><input id="scrub" aria-label="Lap time" type="range" min="0" value="0">
  <output id="clock" for="scrub"></output></div>
 <div id="splits" role="group" aria-label="Jump to the start of a sector" class="tools"></div>
 <p>Click the line or scrub the lap. {triggers} Positive steering points right. Yaw and travel angles run clockwise from the right edge of the map. Wheel traces show
 surface hits. A wheel can register a hit with zero load.</p>
 <p>Hatched areas mark jumps. The driver’s stand is at the bottom. Coordinates use the chassis center
 relative to the back left of the flat carpet. The bank extends left of zero.</p>
 {guide}
</figure>
<script>
const $ = id => document.getElementById(id);
const {samples,baseline,room,bank,rails,dots,jumps,gates,sectors}=JSON.parse($('data').textContent);
const last=samples.length-1, [width,height]=room;
const map=$('map'), scrub=$('scrub');
map.setAttribute('viewBox',[-width/2-bank,-height/2,width+bank,height].join(' '));
function draw(parent, tag, attributes) {
  const e=document.createElementNS('http://www.w3.org/2000/svg',tag);
  for(const [k,v] of Object.entries(attributes)) e.setAttribute(k,v);
  $(parent).append(e);
  return e;
}
draw('terrain','rect',{x:-width/2,y:-height/2,width,height,fill:'#1d2b34'});
if(bank){
  // CarpetWallRide.cpp uses two quarter ellipses and a straight rim.
  const x=-width/2, y=-height/2, back=8*30.48, front=5*30.48;
  draw('terrain','path',{d:['M',x,y,'A',bank,back,0,0,0,x-bank,y+back,'V',-y-front,
    'A',bank,front,0,0,0,x,-y,'Z'].join(' '),fill:'url(#bank)',stroke:'#98a9b4','stroke-width':4});
}
for(const jump of jumps) for(const area of jump.areas)
  draw('terrain','polygon',{points:area.join(' '),fill:'url(#ramp)'});
for(const rail of rails) draw('terrain','polyline',{points:rail.join(' '),stroke:'#98a9b4','stroke-width':10});
for(const [cx,cy] of dots) draw('terrain','circle',{cx,cy,r:15,fill:'#91d0ab'});
gates.forEach((gate,i)=>{
  draw('terrain','polyline',{points:gate.join(' '),stroke:i?'#bd9eff':'#ff92d1','stroke-width':9,'stroke-dasharray':'18 9'});
  const [x,y]=gate[0];
  draw('terrain','text',{x,y:y+16,fill:'white','font-size':48,'font-weight':650,'text-anchor':'middle',
    stroke:'#182027','stroke-width':12,'paint-order':'stroke'}).textContent=i?'S'+i:'LAP';
});
$('saved').setAttribute('points',baseline.join(' '));
$('overlay').style.display=baseline.length?'flex':'none';
$('compare').onchange=()=>{$('saved').style.display=$('compare').checked?'':'none'};
const speeds=samples.map(row=>row[4]), low=Math.min(...speeds), high=Math.max(...speeds);
const palette=['#66a9ff','#46d9fa','#35edc0','#a6eb72','#ffdd51','#ff984a'];
const inputs=['#a9bfd2','#65f5b9','#ff796a'], contact=['#70dfbb','#f4cf72','#ff96d4'];
function color(row,mode) {
  const speed=row[4], gas=row[6], brake=row[7], mask=row[10];
  if(mode===1)return inputs[brake>0?2:gas>0?1:0];
  if(mode===2)return contact[mask===15?0:mask?1:2];
  return palette[Math.min(5,Math.floor(6*(speed-low)/(high-low||1)))];
}
function changeMode(mode) {
  document.querySelectorAll('nav button').forEach((b,i)=>b.setAttribute('aria-pressed',i===mode));
  $('line').replaceChildren();
  let points=[],previous;
  for(let i=0;i<last;i++){
    const [,x,y]=samples[i], c=color(samples[i],mode);
    points.push(x+','+y);
    if(c!==previous){
      if(previous)draw('line','polyline',{points:points.join(' '),stroke:previous});
      points=[points.at(-1)];
      previous=c;
    }
  }
  points.push(samples[last].slice(1,3).join(','));
  draw('line','polyline',{points:points.join(' '),stroke:previous});
  const labels=[[],['Coast','Throttle','Brake'],['All four hit','Partial','No hits']][mode];
  const colors=[palette,inputs,contact][mode];
  $('legend').innerHTML=mode===0?low.toFixed(1)+' <i style="width:140px;background:linear-gradient(90deg,'+
    palette.join(',')+')"></i> '+high.toFixed(1)+' m/s':labels.map((name,i)=>
    '<span><i style="background:'+colors[i]+'"></i>'+name+'</span>').join('');
}
document.querySelectorAll('nav button').forEach((b,i)=>b.onclick=()=>changeMode(i));
changeMode(0);

const distance=[0], splitTimes=[0];
for(let i=1;i<=last;i++){
  const [,x,y]=samples[i], [,px,py]=samples[i-1];
  distance.push(distance.at(-1)+Math.hypot(x-px,y-py)/100);
}
sectors.forEach((seconds,i)=>{
  const b=document.createElement('button');
  b.textContent='S'+(i+1)+' · '+seconds.toFixed(3)+' s';
  b.onclick=()=>{pause();seek(splitTimes[i])};
  $('splits').append(b);
  splitTimes.push(splitTimes.at(-1)+seconds);
});
const time=i=>samples[i][0]-samples[0][0], duration=time(last);
const entries=document.querySelectorAll('#entries button');
entries.forEach(button=>button.onclick=()=>{
  pause();update(+button.dataset.sample);
  if(map.getBoundingClientRect().top<0)map.scrollIntoView({block:'center'});
});
const show=(id,text)=>{$(id).textContent=text};
const percent=x=>Math.round(100*x)+'%', deg=x=>(Math.abs(x)<.05?0:x).toFixed(1)+'°';
function update(i) {
  scrub.value=i;
  const [,x,y,z,v,s,g,b,p,r,mask,fl,fr,yaw]=samples[i];
  const [,px,py]=samples[Math.max(0,i-1)], [,nx,ny]=samples[Math.min(last,i+1)];
  const travel=Math.atan2(ny-py,nx-px)*180/Math.PI;
  const heading=Number.isFinite(yaw)?yaw:travel;
  $('cursor').setAttribute('transform','translate('+x+' '+y+') rotate('+heading+')');
  show('yaw',Number.isFinite(yaw)?deg(yaw):'—');
  show('travel',deg(travel));
  show('clock',time(i).toFixed(3)+' s');
  scrub.setAttribute('aria-valuetext',time(i).toFixed(3)+' seconds');
  show('speed',v.toFixed(2)+' m/s');
  const hits=['FL','FR','RL','RR'].filter((_,n)=>mask & (1<<n));
  show('contact',mask===15?'4 trace hits':mask?hits.join(' ')+' hit':'No trace hits');
  show('steer',percent(Math.abs(s))+(Math.abs(s)<.005?'':s>0?' right':' left'));
  show('gas',percent(g)); $('gasbar').value=g;
  show('stop',percent(b)); $('stopbar').value=b;
  show('fl',deg(fl)); show('fr',deg(fr)); show('pitch',deg(p)); show('roll',deg(r));
  show('height',z.toFixed(1)+' cm'); show('distance',distance[i].toFixed(2)+' m');
  show('left',((x+width/2)/30.48).toFixed(2)+' ft');show('back',((y+height/2)/30.48).toFixed(2)+' ft');
  entries.forEach(button=>button.setAttribute('aria-pressed',+button.dataset.sample===i));
  [...$('splits').children].forEach((button,n)=>button.setAttribute('aria-pressed',
    time(i)>=splitTimes[n] && (n===sectors.length-1||time(i)<splitTimes[n+1])));
}
function seek(t) {
  const i=samples.findIndex((_,i)=>time(i)>=t);
  update(i<0?last:i);
}
let frame;
function pause() {cancelAnimationFrame(frame);frame=0;show('play','Play')}
$('play').onclick=()=>{
  if(frame)return pause();
  const start=performance.now()-1000*(+scrub.value===last?0:time(+scrub.value));
  show('play','Pause');
  function tick(now){
    const t=(now-start)/1000;
    seek(t);
    if(t>=duration)pause();else frame=requestAnimationFrame(tick);
  }
  frame=requestAnimationFrame(tick);
};
map.onclick=event=>{
  const {x,y}=new DOMPoint(event.clientX,event.clientY).matrixTransform(map.getScreenCTM().inverse());
  let best=Infinity,index=0;
  samples.forEach(([,px,py],i)=>{
    const d=(px-x)**2+(py-y)**2;
    if(d<best){best=d;index=i}
  });
  pause();update(index);
};
scrub.max=last;
scrub.oninput=()=>{pause();update(+scrub.value)};
update(0);
</script>
"""
