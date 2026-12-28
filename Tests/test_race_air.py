"""Reproduce airborne control contrasts on synthetic matched telemetry."""
import csv
import json
from io import StringIO
from contextlib import redirect_stdout
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Scripts"))
from race_air import read_flight, run_checks
sys.path.pop(0)


class AirTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.trace = self.folder / "trace.csv"
        self.board = {"Wind T": "17.5"}
        self.course = {"jumps": [{"type": "drop"}, {"type": "double", "position": (0, 0)}]}
        self.winner = dict(setup={"Wind T": "17.5"}, board=self.board, policy={"air_pitch_deg": [-12, -14]})

    def record(self, request, error=None):
        self.assertEqual(request["air_probe"], 1)
        self.assertEqual(request["air_pitch_deg"], [-12, -14])
        self.assertEqual(request["warmup"], 0)
        self.assertEqual(request["variant"], 0)
        with self.trace.open("w", newline="") as stream:
            w = csv.writer(stream)
            w.writerow(("time_s", "x_cm", "y_cm", "contacts", "pitch_deg", "roll_deg", "yaw_deg", "z_cm",
                        "steering", "throttle", "brake", "fl_deg", "fr_deg", "esc_throttle", "esc_brake",
                        "fl_rad_s", "fr_rad_s", "rl_rad_s", "rr_rad_s"))
            for i in range(-4, 86):
                if error == "gap" and i == 26:
                    continue
                hold = i > 0 and error != "input" and not (error == "released" and i >= 60)
                steer = request["probe_steering"] if hold else 0
                drive = request["probe_trigger"] if i > 0 else 0
                x = i + int(error == "takeoff" and request["id"] == 2 and i <= 0)
                heading = steer*5 if i >= 70 else 0
                mask = 15 if i < 0 or (i >= 70 and error != "landing") else 0
                w.writerow((i/240, x, 0, mask, drive*14, 0, heading, 1, steer, max(drive, 0), max(-drive, 0),
                            steer*28, steer*25, max(drive, 0), .8*max(-drive, 0), *([220+80*drive]*4)))
        return dict(id=request["id"], variant=0, valid=error == "score", board=self.board)

    def run_test(self, error=None):
        with redirect_stdout(StringIO()):
            run_checks(self.folder, self.course, self.winner, [], 2, lambda q: self.record(q, error))

    def test_compare_until_first_contact(self):
        self.run_test()
        with (self.folder / "air-controls.csv").open(newline="") as stream:
            rows = list(csv.DictReader(stream))
        self.assertEqual(len(rows), 18)
        self.assertEqual([float(rows[i]["pitch_vs_coast_deg"]) for i in (0, 3, 6)], [0, 14, -14])
        self.assertEqual([float(rows[i]["mean_wheel_rad_s"]) for i in (0, 3, 6)], [220, 300, 140])
        self.assertEqual(float(rows[6]["esc_brake"]), .8)
        self.assertTrue(all(abs(float(r["command_s"]) - 1/240) < .000001 for r in rows))
        self.assertTrue(all(r["max_steer_delta_yaw_deg"] == "0.0" for r in rows))
        self.assertEqual(len(list(self.folder.glob("flight-*.csv"))), 18)
        viewer = (self.folder / "air-controls.html").read_text(encoding="utf-8")
        studies = json.loads(viewer.split("const sessions = ")[1].split(";\n", 1)[0])
        self.assertEqual(len(studies), 2)
        self.assertEqual(len(studies[1]["traces"]), 9)
        self.assertEqual(studies[1]["measurements"][6]["trial"], 16)
        a = studies[1]["traces"]["-1,1"]
        self.assertEqual(len(a), 71)
        self.assertEqual(a[48], [200, -14, 0, 0, 28, 25, 140])
        self.assertEqual(a[-1][3], 5)
        with self.assertRaises(ValueError):
            read_flight(self.folder / "flight-1.csv", (300, 100), 1)

    def test_unmatched_or_partial_launches_and_scored_trials_cannot_be_compared(self):
        for problem in ("gap", "takeoff", "landing", "input", "released", "score"):
            with self.subTest(problem=problem), self.assertRaises(ValueError):
                self.run_test(problem)
        self.assertFalse((self.folder / "air-controls.csv").exists())
        self.assertFalse((self.folder / "air-controls.html").exists())


if __name__ == "__main__":
    unittest.main()
