"""Print the two validated Nor-Cal CCW studies as one self-contained pit guide."""

import argparse
import hashlib
from html import escape
import json
import math
from pathlib import Path
from statistics import median

from optimize_racing import line_signature, read_json, route_issue, typical
from race_line import audit_lap, geometry_signature, verify_lap
from race_report import CHANNELS, _group, _jump_entries, _trace
from race_setup import BLINKY, ESC_DEFAULTS, ESC_NAME, ESC_MANUAL, TIRE_PREP, norcal_prep

CLASSES = ("13.5", "17.5")
CHASSIS_MANUAL = "https://img2.associatedelectrics.com/pdf/cars_and_trucks/RC10B74.2/CE_Team/90044_RC10B742C_CE_Kit_Manual_1_17_2025.pdf"


def study(folder):
    c = read_json(folder / "track.json")
    w = read_json(folder / "winner.json")
    summary = read_json(folder / "summary.json")
    m = summary["motor"]
    digest = hashlib.sha256(json.dumps(c, sort_keys=True).encode()).hexdigest()
    if (
        m not in CLASSES
        or w["course_and_board"] != digest
        or summary["course_and_board"] != digest
        or geometry_signature(c) != read_json(Path(__file__).with_name("norcal_ccw.json"))["geometry"]
    ):
        raise ValueError("Guide requires the validated Nor-Cal CCW track and board")
    if (
        norcal_prep(w["board"])
        or not (TIRE_PREP | BLINKY).items() <= w["board"].items()
        or w["board"]["ESC model"] != ESC_NAME
        or float(w["board"]["Front bar mm"]) <= 0
    ):
        raise ValueError("Guide requires a fitted front bar, front glue only and the zero timing stock ESC")
    # A paired comparison nested inside a study uses its parent trial log.
    log = folder / "trials.jsonl"
    if not log.is_file() and folder.name == "comparison":
        log = folder.parent / "trials.jsonl"
    runs = [json.loads(line) for line in log.read_text(encoding="utf-8-sig").splitlines()]
    ids = summary["winner"]
    if not ids or not all(0 < j <= len(runs) and runs[j - 1]["id"] == j for j in ids):
        raise ValueError("Study has no complete winner group")
    selected = [runs[j - 1] for j in ids]
    group = _group(selected, summary["repeats"], c["board"] | {"Wind T": m})
    if not group or not all(
        a["valid"]
        and "warmup" in a
        and all(
            not route_issue(run["audit"], c["jumps"])
            and run["audit"].get("fitted_footprint")
            and run["audit"].get("landing_masks")
            for run in (a, a["warmup"])
        )
        for a in group
    ):
        raise ValueError("Each start requires two complete laps and fitted wheel telemetry")
    rep = typical(runs, ids)
    if (
        summary["representative"] != w["id"]
        or not all(w.get(k) == v for k, v in rep.items())
        or not math.isclose(median(a["seconds"] for a in group), summary["median_s"]["winner"])
    ):
        raise ValueError("Lap or setup differs from the validated group")
    path = folder / "line.csv"
    if line_signature(path) != w["line_sha256"]:
        raise ValueError("Measured line has changed")
    verify_lap(path, c["gates"], w["sectors"])
    if route_issue(audit_lap(path, c), c["jumps"]):
        raise ValueError("Measured line failed clearance or landing checks")
    _, lap = _trace(path, CHANNELS)
    marks = _jump_entries(c["jumps"], lap)
    if len(marks) != 6:
        raise ValueError("Expected six measured ramp entries")
    return c, w, group, dict(zip(CHANNELS, zip(*lap))), marks


def svgmap(c, r, marks, motor):
    w, h = c["room"]
    bank = c["bank_width"]
    x0 = -bank - w / 2
    y0 = -h / 2

    def points(arr):
        return " ".join(f"{x:.2f},{y:.2f}" for x, y in arr)

    drawing = [
        f'<svg viewBox="{x0 - 15} {y0 - 21} {w + bank + 30} {h + 42}" xmlns="http://www.w3.org/2000/svg">'
    ]

    def add(txt):
        drawing.append(txt)

    add(
        """<defs><pattern id="stripes" width="22" height="22" patternUnits="userSpaceOnUse" patternTransform="rotate(35)"><rect width="22" height="22" fill="#e2e8e9"/><path stroke="#c2d1d4" stroke-width="7" d="M0 0V22"/></pattern></defs>"""
    )
    add(
        f'<rect x="{x0}" width="{w + bank}" y="{y0}" height="{h}" fill="#f5f7f6" stroke="#aab9ba" stroke-width="7" rx="9"/>'
    )
    add(f'<rect x="{x0}" width="{bank}" y="{y0}" height="{h}" fill="#dfedec" />')
    for q in c["jumps"]:
        for i, area in enumerate(q["areas"]):
            if i == 2 and q["type"] == "double":
                continue
            add(f'<polygon points="{points(area)}" fill="url(#stripes)" stroke="#bcc9cb" stroke-width="2"/>')
    for rail in c["rails"]:
        add(
            f'<polyline points="{points(rail)}" stroke="#899da3" stroke-width="12.3" stroke-linecap="round" stroke-linejoin="round" fill="none" />'
        )
    for x, y in c["dots"]:
        add(f'<circle cx="{x}" cy="{y}" r="17.5" fill="#81af31" stroke="#415d12" stroke-width="3"/>')
    add(
        f'<polyline points="{points(c["gates"][0])}" stroke="#34485b" stroke-width="10" stroke-dasharray="17 9"/>'
    )
    t = r["time_s"]
    xy = list(zip(r["x_cm"], r["y_cm"]))
    gas = "#007d69"
    off = "#55687e"
    brake = "#dd4b1c"
    trig = [brake if b > 0.05 else gas if a > 0.05 else off for b, a in zip(r["brake"], r["throttle"])]
    add(
        f'<polyline points="{points(xy)}" stroke="#fdfdfb" stroke-width="30" fill="none" stroke-linejoin="round"/>'
    )
    starts = [0] + [i for i in range(1, len(trig) - 1) if trig[i] != trig[i - 1]] + [len(trig) - 1]
    for i, e in zip(starts, starts[1:]):
        add(
            f'<polyline points="{points(xy[i : e + 1])}" stroke="{trig[i]}" stroke-width="18" stroke-linecap="round" fill="none" stroke-linejoin="round"/>'
        )
    for j in [0.037, 0.115, 0.201, 0.292, 0.367, 0.474, 0.545, 0.619, 0.697, 0.756, 0.876, 0.95]:
        i = min(range(3, len(t) - 3), key=lambda n: abs(t[n] - t[-1] * j))
        x, y = xy[i]
        a = [b - a for a, b in zip(xy[i - 3], xy[i + 3])]
        add(
            f'<path d="M-30 -24 24 0 -30 24 -18 0 Z" fill="{trig[i]}" stroke="#ffffff" stroke-width="5" transform="translate({x} {y}) rotate({math.degrees(math.atan2(a[1], a[0]))})"/>'
        )

    def ft(p):
        return [v * 30.48 - d / 2 for v, d in zip(p, c["room"])]

    call = [(6.3, 18.1), (21.35, 7.05), (40.75, 20.6), (45.3, 41.5), (63.8, 33.9), (56.85, 7.25)]
    for q, ((i, _, _), anchor) in enumerate(zip(marks, call), 1):
        x, y = xy[i]
        ax, ay = ft(anchor)
        add(
            f'<path d="M{ax} {ay} L{x} {y}" stroke="#24394e" stroke-width="5"/><circle cx="{x}" cy="{y}" r="10" fill="white" stroke="#23384b" stroke-width="5"/><circle cx="{ax}" cy="{ay}" r="41" fill="#142f43" stroke="#fff" stroke-width="6"/><text x="{ax}" y="{ay + 19}" font-size="54" fill="white" text-anchor="middle" font-weight="800">{q}</text>'
        )
    add(
        '<text x="54" y="-465" fill="#23384b" font-size="44" font-weight="900" paint-order="stroke" stroke="#fff" stroke-width="10">LAP</text>'
    )
    add("</svg>")
    return "".join(drawing).replace("stripes", "stripes" + motor[:2])


def first_turn(course, lap):
    if min(lap["x_cm"]) < -course["room"][0] / 2:
        return "Turn off the bank close to the green marker."
    return "Stay on the flat carpet through the first turn."


def sheet(m, c, w, rs, r, marks):
    ts = [a["seconds"] for a in rs]
    med = median(ts)
    b = {k: escape(v) for k, v in w["board"].items()}
    readings = w["readings"]

    def info(a, v):
        return f'<div class="row"><span>{a}</span><b>{v}</b></div>'

    def pair(k):
        return f"{b['Front ' + k]} &nbsp;/&nbsp; {b['Rear ' + k]}"

    def sides(k):
        return f"{b['FL ' + k]} &nbsp;/&nbsp; {b['FR ' + k]}"

    ratio = float(b["Spur T"]) / float(b["Pinion T"]) * float(b["Internal"])
    sector = []
    for n, (i, name, z) in enumerate(marks, 1):
        offset = "Center" if abs(z) < 0.5 else f"{abs(z):.0f} in " + ("right" if z > 0 else "left")
        sector.append(
            f'<div class="ramp"><div class="name"><i>{n}</i>{name}</div><div><b>{r["speed_m_s"][i]:.2f}</b> m/s <span>{offset}</span></div></div>'
        )
    corners = ["FL", "FR", "RL", "RR"]
    readingshtml = "<table><tr><th>Corner</th>" + "".join(f"<th>{k}</th>" for k in corners) + "</tr>"
    for key, title in [
        ("height", "Height · mm"),
        ("camber", "Camber · °"),
        ("toe", "Toe in · °"),
        ("load", "Load · N"),
    ]:
        vals = [float(readings[v][key]) for v in corners]
        vals = [0 if abs(x) < 0.005 else x for x in vals]
        readingshtml += f"<tr><td>{title}</td>" + "".join(f"<td>{v:.2f}</td>" for v in vals) + "</tr>"
    readingshtml += "</table>"
    return f"""<article>
 <header><div><div class="kicker"><em>Club Circuit</em> &nbsp; / &nbsp; B74.2 &nbsp; 4WD &nbsp; / &nbsp; Stock · Blinky</div>
 <h1>Nor-Cal CCW <strong>{m}T</strong></h1></div>
 <div class="stats"><div>Median of {len(ts)}<b>{med:.3f} s</b></div><div>Best flying lap<b>{min(ts):.3f} s</b></div><div>Peak speed¹<b>{max(r["speed_m_s"]):.1f} m/s</b></div></div></header>
 <main><section><div class="title"><h2>Racing line</h2><div class="legend"><span>Throttle</span><span>Brake</span><span>Neutral</span></div></div>
 {svgmap(c, r, marks, m)}
 <div class="note">View from the driver’s stand. Color shows trigger input. Neutral is within 5% of center. Arrows show travel.</div>
 <div class="title second"><h2>Ramp entries</h2><div class="caption">From center, looking down the lane</div></div>
 <div class="entries">{"".join(sector)}</div>
 <div class="tip"><b>Line to practice</b> &nbsp; {first_turn(c, r)} Finish rotating on the tabletop and use one arc between the doubles. Cross both drops on a shallow diagonal. Set the angle before the last lip and keep clear of the divider.</div>
 </section>
 <aside><div class="title"><h2>Buggy setup</h2><div class="caption">Fresh preset</div></div>
 {info("Pinion / spur", b["Pinion T"] + "T &nbsp;/&nbsp; " + b["Spur T"] + "T")}
 {info("Final drive ratio", f"{ratio:.2f} ∶ 1")}
 {info("Center drive", b["Center drive"])}
 {info("Throttle / brake EPA", b["Throttle EPA %"] + "% &nbsp;/&nbsp; " + b["Brake EPA %"] + "%")}
 <div class="sub">Front &nbsp;/&nbsp; rear</div>
 {info("Shock oil · wt", pair("shock Oil wt"))}
 {info("Differential oil", pair("diff oil"))}
 {info("Anti-roll bars · mm", pair("bar mm"))}
 {info("Inserts", pair("insert"))}
 {info("Front tread", b["Front tread"].split(" 4062")[0])}
 {info("Rear tread", b["Rear tread"])}
 {info("Sidewall glue", pair("sidewall glue"))}
 <div class="sub">Front left &nbsp;/&nbsp; front right</div>
 {info("Inner stack · mm", sides("spacers"))}
 {info("Rack hole", sides("Rack hole"))}
 {info("Toe trim · °", sides("Toe trim °"))}
 <div class="title set"><h2>Settled readings</h2></div>{readingshtml}
 </aside></main>
 <footer><div>¹ Speed, line and ramp entries are from the {w["seconds"]:.3f} s Unreal lap. Times use the practice clock on the fresh Nor-Cal CCW preset.<br/>Use the saved board and the hardware settings on page 3. See the {m}T report for the full setup.</div>
 <div class="pageno">{m}T &nbsp; / &nbsp; {1 if m == "13.5" else 2}</div></footer>
 </article>"""


def hardware(runs):
    manual = CHASSIS_MANUAL
    boards = [r["board"] for r in runs]

    def one(b, key):
        default = ESC_DEFAULTS.get(key)
        value = b[key]
        return escape(default + "*" if default and value == "?" else value)

    def duo(b, key):
        return " / ".join([one(b, ax + " " + key) for ax in ("Front", "Rear")])

    def wheels(b, key):
        parts = []
        for ax in "FR":
            values = [one(b, ax + s + " " + key) for s in "LR"]
            parts.append(values[0] if values[0] == values[1] else " · ".join(values))
        return " / ".join(parts)

    def table(head, rows):
        return (
            "<table><tr><th>"
            + head
            + "</th><th>13.5T</th><th>17.5T</th></tr>"
            + "".join(
                "<tr><td>" + k + "</td>" + "".join(f"<td>{w}</td>" for w in vs) + "</tr>" for k, *vs in rows
            )
            + "</table>"
        )

    def row(label, fn):
        return [label, *[fn(b) for b in boards]]

    def rpair(label, key):
        return row(label, lambda b: duo(b, key))

    def rwheel(label, key):
        return row(label, lambda b: wheels(b, key))

    def width(r):
        p = r["readings"]
        return " / ".join(f"{p[a + 'R']['center_y_mm'] - p[a + 'L']['center_y_mm']:.1f}" for a in "FR")

    def pic(b, block, ax):
        x, y = [int(b[f"{ax}L {k}"]) for k in (block + " out", block + " up")]
        if any(b[f"{ax}L {k}"] != b[f"{ax}R {k}"] for k in (block + " out", block + " up")):
            raise ValueError("The mirrored pill chart requires equal left and right grid settings")
        a = '<svg class="grid" viewBox="-3 -3 66 66" xmlns="http://www.w3.org/2000/svg">'
        for u in range(-2, 3):
            for v in range(-2, 3):
                on = u == x and v == y
                a += f'<circle cx="{30 + 12 * u}" cy="{30 - 12 * v}" r="{6 if on else 2.2}" fill="{"#007860" if on else "#bbcacc"}"/>'
        return f'<div class="block"><h3>{block}</h3>' + a + f"</svg><small>{x:+d} / {y:+d}</small></div>"

    def pills(b):
        return '<div class="blocks">' + "".join(pic(b, k, a) for k, a in zip("ABCD", "FFRR")) + "</div>"

    geo = table(
        "Front / rear",
        [
            rwheel("Wheel hex · mm per side", "Hex mm"),
            ["Track width · mm", *[width(r) for r in runs]],
            rwheel("Axle insert · position", "Axle height"),
            rpair("Sway bar · mm", "bar mm"),
            rpair("Sidewall glue", "sidewall glue"),
            rpair("Shock tower hole", "shock Tower hole"),
            rpair("Shock arm hole · 1 = A", "shock Arm (1=A)"),
            rpair("Shock oil · wt", "shock Oil wt"),
            rpair("Differential oil", "diff oil"),
            row(
                "Front caster · °",
                lambda b: one(b, "FL Caster block °")
                if b["FL Caster block °"] == b["FR Caster block °"]
                else one(b, "FL Caster block °") + " / " + one(b, "FR Caster block °"),
            ),
            rwheel("Wheel shim forward · mm", "Shim forward mm"),
        ],
    )
    esc = table(
        "Stock class",
        [
            row("4A  Boost timing · °", lambda b: one(b, "Boost °")),
            row("5A  Turbo timing · °", lambda b: one(b, "Turbo °")),
            row("3A  Drag brake · %", lambda b: one(b, "Drag brake %")),
            row("3D  Max brake force · %", lambda b: one(b, "Max brake %")),
            row("Sim punch · %", lambda b: one(b, "Punch %")),
            row("Sim response · ms", lambda b: one(b, "Response ms")),
            row("Motor mechanical timing · °", lambda b: one(b, "Mechanical °")),
            row(
                "Throttle / brake EPA · %", lambda b: one(b, "Throttle EPA %") + " / " + one(b, "Brake EPA %")
            ),
            row(
                "Steering EPA · left / right %",
                lambda b: one(b, "Left EPA %") + " / " + one(b, "Right EPA %"),
            ),
        ],
    )
    return f'''<article class="setup-page">
 <header><div><div class="kicker"><em>Club Circuit</em> &nbsp; / &nbsp; B74.2 &nbsp; 4WD &nbsp; / &nbsp; Nor-Cal CCW</div><h1>Setup board <strong>Stock</strong></h1></div>
 <div class="stats"><div>Sidewall glue<b>Front only</b></div><div>ESC mode<b>Blinky</b></div></div></header>
 <main><section><h2>Suspension and track width</h2>
 {geo}
 <div class="note">Wheel center spacing is measured after settling. Hex thickness is per wheel. Width includes the effect of alignment.</div>
 <div class="title set"><h2>Arm mount pills</h2><div class="caption">Out / up &nbsp; · &nbsp; Both sides</div></div>
 <div class="pillsets"><div><b>13.5T</b>{pills(boards[0])}</div><div><b>17.5T</b>{pills(boards[1])}</div></div>
 <div class="note">A/B are front, C/D are rear. Each dot shows an F3 grid position. Mirror left and right. Positive moves out or up. The real insert offsets are 0.35 or 0.70 mm and the sim uses 0.5 or 1 mm.</div></section>
 <aside><h2>{ESC_NAME}</h2>
 {esc}
 <div class="tip"><b>Profile 1 &nbsp; · &nbsp; Zero Timing</b><br>Check for a slow red blink at neutral. Keep boost and turbo at 0°. Motor timing is listed separately.</div>
 <div class="note">* Simulator default for an unmeasured board field. The app’s punch and response values have no verified conversion to Hobbywing rate levels.</div>
 <div class="title set"><h2>Rear axle inserts</h2></div>
 <div class="hat">{"".join(f"<div><small>Position {n}</small><b>{n} ↑ &nbsp; {3 - n} ↓</b></div>" for n in (0, 1, 2, 3))}</div>
 <div class="note">The number above the axle identifies the rear insert position. Flip the insert for its complementary setting. Recheck ride height and camber after moving the axle.</div>
 </aside></main>
 <footer><div>Start from the saved B74.2 board. Apply hardware first, then match the settled measurements on the lap pages.<br>References &nbsp; <a href="{ESC_MANUAL}">Hobbywing XR10 Pro G3X Stock Spec</a> &nbsp; · &nbsp; <a href="{manual}#page=16">B74.2C rear inserts</a> &nbsp; · &nbsp; <a href="{manual}#page=26">Arm mount chart</a></div>
 <div class="pageno">Stock &nbsp; / &nbsp; 3</div></footer></article>'''


def make(folders):
    entries = [study(folder) for folder in folders]
    data = {v[1]["board"]["Wind T"]: v for v in entries}
    if set(data) != set(CLASSES):
        raise ValueError("Select one 13.5T and one 17.5T study")
    if len({v[1]["course_and_board"] for v in entries}) != 1:
        raise ValueError("The two studies must start on the same saved board and course")
    pages = "".join(sheet(m, *data[m]) for m in CLASSES)
    css = Path(__file__).with_suffix(".css").read_text(encoding="utf-8")
    return (
        '<!DOCTYPE html><html lang="en"><meta charset="utf-8"><title>Club Circuit · Nor-Cal CCW practice guide</title>'
        f"<style>{css}</style><body>{pages}{hardware([data[m][1] for m in CLASSES])}</body></html>"
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "studies",
        nargs=2,
        type=Path,
        metavar="folder",
        help="Folders containing both validated winner.json files",
    )
    parser.add_argument("--output", type=Path, default=Path("TrackGuide.html"))
    args = parser.parse_args()
    try:
        if args.output.suffix.lower() != ".html":
            parser.error("Select an .html file for the print guide")
        html = make(args.studies)
        # Avoid overwriting a study report or a previous print guide.
        with args.output.open("x", encoding="utf-8") as stream:
            stream.write(html)
    except (OSError, KeyError, ValueError, IndexError, TypeError) as exc:
        parser.error(str(exc))
    print(f"Open {args.output.resolve()} and print in landscape, or save as PDF.")


if __name__ == "__main__":
    main()
