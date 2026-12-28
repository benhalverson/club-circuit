"""Check the Windows runner's validation and export without launching Unreal."""
from contextlib import nullcontext, redirect_stderr, redirect_stdout
import csv
import hashlib
from io import StringIO
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Scripts"))
import optimize_racing as runner
sys.path.pop(0)


class TraceTests(unittest.TestCase):
    def test_changed_jump_cues_are_distinct_driving_targets(self):
        line = [[1, 2, 300]]
        flat = runner.target_signature(line)
        cues = runner.target_signature(line, [-12])
        self.assertNotEqual(flat, cues)
        self.assertNotEqual(cues, runner.target_signature(line, [-18]))

    header = "time_s,x_cm,yaw_deg,throttle,brake,esc_brake,steering,contacts\n"
    data = "5,50,179,.5,0,0,-.5,15\n6,60,-179,0,.8,.64,.2,0\n7,70,-177,0,.6,.48,.1,3\n"

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.raw = Path(tmp.name) / "trace.csv"
        self.output = Path(tmp.name) / "out.csv"
        self.raw.write_text(self.header + self.data)

    def test_clock_cut_interpolates_position_and_wrapped_yaw_but_holds_inputs(self):
        runner.clip_trace(self.raw, self.output, 5.5, 1.25)
        with self.output.open(newline="") as stream:
            rows = [list(map(float, row)) for row in list(csv.reader(stream))[1:]]
        self.assertEqual(rows, [[0, 55, -180, .5, 0, 0, -.5, 15],
                                [.5, 60, -179, 0, .8, .64, .2, 0],
                                [1.25, 67.5, -177.5, 0, .8, .64, .2, 0]])

    def test_exact_endpoints_do_not_duplicate_samples(self):
        runner.clip_trace(self.raw, self.output, 5, 2)
        with self.output.open(newline="") as stream:
            rows = list(csv.DictReader(stream))
        self.assertEqual([r["contacts"] for r in rows], ["15", "0", "3"])
        self.assertEqual([float(r["time_s"]) for r in rows], [0, 1, 2])

    def test_landing_bits_are_never_interpolated_or_rounded(self):
        self.raw.write_text("time_s,contacts,landing_mask\n5,15,1048576\n6,0,0\n7,4,64\n")
        runner.clip_trace(self.raw, self.output, 5.5, 1.25)
        with self.output.open(newline="") as stream:
            self.assertEqual([r["landing_mask"] for r in csv.DictReader(stream)], ["1048576", "0", "0"])
        for invalid in ("1.5", "-1", str(2**24)):
            self.raw.write_text(f"time_s,contacts,landing_mask\n5,0,0\n6,15,{invalid}\n")
            with self.assertRaises(ValueError):
                runner.clip_trace(self.raw, self.output, 5, 1)

    def test_missing_out_of_order_or_nonphysical_samples_do_not_publish(self):
        for data in ("", self.data, self.header, self.header + "\n",
                     self.header + self.data.replace("15", "16"),
                     self.header + self.data.replace("15", "1.5"),
                     self.header + self.data.replace("50", "nan"),
                     self.header + self.data.replace("6,60", "5,60"),
                     self.header + self.data.replace("7,70", "6.5,70")):
            with self.subTest(data=data), self.assertRaises(ValueError):
                self.raw.write_text(data)
                runner.clip_trace(self.raw, self.output, 5, 2)
        self.assertFalse(self.output.exists())


class ResultTests(unittest.TestCase):
    def setUp(self):
        self.track = dict(start=[10, 20], gates=[0, 1],
                          board={"Pinion T": "25", "FL spacers": "0", "FR spacers": "0",
                                 "FL link": "66", "FR link": "65", "Base RPM": "30000"})
        self.edits = {"FL Inner stack mm": "1", "FR Inner stack mm": "1", "Front camber delta deg": "-1"}
        fitted = self.track["board"] | {"FL spacers": "1", "FR spacers": "1", "FL link": "65", "FR link": "64"}
        self.run = dict(id=1, variant=3, valid=True, spawn=[10, 23], spawn_yaw=-179.5, steering_scale=1.016,
                        board=fitted, warmup=dict(start_time=2, seconds=16, sectors=[10, 6]),
                        start_time=18, seconds=15, sectors=[10, 5])

    def check(self, **changes):
        runner.check_trial(self.run | changes, self.track, 1, self.edits, 3, True)

    def test_spacer_keys_and_axle_adjustments(self):
        self.check()
        for change in ({"Base RPM": "30500"}, {"FL spacers": "0"}, {"FR link": "65.00"},
                       {"FL link": "nan"}, {"extra field": "2"}):
            with self.subTest(change=change), self.assertRaisesRegex(ValueError, "board"):
                self.check(board=self.run["board"] | change)

    def test_fresh_matched_starts_and_two_complete_laps(self):
        for change in (dict(id=7), dict(variant=1), dict(spawn_yaw=180), dict(spawn=[10, 20]),
                       dict(steering_scale=1), dict(start_time=18.02), dict(sectors=[15]),
                       dict(seconds=14), dict(warmup=self.run["warmup"] | dict(sectors=[16, 0]))):
            with self.subTest(change=change), self.assertRaises(ValueError):
                self.check(**change)
        del self.run["warmup"]
        with self.assertRaisesRegex(ValueError, "warm-up"):
            self.check()

    def test_invalid_trial_cannot_retain_score(self):
        record = dict(id=1, variant=0, valid=False, seconds=5, sectors=[5], reason="Barrier clearance")
        runner.check_trial(record, self.track, 1, {}, 0, False)
        self.assertIsNone(record["seconds"])
        self.assertEqual(record["sectors"], [])


class MotorTests(unittest.TestCase):
    def test_invalid_class_and_practice_override_are_rejected_before_launch(self):
        for options in (["--motor", "9.5"], ["--motor", "13.5", "--practice", "winner.json"],
                        ["--motor", "17.5", "--air-check", "winner.json"]):
            error = StringIO()
            with self.subTest(options=options), patch.object(sys, "argv", ["runner", *options]), \
                    redirect_stderr(error), self.assertRaises(SystemExit) as exc:
                runner.main()
            self.assertEqual(exc.exception.code, 2)
            self.assertIn("--motor", error.getvalue())

    def test_trial_and_exported_setup_pin_wind_without_changing_the_saved_course(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        folder = Path(tmp.name)
        course = dict(layout="Nor-Cal", revision="A", start=[0, 0], room=[2000, 1200],
                      center=[[0, 0], [500, 0], [500, 500], [0, 500], [0, 0]],
                      gates=[[[100, -50], [100, 50]]], board={"Wind T": "17.5", "Base RPM": "30000"})
        runner.write_json(folder / "track.json", course)
        args = SimpleNamespace(budget=1, repeats=2, seed=74, resume=None, motor="13.5")

        def reply(path, process, name, timeout):
            request = runner.read_json(path / "request.json")
            self.assertEqual(request["setup"], {"Wind T": "13.5"})
            variant = request["variant"]
            (path / name).touch()
            (path / "trial.sav").write_bytes(b"13.5")
            return dict(id=request["id"], variant=variant, valid=True, spawn=[0, 1.5*variant],
                        spawn_yaw=180+.25*variant, steering_scale=1+.008*variant,
                        board=course["board"] | request["setup"], start_time=21., seconds=20., sectors=[20.],
                        warmup=dict(start_time=1., seconds=20., sectors=[20.]))

        with patch.object(runner, "await_result", side_effect=reply), \
                patch.object(runner, "clip_trace", side_effect=lambda src, dest, *_: dest.touch()), \
                patch.object(runner, "verify_lap"), patch.object(runner, "audit_lap", return_value={"clearance_lower_bound_cm": 3.}), \
                patch.object(runner, "write_report"), redirect_stdout(StringIO()):
            results, decision = runner.train(folder, course, None, args)
            self.assertEqual(runner.publish(folder, course, results, decision), 0)
        self.assertEqual(len(results), 3)
        self.assertEqual(decision["motor"], "13.5")
        for name in ("checkpoint.json", "winner.json"):
            record = runner.read_json(folder / name)
            self.assertEqual(record["setup"], {"Wind T": "13.5"})
            self.assertEqual(record["course_and_board"], decision["course_and_board"])
            self.assertEqual(record["targets_sha256"], runner.target_signature(
                runner.Track(course).plan(record["policy"])))
        self.assertEqual((folder / "targets.csv").read_text().splitlines()[0], "x_cm,y_cm,speed_cm_s")
        altered = folder / "old"
        altered.mkdir()
        record["targets_sha256"] = "changed"
        args.resume = altered / "candidate.json"
        runner.write_json(args.resume, record)
        with self.assertRaisesRegex(ValueError, "driving targets"), redirect_stdout(StringIO()):
            runner.train(altered, course, None, args)
        self.assertEqual(course, runner.read_json(folder / "track.json"))
        self.assertEqual(course["board"]["Wind T"], "17.5")


class RouteTests(unittest.TestCase):
    def test_unverified_clearance_keeps_the_practice_clock_but_blocks_an_export(self):
        clear = {"clearance_lower_bound_cm": .015}
        self.assertFalse(runner.route_issue(clear, []))
        for gap in (-.012116, 0., float("nan"), float("inf")):
            bad = {"clearance_lower_bound_cm": gap}
            for label, reports in (("Flying lap", [clear, bad]), ("Warm-up", [bad, clear])):
                result = dict(id=8, start_time=15., seconds=14.99, sectors=[14.99], valid=True,
                              warmup=dict(start_time=0., seconds=15., sectors=[15.]))
                with patch.object(runner, "clip_trace"), patch.object(runner, "verify_lap"), \
                        patch.object(runner, "audit_lap", side_effect=reports), \
                        patch.object(runner.shutil, "copyfile") as export:
                    runner.validate_stint(Path("run"), dict(gates=[], jumps=[]), result)
                export.assert_not_called()
                self.assertFalse(result["valid"])
                self.assertTrue(result["practice_valid"])
                self.assertEqual(result["seconds"], 14.99)
                self.assertEqual(result["reason"], label + " · Positive barrier clearance unverified")

    def test_missed_jump_cannot_become_a_fast_training_checkpoint(self):
        result = dict(id=4, start_time=2., seconds=14., sectors=[14.], valid=True)
        with tempfile.TemporaryDirectory() as name:
            folder = Path(name)
            (folder / "validation").mkdir()
            with patch.object(runner, "clip_trace", side_effect=lambda src, dest, *_: dest.touch()), \
                    patch.object(runner, "verify_lap"), \
                    patch.object(runner, "audit_lap", return_value=dict(visit_order=[], jumps=[],
                                 clearance_lower_bound_cm=3., fitted_footprint=True, landing_masks=True)):
                runner.validate_stint(folder, dict(gates=[], jumps=[{"type": "double"}]), result)
            self.assertFalse(result["valid"])
            self.assertTrue(result["practice_valid"])
            self.assertIn("Training", result["reason"])
            self.assertEqual(result["seconds"], 14.)
            self.assertEqual(list((folder / "validation").iterdir()), [])

    def test_both_laps_must_follow_the_full_jump_sequence_and_clear_each_double(self):
        jumps = [{"type": "tabletop"}, {"type": "double"}, {"type": "drop"}]
        clean = dict(gap_samples=12, gap_contact_samples=0, touchdown_on_landing=True)
        audit = dict(visit_order=[0, 1, 2], jumps=[{}, clean, {}], clearance_lower_bound_cm=3.,
                     fitted_footprint=True, landing_masks=True)
        for missing in ("fitted_footprint", "landing_masks"):
            result = dict(id=4, start_time=2., seconds=14., sectors=[14.], valid=True)
            with patch.object(runner, "clip_trace"), patch.object(runner, "verify_lap"), \
                    patch.object(runner, "audit_lap", return_value=audit | {missing: False}), \
                    self.assertRaisesRegex(ValueError, "-Build"):
                runner.validate_stint(Path("run"), dict(gates=[], jumps=jumps), result)
        self.assertFalse(runner.jump_issue(audit, jumps))
        for missed in ([1, 2], [0, 2, 1], [0, 1, 2, 1]):
            self.assertTrue(runner.jump_issue(audit | {"visit_order": missed}, jumps))
        for change in ({"gap_samples": 0}, {"gap_contact_samples": 1}, {"touchdown_on_landing": False}):
            bad = audit | {"jumps": [{}, clean | change, {}]}
            for runs, label in [([audit, bad], "Flying lap"), ([bad, audit], "Warm-up")]:
                result = dict(id=7, start_time=17., seconds=16., sectors=[16.], valid=True,
                              warmup=dict(start_time=0., seconds=17., sectors=[17.]))
                with patch.object(runner, "clip_trace") as clip, patch.object(runner, "verify_lap") as verify, \
                        patch.object(runner, "audit_lap", side_effect=runs):
                    runner.validate_stint(Path("run"), dict(gates=[], jumps=jumps), result)
                self.assertFalse(result["valid"])
                self.assertTrue(result["practice_valid"])
                self.assertIn(label, result["reason"])
                self.assertEqual(result["seconds"], 16.)
                self.assertEqual(verify.call_count, 2)
                self.assertEqual([c.args[1].name for c in clip.call_args_list], ["7.warmup.csv", "7.csv"])


class PublishTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        data = self.folder / "validation"
        data.mkdir()
        self.results = []
        for i, t in enumerate([26, 27, 25, 22, 20, 21], start=1):
            self.results.append(dict(id=i, variant=(i-1) % 3, seconds=t, valid=True))
            (data / f"{i}.sav").write_bytes(bytes([i]))
            (data / f"{i}.csv").write_text(str(i))
        self.decision = dict(winner=[4, 5, 6], baseline=[1, 2, 3], matched=[], course_and_board="test")

    def publish(self):
        with patch.object(runner, "write_report") as report, redirect_stdout(StringIO()), redirect_stderr(StringIO()):
            code = runner.publish(self.folder, {}, self.results, self.decision)
            report.assert_called_once()
            return code

    def test_exports_median_measured_lap_and_matching_start_for_comparison(self):
        self.assertEqual(self.publish(), 0)
        winner = runner.read_json(self.folder / "winner.json")
        self.assertEqual(winner["id"], 6)
        self.assertEqual(winner["line_sha256"], hashlib.sha256(b"6").hexdigest())
        self.assertEqual((self.folder / "line.csv").read_text(), "6")
        self.assertEqual((self.folder / "B74Board.sav").read_bytes(), b"\x06")
        self.assertEqual((self.folder / "baseline.csv").read_text(), "3")

    def test_failed_repeat_withholds_board_and_line(self):
        self.results[-1]["valid"] = False
        self.assertEqual(self.publish(), 2)
        self.assertIsNone(runner.read_json(self.folder / "summary.json")["representative"])
        for name in ("winner.json", "line.csv", "baseline.csv", "B74Board.sav"):
            self.assertFalse((self.folder / name).exists())

    def test_matched_overlay_uses_the_selected_variant_even_when_the_initial_pace_failed(self):
        self.decision.update(baseline=[1], matched=[2, 3])
        self.results[0]["valid"] = False
        self.assertEqual(self.publish(), 0)
        self.assertEqual((self.folder / "matched.csv").read_text(), "3")
        self.assertFalse((self.folder / "baseline.csv").exists())

    def test_comparison_uses_distinct_representative_without_replacing_the_winner(self):
        self.decision["comparison"] = dict(winner=[4, 6, 5], matched=[1, 2, 3])
        self.decision["winner"] = [5, 6]
        with patch.object(runner, "write_report"), redirect_stdout(StringIO()):
            self.assertEqual(runner.publish(self.folder, {}, self.results, self.decision), 0)
        alternative = self.folder / "comparison"
        self.assertEqual((alternative / "B74Board.sav").read_bytes(), b"\x06")
        self.assertEqual((self.folder / "B74Board.sav").read_bytes(), b"\x05")
        self.assertEqual(runner.read_json(alternative / "summary.json")["median_s"]["winner"], 21)
        self.assertEqual(runner.read_json(self.folder / "summary.json")["median_s"]["winner"], 20.5)


class GuidedPracticeTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.output = self.root / "Practice" / "test" / "Saved"
        self.output.mkdir(parents=True)
        self.winner = self.root / "winner.json"
        self.track = dict(gates=[[]], layout="Nor-Cal Hobbies CCW", board={"Pinion T": "25"})
        self.board = {"Pinion T": "26"}
        runner.write_json(self.winner, dict(valid=True, phase="validation", board=self.board, sectors=[20]))
        runner.write_json(self.root / "track.json", self.track)
        (self.root / "B74Board.sav").write_bytes(b"tuned")
        (self.root / "Flysky.ini").write_text("profile")
        (self.root / "line.csv").write_text("x_cm,y_cm,z_cm,brake\n50,30,2,0\n44,25,2,.1\n")

    def drive(self, **overrides):
        process = Mock()
        process.wait.return_value = 0
        world = nullcontext((self.track | {"board": self.board} | overrides, process))
        with patch.object(runner, "simulator", return_value=world) as launch, \
                patch.object(runner, "SAVED", self.root), patch.object(runner, "verify_lap") as replay, \
                patch.object(runner, "await_result", return_value={"segments": 1}), redirect_stdout(StringIO()):
            code = runner.practice("UnrealEditor", self.winner, self.output)
            launch.assert_called_once_with("UnrealEditor", self.output, practice=True)
            replay.assert_called_once_with(self.root / "line.csv", self.track["gates"], [20])
            self.assertEqual(code, 0)

    def test_guide_stages_copies_and_uses_measured_positions_and_braking(self):
        self.drive()
        self.assertEqual((self.output / "SaveGames/B74Board.sav").read_bytes(), b"tuned")
        self.assertEqual((self.output / "Flysky.ini").read_text(), "profile")
        self.assertEqual(runner.read_json(self.output / "request.json")["guide"], [[50,30,2,False], [44,25,2,True]])
        self.assertFalse((self.root / "SaveGames").exists())

    def test_practice_checks_the_measured_brake_trace_before_launch(self):
        trace = self.root / "line.csv"
        original = trace.read_bytes()
        winner = runner.read_json(self.winner)
        winner["line_sha256"] = hashlib.sha256(original).hexdigest()
        runner.write_json(self.winner, winner)
        trace.write_bytes(original.replace(b",.1", b",.0"))
        with patch.object(runner, "simulator") as launch, self.assertRaisesRegex(ValueError, "line.csv"):
            runner.practice("UnrealEditor", self.winner, self.output)
        launch.assert_not_called()
        self.assertFalse((self.output / "SaveGames").exists())
        trace.write_bytes(original)
        self.drive()

    def test_changed_car_or_track_never_starts_guided_drive(self):
        with self.assertRaisesRegex(ValueError, "does not match"):
            self.drive(board=self.track["board"])
        self.assertFalse((self.output / "request.json").exists())

    def test_changed_layout_never_starts_guided_drive(self):
        with self.assertRaisesRegex(ValueError, "does not match"):
            self.drive(layout="Other layout")
        self.assertFalse((self.output / "request.json").exists())


if __name__ == "__main__":
    unittest.main()
