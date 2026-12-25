"""Compare identical launches with a 3 × 3 matrix of airborne radio inputs."""
import csv
import json
from dataclasses import dataclass
from itertools import product
from math import dist, isfinite
from pathlib import Path
from statistics import mean


@dataclass
class Flight:
    trial: int
    launch: bytes
    rows: list
    contact: int
    sample: int

    @property
    def duration(self):
        return self.rows[self.contact]["time_s"] - self.rows[0]["time_s"]


def read_flight(path, lip, trial):
    """Measure from the first zero-contact sample to the first tire contact."""
    with path.open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream)
        rows = [{key: float(value) for key, value in row.items()} for row in reader]
    if (any(not all(map(isfinite, r.values())) or r["contacts"] not in range(16) for r in rows)
            or any(not 0 < b["time_s"] - a["time_s"] < .009 for a, b in zip(rows, rows[1:]))):
        raise ValueError("Missing or invalid flight samples")
    for i, r in enumerate(rows[1:], 1):
        if (r["contacts"] or not rows[i-1]["contacts"] or dist(lip, (r["x_cm"], r["y_cm"])) >= 130):
            continue
        j = next((k for k in range(i+1, len(rows)) if rows[k]["contacts"]), None)
        if j is None:
            break
        if rows[j]["time_s"] - r["time_s"] <= .2:
            continue
        if any(b["time_s"] - a["time_s"] > .005 for a, b in zip(rows[i:j], rows[i+1:j+1])):
            raise ValueError("Missing airborne physics sample")
        sample = min(range(i, j), key=lambda k: abs(rows[k]["time_s"] - r["time_s"] - .2))
        if abs(rows[sample]["time_s"] - r["time_s"] - .2) > .0021:
            break
        # Include the header, all approach samples and lift-off. Radio probes
        # start on the next controller update after contact is lost.
        launch = b"".join(path.read_bytes().splitlines(keepends=True)[:i+2])
        return Flight(trial, launch, rows[i:], j-i, sample-i)
    raise ValueError(f"Trial {trial} lacks a complete flight through 200 ms at this double")


def _angle(a, b):
    return abs((a - b + 180) % 360 - 180)


def compare(flights, motor, jump, repeat):
    """Keep the whole trigger group aligned, including spin and the contact boundary."""
    coast = flights[0, 0]
    # The radio updates at 120 Hz, so the first changed command is one or
    # two physics samples after lift-off. Verify it stays held until landing.
    change = next((i for i in (1, 2) if len({
        (f.rows[i]["steering"], f.rows[i]["throttle"], f.rows[i]["brake"]) for f in flights.values()
    }) > 1), None)
    if change is None:
        raise ValueError("Airborne radio commands did not change on the first controller update")
    result = []
    for trigger, steering in product((0, 1, -1), (0, -1, 1)):
        test = flights[trigger, steering]
        center = flights[trigger, 0]
        if test.launch != coast.launch:
            raise ValueError(f"Trial {test.trial} did not match the approach and takeoff")
        p = test.rows[test.sample]
        command = (steering, max(trigger, 0), max(-trigger, 0))
        if any((r["steering"], r["throttle"], r["brake"]) != command
               for r in test.rows[change:test.contact]):
            raise ValueError(f"Trial {test.trial} did not hold the requested inputs through flight")
        n = min(test.contact, center.contact)
        aligned = list(zip(test.rows[:n], center.rows[:n]))
        if any(a["time_s"] != b["time_s"] for a, b in aligned):
            raise ValueError("Flight sample clocks differ")
        metrics = dict(motor=motor, jump=jump, repeat=repeat, trial=test.trial, steering=steering,
                       trigger=trigger, airtime_s=round(test.duration, 6),
                       command_s=round(test.rows[change]["time_s"]-test.rows[0]["time_s"], 6),
                       sample_s=round(p["time_s"]-test.rows[0]["time_s"], 6),
                       pitch_vs_coast_deg=round(p["pitch_deg"]-coast.rows[coast.sample]["pitch_deg"], 5),
                       mean_wheel_rad_s=round(mean(p[c+"_rad_s"] for c in ("fl", "fr", "rl", "rr")), 5),
                       airtime_vs_center_s=round(test.duration-center.duration, 6))
        for key in ("pitch_deg", "roll_deg", "yaw_deg", "fl_deg", "fr_deg", "esc_throttle", "esc_brake"):
            metrics[key] = p[key]
        for key in ("pitch_deg", "roll_deg", "yaw_deg"):
            metrics["max_steer_delta_"+key] = round(max(_angle(a[key], b[key]) for a, b in aligned), 6)
        metrics["max_steer_delta_cm"] = round(max(dist([a[k] for k in ("x_cm", "y_cm", "z_cm")],
                                                       [b[k] for k in ("x_cm", "y_cm", "z_cm")])
                                                  for a, b in aligned), 6)
        result.append(metrics)
    return result


def plot_samples(flights):
    """Time in ms and actual samples up to and including first wheel contact."""
    traces = {}
    for (trigger, steer), flight in flights.items():
        traces[f"{trigger},{steer}"] = [
            [round((r["time_s"] - flight.rows[0]["time_s"]) * 1000, 3),
             r["pitch_deg"], r["roll_deg"], r["yaw_deg"], r["fl_deg"], r["fr_deg"],
             round(mean(r[c + "_rad_s"] for c in ("fl", "fr", "rl", "rr")), 3)]
            for r in flight.rows[:flight.contact + 1]
        ]
    return traces


def write_report(path, studies):
    """Create an offline viewer. Embed data as JSON without allowing closing HTML tags."""
    data = json.dumps(studies, allow_nan=False, separators=(",", ":")).replace("<", r"\u003c")
    template = Path(__file__).with_suffix(".html").read_text(encoding="utf-8")
    path.write_text(template.replace("__SESSIONS__", data), encoding="utf-8")


def run_checks(folder, course, winner, line, repeats, drive):
    """Run non-scoring trials. Each file retains the complete trace from spawn."""
    results = []
    studies = []
    for index, jump in enumerate(course["jumps"]):
        if jump["type"] != "double":
            continue
        reference = None
        for repeat in range(1, repeats+1):
            flights = {}
            for trigger, steer in product((0, 1, -1), (0, -1, 1)):
                trial = len(results)+len(flights)+1
                req = dict(id=trial, variant=0, warmup=0, setup=winner["setup"], line=line,
                           air_probe=index, probe_trigger=trigger, probe_steering=steer)
                if "air_pitch_deg" in winner["policy"]:
                    req["air_pitch_deg"] = winner["policy"]["air_pitch_deg"]
                response = drive(req)
                if (response["id"] != trial or response["variant"] or response["valid"]
                        or response.get("board") != winner["board"]):
                    raise ValueError(f"Air trial {trial} changed the board, start or scoring mode")
                path = folder / f"flight-{trial}.csv"
                (folder / "trace.csv").replace(path)
                flights[trigger, steer] = read_flight(path, jump["position"], trial)
            if reference is None:
                reference = flights[0, 0].launch
            if flights[0, 0].launch != reference:
                raise ValueError("Repeated takeoffs differed")
            block = compare(flights, winner["board"]["Wind T"], index+1, repeat)
            studies.append({"measurements": block, "traces": plot_samples(flights)})
            results.extend(block)
            peak = max(value for r in block for key, value in r.items()
                       if key.startswith("max_steer_delta_") and key.endswith("_deg"))
            print(f"Jump {index+1}, repeat {repeat}. Nose at 200 ms "
                  f"coast {block[0]['pitch_deg']:.2f}°, throttle {block[3]['pitch_deg']:.2f}°, "
                  f"brake {block[6]['pitch_deg']:.2f}°. "
                  f"Largest steering effect {peak:.4f}°.",
                  flush=True)
    if not results:
        raise ValueError("The course has no doubles")
    path = folder / "air-controls.csv"
    with path.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(results[0]))
        writer.writeheader()
        writer.writerows(results)
    print("Air test", path, flush=True)
    viewer = folder / "air-controls.html"
    write_report(viewer, studies)
    print("Flight viewer", viewer, flush=True)
