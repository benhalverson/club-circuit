"""Train a B74.2 setup and line on the fresh Nor-Cal CCW preset in Unreal."""
import argparse
from bisect import bisect_left
from contextlib import contextmanager
import csv
import hashlib
import json
import math
import os
from pathlib import Path
import shutil
from statistics import median
import subprocess
import sys
import time
from uuid import uuid4

from race_air import run_checks
from race_line import Track, audit_lap, verify_lap
from race_report import write_report
from race_search import MOTOR_CLASSES, search
from race_setup import norcal_prep, snapshot_edit

ROOT = Path(__file__).resolve().parents[1]
PROJECT = ROOT / "RCRacingPractice.uproject"
SAVED = ROOT / "Saved"
EDITOR = Path(r"E:\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe")


def write_json(file, value):
    tmp = file.with_suffix(".tmp")
    tmp.write_text(json.dumps(value, ensure_ascii=False, allow_nan=False, indent=2), encoding="utf-8")
    tmp.replace(file)


def read_json(file):
    return json.loads(file.read_text(encoding="utf-8-sig"))


def target_signature(line, air_pitch_deg=None):
    # Keep existing target-only checkpoints readable. When takeoff cues
    # differ the driving policy is different even with identical waypoints.
    command = line if air_pitch_deg is None else [line, air_pitch_deg]
    return hashlib.sha256(json.dumps(command, allow_nan=False).encode()).hexdigest()


def line_signature(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def await_result(folder, process, name, timeout):
    deadline = time.monotonic() + timeout
    path = folder / name
    while not path.exists():
        if (folder / "error.json").exists():
            raise RuntimeError(read_json(folder / "error.json")["error"])
        if process.poll() is not None:
            raise RuntimeError(f"Unreal exited with status {process.returncode} waiting for {name}")
        if time.monotonic() >= deadline:
            raise RuntimeError(f"Unreal did not produce {name} within {timeout}s. Check the editor build.")
        time.sleep(.04)
    return read_json(path)


@contextmanager
def simulator(editor, folder, practice=False):
    """Run one standalone world. Files are private to this UUID."""
    session = folder.parent.name if practice else folder.name
    args = [str(editor), str(PROJECT), "/Game/ClubCircuit/Lvl_Carpet_Editor", "-game",
            "-NoLiveCoding", "-NoSplash", "-NoP4", f"-RaceSession={session}", f"-abslog={folder / 'ue.log'}",
            "-ExecCmds=ClubCircuit.B74.Trials"]
    if practice:
        args += ["-B74PracticeLine", f"-UserDir={folder.parent}", "-windowed"]
    else:
        args += ["-NullRHI", "-NoSound", "-Unattended", "-benchmark", "-FPS=120", "-B74StandaloneTest", "-B74Race"]
    with subprocess.Popen(args, cwd=ROOT) as process:
        try:
            course = await_result(folder, process, "track.json", 240)
            yield course, process
        finally:
            (folder / "stop").touch()
            try:
                process.wait(timeout=45)
            except subprocess.TimeoutExpired:
                # This handle refers only to the isolated child launched above.
                process.terminate()
                process.wait(timeout=20)
        if process.returncode:
            raise RuntimeError(f"Unreal exited with status {process.returncode}")


def clip_trace(source, output, start, duration):
    """Cut a physics trace at the two interpolated timing-loop crossings."""
    with source.open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.reader(stream)
        keys = next(reader, [])
        if keys[:1] != ["time_s"] or "contacts" not in keys or len(set(keys)) != len(keys):
            raise ValueError("Missing or ambiguous telemetry columns")
        contacts = keys.index("contacts")
        landing = keys.index("landing_mask") if "landing_mask" in keys else None
        rows = [[float(x) for x in row] for row in reader]
    if (not math.isfinite(start) or not math.isfinite(duration) or duration <= 0
            or any(len(row) != len(keys) or not all(map(math.isfinite, row))
                   or row[contacts] not in range(16)
                   or (landing is not None and (not row[landing].is_integer() or not 0 <= row[landing] < 2**24))
                   for row in rows)):
        raise ValueError("Invalid lap times or physics sample")
    ts = [r[0] for r in rows]
    end = start + duration
    if (len(ts) < 2 or ts[0] > start + 1e-7 or ts[-1] < end - 1e-7
            or any(t2 <= t1 for t1, t2 in zip(ts, ts[1:]))):
        raise ValueError("Telemetry does not span a complete ordered lap")

    def interpolate(t):
        i = min(len(ts)-1, max(1, bisect_left(ts, t)))
        alpha = min(1., max(0., (t - ts[i-1]) / (ts[i] - ts[i-1])))
        a, b = rows[i-1], rows[i]
        out = [t]
        for key, x, y in zip(keys[1:], a[1:], b[1:]):
            if key in ("contacts", "landing_mask", "steering", "throttle", "brake", "target_m_s",
                       "esc_throttle", "esc_brake"):
                out.append(x if alpha < 1 else y)
            elif key == "yaw_deg":
                out.append((x + alpha*((y-x+180) % 360 - 180) + 180) % 360 - 180)
            else:
                out.append(x + alpha*(y-x))
        return out

    lap = [interpolate(start), *(r for r in rows if start + 1e-8 < r[0] < end - 1e-8), interpolate(end)]
    with output.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(keys)
        for row in lap:
            row[0] = round(row[0]-start, 9)
            row[contacts] = int(row[contacts])
            if landing is not None:
                row[landing] = int(row[landing])
            writer.writerow(row)


def check_trial(result, course, trial_id, edits, variant, validate):
    if result["id"] != trial_id or result["variant"] != variant:
        raise ValueError("Unreal returned a different trial")
    if not result["valid"]:
        result.update(seconds=None, sectors=[])
        return
    bias = (1 if variant % 2 else -1) * ((variant + 1) // 2)
    x, y = course["start"]
    if (not math.isclose(math.dist(result["spawn"], (x, y+1.5*bias)), 0., abs_tol=.001)
            or not math.isclose((result["spawn_yaw"] - .25*bias) % 360, 180., abs_tol=.001)
            or not math.isclose(result["steering_scale"], 1 + .008*bias)):
        raise ValueError("Trial used a different start or steering response")
    if validate and ("warmup" not in result or not math.isclose(
            result["warmup"]["start_time"] + result["warmup"]["seconds"], result["start_time"], abs_tol=1e-6)):
        raise ValueError("Missing or interrupted validation warm-up")
    for lap in ([result["warmup"], result] if validate else [result]):
        splits = lap["sectors"]
        if (not math.isfinite(lap["start_time"]) or lap["start_time"] < 0
                or len(splits) != len(course["gates"]) or not all(math.isfinite(t) and t > 0 for t in splits)
                or not math.isclose(sum(splits), lap["seconds"], abs_tol=1e-6)):
            raise ValueError("Lap duration does not match the complete set of split times")
    expected = dict(course["board"])
    fitted = set()
    for key, value in edits.items():
        if key.endswith((" height delta mm", " camber delta deg")):
            part = "collar" if "height" in key else "link"
            if float(value) != 0:
                fitted.update(f"{key[0]}{side} {part}" for side in "LR")
        else:
            name, applied_value = snapshot_edit(key, value)
            expected[name] = applied_value
    applied = result["board"]
    if (applied.keys() != expected.keys() or not fitted <= applied.keys()
            or any(applied[k] != v for k, v in expected.items() if k not in fitted)
            or any(not math.isfinite(float(applied[k])) or float(applied[k]) == float(expected[k]) for k in fitted)):
        raise ValueError(f"Trial {trial_id} did not apply exactly the requested board values")


def typical(results, ids):
    group = [results[i-1] for i in ids]
    if not group or not all(r["valid"] for r in group):
        return None
    middle = median(r["seconds"] for r in group)
    return min(group, key=lambda r: abs(r["seconds"]-middle))


def jump_issue(audit, jumps):
    """A setup recommendation requires the same complete route on both laps."""
    if not jumps:
        return ""
    if (audit["visit_order"] != list(range(len(jumps)))
            or len(audit["jumps"]) != len(jumps)):
        return "Missed or repeated jump"
    for i, (jump, measured) in enumerate(zip(jumps, audit["jumps"]), 1):
        if jump["type"] == "double" and (not measured["gap_samples"] or measured["gap_contact_samples"]
                                         or not measured["touchdown_on_landing"]):
            return f"Double {i} missed a clean landing"
    return ""


def route_issue(audit, jumps):
    """Require a positive clearance bound between recorded physics samples, too."""
    gap = audit["clearance_lower_bound_cm"]
    if not math.isfinite(gap) or gap <= 0:
        # This is a conservative lower bound. It cannot prove an impact.
        return "Positive barrier clearance unverified"
    return jump_issue(audit, jumps)


def validate_stint(folder, course, result):
    """Apply the same route checks to training laps and both validation laps."""
    trial = result["id"]
    validation = "warmup" in result
    laps = ([(result["warmup"], "Warm-up", f"{trial}.warmup.csv"),
             (result, "Flying lap", f"{trial}.csv")] if validation else [(result, "Training", "training.csv")])
    for lap, label, filename in laps:
        path = folder / "validation" / filename
        clip_trace(folder / "trace.csv", path, lap["start_time"], lap["seconds"])
        verify_lap(path, course["gates"], lap["sectors"])
        lap["audit"] = audit_lap(path, course)
        if course.get("jumps") and not (lap["audit"].get("fitted_footprint") and lap["audit"].get("landing_masks")):
            raise ValueError("Missing wheel telemetry. Rebuild the project with Optimize-B74.ps1 -Build.")
        reason = route_issue(lap["audit"], course.get("jumps"))
        if reason and result["valid"]:
            result.update(valid=False, practice_valid=True, reason=f"{label} · {reason}")
        if not validation:
            path.unlink(missing_ok=True)
    if validation and result["valid"]:
        shutil.copyfile(folder / "trial.sav", folder / "validation" / f"{trial}.sav")


def train(folder, course, process, args):
    track = Track(course)
    results = []
    validation = folder / "validation"
    validation.mkdir()
    print(f"{course['layout']}, {track.length/100:.2f} m. Saved board {course['revision']}.", flush=True)
    fingerprint = hashlib.sha256(json.dumps(course, sort_keys=True).encode()).hexdigest()
    initial = read_json(args.resume) if args.resume else None
    if initial and initial.get("course_and_board") != fingerprint:
        raise ValueError("Resume file uses a different track or B74.2 board")
    if initial and "targets_sha256" in initial:
        policy = initial["policy"]
        if target_signature(track.plan(policy), policy.get("air_pitch_deg")) != initial["targets_sha256"]:
            raise ValueError("The driving targets have changed since this checkpoint")
    best = None

    def evaluate(policy, setup, phase, variant):
        nonlocal best
        trial_id = len(results)+1
        validate = phase == "validation"
        # The first lap of a validation stint serves as a full warm-up.
        # Requiring it to be clean also rules out cuts into a timed start.
        request = dict(id=trial_id, variant=variant, warmup=int(validate), setup=setup, line=track.plan(policy))
        if "air_pitch_deg" in policy:
            request["air_pitch_deg"] = policy["air_pitch_deg"]
        write_json(folder / "request.json", request)
        result = await_result(folder, process, "result.json", 180)
        (folder / "result.json").unlink()
        check_trial(result, course, trial_id, setup, variant, validate)
        result.update(phase=phase, policy=policy, setup=setup,
                      targets_sha256=target_signature(request["line"], request.get("air_pitch_deg")))
        if result["valid"]:
            if norcal_prep(result["board"]):
                raise ValueError("Nor-Cal front glue, rear prep, front bar or blinky timing was not applied")
            validate_stint(folder, course, result)
        if result["valid"]:
            time_label = f"{result['seconds']:.3f} s"
            if not validate and (best is None or result["seconds"] < best):
                best = result["seconds"]
                write_json(folder / "checkpoint.json", dict(policy=policy, setup=setup,
                                                             targets_sha256=result["targets_sha256"],
                                                             motor=result["board"]["Wind T"],
                                                             course_and_board=fingerprint))
        else:
            time_label = f"{result['reason']} at {result['progress']:.0%}"
        results.append(result)
        with (folder / "trials.jsonl").open("a", encoding="utf-8") as out:
            out.write(json.dumps(result, ensure_ascii=False, allow_nan=False) + "\n")
        print(f"{trial_id:4}  {phase:<11}  {time_label:<28}  {setup}", flush=True)
        return result

    decision = search(track, course["board"], evaluate, args.budget, args.repeats, args.seed,
                      initial=initial, motor=args.motor)
    decision.update(budget=args.budget, repeats=args.repeats, seed=args.seed, course_and_board=fingerprint)
    return results, decision


def export_result(folder, validation, course, results, decision):
    selected = typical(results, decision["winner"])
    baseline = typical(results, decision["baseline"])
    decision["representative"] = selected["id"] if selected else None
    decision["median_s"] = {}
    for label in ("baseline", "matched", "winner"):
        group = [results[i-1] for i in decision[label]]
        complete = group and all(r["valid"] for r in group)
        decision["median_s"][label] = median(r["seconds"] for r in group) if complete else None
    if selected:
        # Show an actually driven validation lap near the median, never a
        # stitched ideal lap. Overlay a saved-board lap with the same variant.
        trial_id = selected["id"]
        if "targets_sha256" in selected:
            line = Track(course).plan(selected["policy"])
            if target_signature(line, selected["policy"].get("air_pitch_deg")) != selected["targets_sha256"]:
                raise ValueError("Recorded targets have changed during the study")
            with (folder / "targets.csv").open("w", encoding="utf-8", newline="") as file:
                out = csv.writer(file)
                out.writerow(("x_cm", "y_cm", "speed_cm_s"))
                out.writerows(line)
        if folder.is_relative_to(SAVED / "Racing"):
            launcher = os.path.relpath(ROOT / "Optimize-B74.ps1", folder).replace("/", "\\")
            (folder / "Drive.cmd").write_text(
                f'@echo off\npowershell.exe -NoProfile -File "%~dp0{launcher}" -Practice "%~dp0winner.json"\n'
                'if errorlevel 1 pause\n', encoding="ascii", newline="\r\n")
        shutil.copyfile(validation / f"{trial_id}.csv", folder / "line.csv")
        shutil.copyfile(validation / f"{trial_id}.sav", folder / "B74Board.sav")
        if baseline:
            match = next(i for i in decision["baseline"] if results[i-1]["variant"] == selected["variant"])
            shutil.copyfile(validation / f"{match}.csv", folder / "baseline.csv")
        if decision["matched"] != decision["baseline"] and typical(results, decision["matched"]):
            match = next(i for i in decision["matched"] if results[i-1]["variant"] == selected["variant"])
            shutil.copyfile(validation / f"{match}.csv", folder / "matched.csv")
        write_json(folder / "winner.json", dict(selected, course_and_board=decision["course_and_board"],
                                               line_sha256=line_signature(folder / "line.csv")))
    write_json(folder / "summary.json", decision)
    write_report(folder, course, results, decision)


def publish(folder, course, results, decision):
    validation = folder / "validation"
    if "comparison" in decision:
        other = folder / "comparison"
        other.mkdir(exist_ok=True)
        write_json(other / "track.json", course)
        paired = dict(decision, **decision["comparison"])
        del paired["comparison"]
        export_result(other, validation, course, results, paired)
    export_result(folder, validation, course, results, decision)
    for name in ("trace.csv", "trial.sav"):
        (folder / name).unlink(missing_ok=True)
    print("Report", folder / "report.html", flush=True)
    if "motor" in decision:
        print("Motor class", decision["motor"] + "T")
    for label, seconds in decision["median_s"].items():
        if seconds is not None:
            print(label.capitalize(), f"{seconds:.3f} s median")
    if decision["representative"] is None:
        print("No candidate completed all validation laps. No setup exported.", file=sys.stderr)
        return 2
    return 0


def check_air_controls(folder, course, process, winner_file, repeats):
    """Recreate the validated board and line, changing controls after liftoff only."""
    winner = read_json(winner_file)
    signature = hashlib.sha256(json.dumps(course, sort_keys=True).encode()).hexdigest()
    if (not winner.get("valid") or winner.get("phase") != "validation" or norcal_prep(winner["board"])
            or winner["course_and_board"] != signature):
        raise ValueError("AirCheck needs a stock-class winner for the current board and track")
    policy = winner["policy"]
    line = Track(course).plan(policy)
    if winner["targets_sha256"] != target_signature(line, policy.get("air_pitch_deg")):
        raise ValueError("AirCheck targets changed since this lap")

    def drive(request):
        write_json(folder / "request.json", request)
        result = await_result(folder, process, "result.json", 180)
        (folder / "result.json").unlink()
        return result

    write_json(folder / "air-source.json", winner)
    run_checks(folder, course, winner, line, repeats, drive)


def practice(editor, winner_file, folder):
    """Launch a manual drive with the selected board in its own Unreal user directory."""
    study = winner_file.parent
    winner = read_json(winner_file)
    original = read_json(study / "track.json")
    if not winner.get("valid") or winner.get("phase") != "validation":
        raise ValueError("Choose a validated winner.json")
    if norcal_prep(winner["board"]):
        raise ValueError("This board needs front glue, unglued rears, a fitted bar and zero boost and turbo. "
                         "Rerun the stock-class study before practice.")
    trace = study / "line.csv"
    # Gate replay checks the timing. Bind newer exports to the complete
    # measured trace as well, including jump height and trigger inputs.
    if "line_sha256" in winner and line_signature(trace) != winner["line_sha256"]:
        raise ValueError("line.csv does not match the validated lap")
    verify_lap(trace, original["gates"], winner["sectors"])
    with trace.open(encoding="utf-8-sig", newline="") as stream:
        guide = [[float(r["x_cm"]), float(r["y_cm"]), float(r["z_cm"]), float(r["brake"]) > .05]
                 for r in csv.DictReader(stream)]
    slots = folder / "SaveGames"
    slots.mkdir()
    shutil.copyfile(study / "B74Board.sav", slots / "B74Board.sav")
    if (SAVED / "Flysky.ini").is_file():
        shutil.copyfile(SAVED / "Flysky.ini", folder / "Flysky.ini")
    with simulator(editor, folder, practice=True) as (course, process):
        if (course["board"] != winner["board"] or
                any(course.get(k) != v for k, v in original.items() if k not in ("board", "readings", "revision"))):
            raise ValueError("The loaded practice board or Nor-Cal CCW geometry does not match this lap")
        write_json(folder / "request.json", dict(guide=guide))
        result = await_result(folder, process, "result.json", 60)
        if result["segments"] != len(guide)-1:
            raise ValueError("Unreal did not load the complete driven line")
        print("Drive the cyan line. Red marks brake input above 5%. This session uses separate saves.", flush=True)
        return process.wait()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--editor", type=Path, default=EDITOR, help="Path to UnrealEditor.exe (5.9)")
    parser.add_argument("--budget", type=int, default=120, help="Training attempts including the baseline")
    parser.add_argument("--repeats", type=int, default=5, help="Fresh two-lap stints per validation candidate")
    parser.add_argument("--seed", type=int, default=74, help="Reproducible search seed")
    parser.add_argument("--motor", choices=MOTOR_CLASSES,
                        help="Fix the motor wind on all laps. Defaults to the resumed or saved motor.")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--resume", type=Path, help="Start from a previous checkpoint.json or winner.json")
    mode.add_argument("--practice", type=Path, help="Drive a winner.json setup with the measured line in Unreal")
    mode.add_argument("--air-check", type=Path, help="Probe the airborne controls on every double using a winner.json")
    args = parser.parse_args()
    if args.practice and args.motor:
        parser.error("Practice uses the validated board's motor. Omit --motor.")
    if args.air_check and args.motor:
        parser.error("AirCheck uses the validated board's motor. Omit --motor.")
    if args.budget < (2 if args.resume else 1) or not 2 <= args.repeats <= 9:
        parser.error("Use a positive budget (at least 2 to resume) and 2–9 repeats")
    if not args.editor.is_file() or not PROJECT.is_file():
        parser.error("Use Windows Python and specify --editor with the full path to UnrealEditor.exe")
    save = SAVED / "SaveGames" / "B74Board.sav"
    if not args.practice and not save.is_file():
        parser.error("Save a B74.2 setup with F3 before training")
    folder = SAVED / "Racing" / uuid4().hex
    if args.practice:
        folder = SAVED / "Racing" / "Practice" / folder.name / "Saved"
    folder.mkdir(parents=True)
    print("Session", folder, flush=True)
    try:
        if args.practice:
            return practice(args.editor.resolve(), args.practice, folder)
        original = save.read_bytes()
        with simulator(args.editor.resolve(), folder) as (course, process):
            if args.air_check:
                check_air_controls(folder, course, process, args.air_check, args.repeats)
            else:
                results, decision = train(folder, course, process, args)
        if save.read_bytes() != original:
            raise RuntimeError("The source B74Board.sav changed during training. Check the saved baseline.")
        return 0 if args.air_check else publish(folder, course, results, decision)
    except (OSError, KeyError, ValueError, RuntimeError, subprocess.SubprocessError) as exc:
        print(f"Session failed. {exc}\nSee {folder / 'ue.log'}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
