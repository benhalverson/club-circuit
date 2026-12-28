"""Run with python3 -B Tests/test_race_report.py."""
import csv
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Scripts"))
from race_report import CHANNELS, _flight_guide, _jump_guide, write_report


class ReportTest(unittest.TestCase):
    def test_landing_pitch_and_speed_come_from_separate_contact_samples(self):
        run = {"policy": {"air_pitch_deg": [-12, -18]},
               "audit": {"jumps": [{}, {"departure_sample": 1, "touchdown_sample": 2,
                                        "touchdown_cm": 304.8}]}}
        lap = [[t, 0, 0, 0, v, 0, .9, 0, pitch] for t, v, pitch in
               [(1., 4., 18), (1.1, 5.4, 21), (1.65, 5.36, -14.9)]]
        text = _flight_guide(run, lap)
        for item in ("Outbound double", "5.40 m/s", "0.550 s", "-18°", "-14.9°", "10.00 ft"):
            self.assertIn(item, text)
        self.assertEqual(_flight_guide({}, lap), "")
        self.assertEqual(_flight_guide(run, lap[:2]), "")

    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        readings = {corner: dict(height=11.2, camber=-2.3, toe=0.4, load=3.98)
                    for corner in ("FL", "FR", "RL", "RR")}
        self.track = dict(room=[2773.68, 1325.88], gates=[[[0, -530], [0, -620]]],
                          rails=[], dots=[], jumps=[], readings=readings,
                          board={"Pinion T": "25", "Wind T": "17.5", "ESC model": "</script><h1>Custom</h1>"})
        self.decision = dict(winner=[6, 7, 8], baseline=[0, 1, 2], matched=[3, 4, 5], representative=7,
                             repeats=3, motor="17.5")
        self.results = []
        for i, t in enumerate((24, 25, 26, 21, 23, 24, 16, 20, 22)):
            self.results.append(dict(id=i, valid=True, seconds=t, variant=i % 3, sectors=[t/2, t/2],
                                     board=self.track["board"] | {"Pinion T": "26" if i >= 6 else "25"},
                                     phase="validation", policy={"pace": 1. if i < 3 else 1.1},
                                     targets_sha256=("a" if i < 3 else "b")*64,
                                     readings=readings))

    def render(self):
        write_report(self.folder, self.track, self.results, self.decision)
        return (self.folder / "report.html").read_text(encoding="utf-8")

    def test_flysky_uses_mapped_travel_after_full_range_calibration(self):
        for record in self.results:
            record["board"].update({"Throttle EPA %": "95", "Brake EPA %": "80"})
        self.track["board"].update({"Throttle EPA %": "95", "Brake EPA %": "80"})
        text = self.render()
        self.assertIn("set the transmitter endpoints after calibration", text)
        self.assertIn("Aim for 95% throttle and 80% brake", text)
        self.assertIn("Recalibrating at reduced travel maps that endpoint back to 100%", text)

    def test_comparisons_use_group_medians_and_actual_setup(self):
        text = self.render()
        self.assertIn("5.000 s faster", text)
        self.assertIn("3.000 s faster", text)
        self.assertIn("<td>S1</td><td>12.500 s</td><td>11.500 s</td><td>10.000 s</td>", text)
        self.assertIn("<td>Pinion T</td><td>25</td><td>26</td>", text)
        self.assertIn("<td>11.20</td>", text)
        self.assertIn("&lt;h1&gt;Custom", text)
        self.assertNotIn("<h1>Custom", text)
        self.assertIn("trace unavailable", text)

    def test_invalid_or_mismatched_controls_do_not_claim_time_gains(self):
        self.results[0].update(valid=False, reason="Barrier clearance")
        self.results[4]["variant"] = 55
        text = self.render()
        self.assertNotIn("faster", text)
        self.assertNotIn("Sector medians", text)
        self.assertIn("Barrier clearance", text)
        self.assertIn("2 / 3", text)
        self.assertIn("no overall lap time difference", text)

    def test_shared_targets_are_required_only_for_the_setup_delta(self):
        for record in self.results[3:6]:
            record["targets_sha256"] = "c"*64
        text = self.render()
        self.assertIn("5.000 s faster", text)
        self.assertNotIn("3.000 s faster", text)
        self.assertNotIn("<th>Line only</th>", text)
        self.assertNotIn("did not pass every validation", text)

    def test_legacy_pairing_uses_complete_matching_policies(self):
        for record in self.results:
            del record["targets_sha256"]
        self.assertIn("3.000 s faster", self.render())
        for record in self.results[3:6]:
            record["policy"] = {"pace": 1.03}
        self.assertNotIn("3.000 s faster", self.render())

    def test_control_is_the_saved_board_on_the_selected_wind(self):
        self.decision["motor"] = "13.5"
        for record in self.results:
            record["board"]["Wind T"] = "13.5"
        for record in self.results[:6]:
            record["setup"] = {"Wind T": "13.5"}
        text = self.render()
        self.assertIn("5.000 s faster", text)
        self.assertIn("3.000 s faster", text)
        self.assertEqual(self.track["board"]["Wind T"], "17.5")
        for record in self.results[:3]:
            record["board"]["Wind T"] = "17.5"
        for record in self.results[3:6]:
            record["board"]["Pinion T"] = "24"
        text = self.render()
        self.assertNotIn("faster", text)
        self.assertNotIn("Sector medians", text)

    def test_missing_provenance_or_repeated_identical_board_cannot_show_a_setup_gain(self):
        del self.results[3]["targets_sha256"]
        self.assertNotIn("3.000 s faster", self.render())
        self.results[3]["targets_sha256"] = "b"*64
        for record in self.results[6:]:
            record["board"] = self.track["board"]
        self.assertNotIn("3.000 s faster", self.render())
        self.decision["matched"] = self.decision["winner"]
        self.assertIn("<dt>Setup only</dt><dd>Unchanged</dd>", self.render())

    def test_reused_attempts_missing_or_duplicate_starts_and_training_are_not_repeats(self):
        for key, values in (("winner", [6, 7, 7]), ("winner", [6, 7]), ("repeats", 4)):
            with self.subTest(key=key, values=values):
                original = self.decision[key]
                self.decision[key] = values
                self.assertIn("No validated setup", self.render())
                self.decision[key] = original
        for field, value in (("variant", 0), ("phase", "resume"), ("targets_sha256", "c"*64),
                             ("board", self.track["board"])):
            with self.subTest(field=field):
                original = self.results[8][field]
                self.results[8][field] = value
                self.assertIn("No validated setup", self.render())
                self.results[8][field] = original
        self.results[3]["phase"] = "baseline"
        self.assertNotIn("3.000 s faster", self.render())

    def test_reused_baseline_is_identified_only_once(self):
        self.decision.update(winner=[0, 1, 2], matched=[0, 1, 2], representative=0)
        text = self.render()
        self.assertIn("saved setup unchanged", text)
        self.assertEqual(text.count("<td>3 / 3</td>"), 1)
        self.assertNotIn("faster", text)

    def test_incomplete_control_links_to_distinct_paired_comparison(self):
        self.decision["comparison"] = dict(matched=[0, 1, 2], winner=[3, 4, 5])
        for record in self.results[3:6]:
            record["board"]["Pinion T"] = "27"
            record.update(policy={"pace": 1.}, targets_sha256="a"*64)
        for i in range(9, 12):
            self.results.append(dict(id=i, valid=False, variant=i-9, reason="Barrier clearance",
                                     phase="validation", board=self.track["board"], targets_sha256="b"*64))
        self.decision["matched"] = [9, 10, 11]
        double = dict(type="double", gap_samples=3, gap_contact_samples=0, touchdown_on_landing=True)
        for record in self.results[6:9]:
            record["audit"] = dict(jumps=[double], clearance_lower_bound_cm=1.99)
        text = self.render()
        self.assertIn('href="comparison/report.html"', text)
        self.assertIn('0 / 3 valid', text)
        self.assertIn("no setup-only time difference", text)
        self.assertIn("2.000 s faster", text)
        self.assertIn("a different setup with different driving targets", text)
        for record in self.results[3:6]:
            record["board"]["Pinion T"] = "26"
        self.assertIn("the selected setup with different driving targets", self.render())
        self.assertIn("3 of 3 doubles", text)
        self.assertIn("at least 1.9 cm", text)
        for record in self.results[6:9]:
            record["warmup"] = dict(audit=dict(jumps=[double], clearance_lower_bound_cm=1.04))
        text = self.render()
        self.assertIn("6 of 6 doubles", text)
        self.assertIn("at least 1.0 cm across all selected warm-up and timed laps", text)
        self.results[6]["audit"]["clearance_lower_bound_cm"] = -.2
        self.assertIn("too small to rule out contact", self.render())
        self.results[3]["targets_sha256"] = "c"*64
        self.assertNotIn("Separate setup comparison", self.render())
        self.assertIn("0 / 3 valid", self.render())

    def test_partial_same_line_control_is_counted_even_if_the_board_fit_failed(self):
        self.results[4].update(valid=False, reason="Board setting or mechanical fit rejected", setup={})
        del self.results[4]["board"]
        text = self.render()
        self.assertIn("2 / 3 valid", text)
        self.assertIn("no setup-only time difference", text)
        self.assertNotIn("3.000 s faster", text)
        self.results[4]["setup"] = {"Pinion T": "24"}
        self.assertNotIn("2 / 3 valid", self.render())

    def test_relative_adjustments_follow_the_solver_order_and_keep_raw_precision(self):
        self.track["board"].update({"FL link": "48.285193598", "RR collar": "0"})
        self.results[7]["setup"] = {"Front camber delta deg": "-1", "Rear height delta mm": "0.5"}
        for record in self.results[6:]:
            record["board"].update({"FL link": "47.998999111", "RR collar": "0.458762312"})
        self.results[7]["readings"] = self.track["readings"] | {"FL": self.track["readings"]["FL"] | {"toe": 1.9}}
        text = self.render()
        self.assertLess(text.index("Rear ride height"), text.index("Front camber"))
        self.assertIn("+0.5 mm", text)
        self.assertIn("-1 °", text)
        self.assertIn("<td>FL link · mm</td><td>48.285</td><td>47.999</td>", text)
        self.assertIn("<td>RR collar · mm</td><td>0.000</td><td>0.459</td>", text)
        self.assertIn("<td>FL link</td><td>47.998999111</td>", text)
        self.assertIn("<td><small>0.40</small>1.90</td>", text)

    def test_off_grid_camber_uses_exact_adjuster_lengths(self):
        self.track["board"]["FL link"] = "65.4"
        self.results[7]["setup"] = {"Front camber delta deg": "-0.75"}
        for record in self.results[6:]:
            record["board"]["FL link"] = "65.2269880709072"
        text = self.render()
        self.assertIn("-0.75 °", text)
        self.assertIn("absolute collar", text)
        self.assertIn("65.2269880709072", text)
        self.assertNotIn("select <b>Both</b>", text)

    def test_no_winner_cannot_show_stale_trace(self):
        self.decision["winner"] = []
        (self.folder / "line.csv").write_text("invalid trace", encoding="utf-8")
        text = self.render()
        self.assertIn("No validated setup", text)
        self.assertNotIn("Driven line", text)
        self.assertNotIn("Setup changes", text)

    def test_jump_guide_excludes_misses_and_backward_crossings(self):
        jumps = [{"areas": [[[0, 0], [100, 0], [100, 50.8], [0, 50.8], [0, 0]]]}]
        lap = [[7, -10, 80, 0, 1], [8, 10, 80, 0, 1], [9, 10, 12.7, 0, 1],
               [10, -10, 12.7, 0, 2], [11, 10, 12.7, 0, 4.5]]
        self.assertEqual(_jump_guide(jumps, lap[:-1]), "")
        guide = _jump_guide(jumps, lap)
        self.assertIn('data-sample="4"', guide)
        self.assertIn("4.50 m/s · 5 in left", guide)
        self.assertIn("4.000 s", guide)

    def test_jump_guide_uses_lap_order_and_interpolates_lateral_offset(self):
        jumps = [{"areas": [[[x, 0], [x+5, 0], [x+5, 50.8], [x, 50.8], [x, 0]]]}
                 for x in (10, 0)]
        lap = [[0, -5, 25.4, 0, 3], [1, 5, 50.8, 0, 4], [2, 15, 25.4, 0, 5]]
        guide = _jump_guide(jumps, lap)
        self.assertLess(guide.index("Outbound double"), guide.index("Corner tabletop"))
        self.assertIn("4.00 m/s · 5 in right", guide)
        self.assertIn("5.00 m/s · 5 in right", guide)

    def test_embed_measured_trace_and_optional_baseline(self):
        self.track["bank_width"] = 220.98
        with (self.folder / "line.csv").open("w", newline="", encoding="utf-8") as stream:
            writer = csv.writer(stream)
            writer.writerow(CHANNELS)
            for t in range(21):
                writer.writerow([t, 500-t, -540, 1, 5, .4, .2, 0, 1, 3, 15, 4, 6])
        (self.folder / "baseline.csv").write_text("x_cm,y_cm\n100,12\n88,16\n", encoding="utf-8")
        text = self.render()
        data = json.loads(text.split('id="data" type="application/json">')[1].split("</script>")[0])
        self.assertEqual(data["bank"], 220.98)
        self.assertEqual(data["baseline"], [[100, 12], [88, 16]])
        self.assertIn("Saved · initial targets · dashed", text)
        self.assertEqual(data["samples"][-1][:5], [20, 480, -540, 1, 5])
        self.assertEqual(data["sectors"], [10, 10])
        self.assertIn("Trial 7 · 20.000 s", text)
        self.assertIn("Throttle and brake show values after the ESC.", text)
        self.assertNotIn("https://", text)
        self.results[0]["valid"] = False
        stale = self.render()
        data = json.loads(stale.split('id="data" type="application/json">')[1].split("</script>")[0])
        self.assertEqual(data["baseline"], [])

    def test_overlay_prefers_the_same_targets_and_never_reuses_a_failed_control(self):
        with (self.folder / "line.csv").open("w", newline="", encoding="utf-8") as stream:
            writer = csv.writer(stream)
            writer.writerow(CHANNELS)
            for t in (0, 20):
                writer.writerow([t, 500-t, -540, 1, 5, .4, .2, 0, 1, 3, 15, 4, 6])
        (self.folder / "baseline.csv").write_text("x_cm,y_cm\n100,12\n88,16\n", encoding="utf-8")
        (self.folder / "matched.csv").write_text("x_cm,y_cm\n150,16\n91,19\n", encoding="utf-8")

        def check(label, expected):
            text = self.render()
            data = json.loads(text.split('id="data" type="application/json">')[1].split("</script>")[0])
            self.assertEqual(data["baseline"], expected)
            self.assertIn("Saved · " + label + " · dashed", text)

        check("same targets", [[150, 16], [91, 19]])
        self.results[4]["valid"] = False
        check("initial targets", [[100, 12], [88, 16]])
        self.decision["matched"] = self.decision["baseline"]
        for record in self.results[:3]:
            record["targets_sha256"] = "b"*64
        check("same targets", [[100, 12], [88, 16]])

    def test_body_orientation_is_distinct_from_the_measured_path(self):
        for yaw in (None, 0, -28.04):
            with (self.folder / "line.csv").open("w", newline="", encoding="utf-8") as stream:
                writer = csv.writer(stream)
                writer.writerow(list(CHANNELS) + ([] if yaw is None else ["yaw_deg"]))
                for t in (0, 20):
                    writer.writerow([t, 10+t, -100, 1, 5, 0, .7, 0, 0, 0, 15, 0, 0]
                                    + ([] if yaw is None else [yaw]))
            text = self.render()
            data = json.loads(text.split('id="data" type="application/json">')[1].split("</script>")[0])
            if yaw is None:
                self.assertEqual(len(data["samples"][0]), 13)
                self.assertIn("arrow follows the path", text)
            else:
                self.assertEqual(data["samples"][0][13], yaw)
                self.assertIn("arrow shows the recorded nose direction", text)

    def test_display_requested_inputs_when_esc_channels_are_also_available(self):
        with (self.folder / "line.csv").open("w", newline="", encoding="utf-8") as stream:
            writer = csv.writer(stream)
            writer.writerow([*CHANNELS, "esc_throttle", "esc_brake"])
            for t in (0, 20):
                writer.writerow([t, 10, -100, 1, 5, 0, .7, 0, 0, 0, 15, 0, 0, .3, 0])
        text = self.render()
        self.assertIn("Throttle and brake show requested trigger inputs.", text)
        data = json.loads(text.split('id="data" type="application/json">')[1].split("</script>")[0])
        self.assertEqual(data["samples"][0][6], .7)


if __name__ == "__main__":
    unittest.main()
