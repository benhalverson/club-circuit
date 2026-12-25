"""Regression checks for the two-motor printable pit guide."""

import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Scripts"))

import race_guide as guide
from race_setup import BLINKY, ESC_NAME, TIRE_PREP


def session(motor, fingerprint="track"):
    board = {"Wind T": motor, "ESC model": ESC_NAME, "Front bar mm": "1.4"} | TIRE_PREP | BLINKY
    return {}, {"board": board, "course_and_board": fingerprint}, [], {}, []


class GuideTests(unittest.TestCase):
    def test_first_turn_cue_follows_the_measured_lap(self):
        course = {"room": [2773.68, 1325.88]}
        self.assertIn("flat", guide.first_turn(course, {"x_cm": [220, -1345, -1386.84]}))
        self.assertIn("bank", guide.first_turn(course, {"x_cm": [220, -1387, -1345]}))

    def test_cannot_mix_baselines_or_duplicate_one_class(self):
        for studies in [
            (session("17.5"), session("17.5")),
            (session("13.5"), session("17.5", "other board")),
        ]:
            with self.subTest(studies=studies), patch.object(guide, "study", side_effect=studies):
                with self.assertRaises(ValueError):
                    guide.make(["a", "b"])

    def test_same_order_in_guide_and_setup_chart(self):
        def names(runs):
            return ",".join(r["board"]["Wind T"] for r in runs)

        with (
            patch.object(guide, "study", side_effect=[session("17.5"), session("13.5")]),
            patch.object(guide, "sheet", side_effect=lambda m, *rest: f"[{m}]"),
            patch.object(guide, "hardware", side_effect=names),
        ):
            self.assertIn("[13.5][17.5]13.5,17.5", guide.make(["a", "b"]))

    def test_reject_misleading_stock_setup_before_render(self):
        for change in (
            {"Front sidewall glue": "Off"},
            {"Rear sidewall glue": "On"},
            {"Boost °": "1"},
            {"Turbo °": "3"},
            {"Front bar mm": "0"},
            {"ESC model": "Unknown"},
        ):
            with self.subTest(change=change), TemporaryDirectory() as directory:
                root = Path(directory)
                _, winner, *_ = session("13.5")
                winner["board"].update(change)
                for name, data in (
                    ("track", {}),
                    ("winner", winner),
                    ("summary", {"motor": "13.5", "course_and_board": "track"}),
                ):
                    (root / f"{name}.json").write_text(json.dumps(data), encoding="utf-8")
                with (
                    patch.object(guide.hashlib, "sha256") as digest,
                    patch.object(guide, "geometry_signature", return_value="course"),
                    patch.object(
                        guide,
                        "read_json",
                        side_effect=lambda p: {"geometry": "course"}
                        if p.name == "norcal_ccw.json"
                        else json.loads(p.read_text()),
                    ),
                ):
                    digest.return_value.hexdigest.return_value = "track"
                    with self.assertRaisesRegex(ValueError, "front glue"):
                        guide.study(root)

    def test_actual_trigger_colors_and_distinct_pattern_ids(self):
        course = dict(
            room=(2700, 1200), bank_width=200, rails=[], jumps=[], dots=[], gates=[[(1, 2), (1, 3)]]
        )
        lap = dict(
            time_s=range(20),
            x_cm=range(20),
            y_cm=[0] * 20,
            brake=[0] * 14 + [0.7] * 6,
            throttle=[0.9] * 6 + [0.05] * 14,
        )
        page = guide.svgmap(course, lap, [], "13.5")
        self.assertIn("stripes13", page)
        self.assertNotIn("stripes17", page)
        for color in ("#007d69", "#dd4b1c", "#55687e"):
            self.assertIn(f'stroke="{color}"', page)

    def test_existing_report_is_preserved(self):
        with TemporaryDirectory() as directory:
            path = Path(directory) / "report.html"
            path.write_text("leave this alone", encoding="utf-8")
            with (
                patch.object(sys, "argv", ["guide", "a", "b", "--output", str(path)]),
                patch.object(guide, "make", return_value="updated"),
                patch("sys.stderr"),
                self.assertRaises(SystemExit) as exit_code,
            ):
                guide.main()
            self.assertEqual(2, exit_code.exception.code)
            self.assertEqual("leave this alone", path.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
