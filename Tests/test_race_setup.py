"""Checks for the Nor-Cal stock-class control and hardware matrices."""
from itertools import product
import csv
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Scripts"))
from race_report import _group, _hardware, _survey
from race_search import search
from race_setup import (
    AXLE_HEIGHTS, BLINKY, CORNERS, ESC_DEFAULTS, ESC_NAME, FRONT_BARS, HEX_WIDTHS, TIRE_PREP,
    axle_grid, esc_grid, hex_grid, norcal_prep, pill_grid, screening, snapshot_edit, starting_edits,
)
sys.path.pop(0)


class Loop:
    turns = [.001, -.001] * 32
    gate_stations = [100, 500]
    length = 1400
    count = 64

    @staticmethod
    def initial():
        return dict(speeds=[1.] * 64, offsets=[0.] * 64, pace=1.)


def board():
    values = {"Wind T": "17.5", "Front bar mm": "?", "Front sidewall glue": "Off",
              "Rear sidewall glue": "On", "Mechanical °": "28", "Boost °": "9", "Turbo °": "?",
              "ESC model": "Hobbywing (unknown)", "ESC reference": ""}
    values.update({k: "?" for k in ESC_DEFAULTS})
    for corner in CORNERS:
        values[corner + " Hex mm"] = "5" if corner[0] == "F" else "6"
        values[corner + " Axle height"] = "3"
        for block, axis in product("AB" if corner[0] == "F" else "CD", ("out", "up")):
            values[f"{corner} {block} {axis}"] = "0"
    return values


class StockSetup(unittest.TestCase):
    def test_blinky_is_fixed_even_on_dirty_checkpoint_and_saved_control(self):
        saved = board()
        initial = dict(policy=Loop.initial() | {"reference": "13.5"},
                       setup={"Wind T": "13.5", "Boost °": "20", "Turbo °": "40",
                              "Front sidewall glue": "Off", "Rear sidewall glue": "On",
                              "Front bar mm": "0", "FL Hex mm": "8", "Pinion T": "25"})
        calls = []

        def evaluate(policy, setup, phase, variant):
            self.assertEqual(saved | setup, saved | setup | TIRE_PREP | BLINKY)
            self.assertEqual(setup["Wind T"], "13.5")
            self.assertEqual(setup["ESC model"], ESC_NAME)
            self.assertEqual(setup["ESC reference"], "HWA30112620")
            self.assertNotIn("Mechanical °", setup)
            self.assertIn(setup["Front bar mm"], FRONT_BARS)
            calls.append((policy, setup, phase))
            return dict(id=len(calls), seconds=16., sectors=[8., 8.], valid=True, progress=1.)

        result = search(Loop, saved, evaluate, 205, 3, 74, initial, "13.5")
        self.assertEqual(saved, board())
        self.assertEqual(result["control_prep"], norcal_prep(saved))
        self.assertEqual(calls[0][1], norcal_prep(saved) | {"Wind T": "13.5"})
        self.assertNotIn("FL Hex mm", calls[1][1])
        bars = {s["Front bar mm"] for _, s, p in calls if p in ("resume", "front-bar")}
        self.assertEqual(bars, set(FRONT_BARS))
        self.assertTrue({"hex", "axle", "esc", "pills", "validation"} <= {p for _, _, p in calls})
        self.assertEqual(initial["setup"]["Boost °"], "20")

    def test_resume_and_board_preparation(self):
        self.assertEqual(norcal_prep({"Right EPA %": "110", "Left EPA %": "98"}), {"Right EPA %": "100"})
        self.assertEqual(starting_edits(board(), {"Left EPA %": "104", "Right EPA %": "97"}), {"Right EPA %": "97"})
        for value in ("0", "?", "-1"):
            self.assertEqual(norcal_prep({"Front bar mm": value}), {"Front bar mm": "1.7"})
        self.assertEqual(norcal_prep({"Front bar mm": "1.6"} | BLINKY | TIRE_PREP), {})
        self.assertEqual(starting_edits(board(), {"Front bar mm": "1.5", "Boost °": "4",
                                                   "ESC model": "Other", "RR Hex mm": "4"}),
                         {"Front bar mm": "1.5"})
        self.assertEqual(snapshot_edit("FL Row 0 = top", "2"), ("FL hole", "3"))
        self.assertEqual(snapshot_edit("FR Inner stack mm", "2"), ("FR spacers", "2"))
        self.assertEqual(snapshot_edit("RL Inner stack mm", "2"), ("RL Inner stack mm", "2"))

    def test_steering_is_reachable_on_the_usb_transmitter(self):
        endpoints = {"Left EPA %": "107", "Right EPA %": "96"}
        self.assertEqual(norcal_prep(endpoints), {"Left EPA %": "100"})
        self.assertEqual(starting_edits(board(), endpoints), {"Right EPA %": "96"})

    def test_matched_pairs_and_compensation(self):
        saved = board()
        for field, choices, rows in (("Hex mm", HEX_WIDTHS, list(hex_grid())),
                                     ("Axle height", AXLE_HEIGHTS, list(axle_grid(saved, {})))):
            self.assertEqual(len(rows), len(choices)**2)
            self.assertEqual({(d["FL "+field], d["RL "+field]) for d in rows}, set(product(choices, repeat=2)))
            for d in rows:
                for axle in "FR":
                    self.assertEqual(d[axle+"L "+field], d[axle+"R "+field])
        hats = list(axle_grid(saved, {"Rear height delta mm": "-0.5"}))
        self.assertEqual(hats[-1]["Front height delta mm"], "-3")
        self.assertEqual(hats[-1]["Rear height delta mm"], "-3.5")
        self.assertNotIn("Front height delta mm", list(axle_grid(saved, {}, False))[-1])

    def test_each_block_and_both_axes_can_move(self):
        basic = list(pill_grid(board()))
        self.assertEqual(len(basic), 32)
        for change in basic:
            self.assertEqual(len(set(change.values())), 1)
            self.assertEqual(len(change), 2)
        rows = list(pill_grid(board(), True))
        for c, b in zip(("FL", "FL", "RL", "RL"), "ABCD"):
            x, y = f"{c} {b} out", f"{c} {b} up"
            self.assertEqual({(int(r[x]), int(r[y])) for r in rows if x in r and y in r},
                             set(product(range(-2, 3), repeat=2)))

    def test_esc_probes_are_one_control_at_a_time(self):
        rows = list(esc_grid(board()))
        self.assertEqual(set().union(*rows), ESC_DEFAULTS.keys())
        self.assertTrue(all(len(row) == 1 for row in rows))
        self.assertTrue(set(map(str, (60, 80, 100))) <= {r.get("Max brake %") for r in rows})
        first = list(screening(board(), {"Pinion T": "25"}))[:4]
        self.assertEqual([label for label, _ in first], ["hex", "axle", "pills", "esc"])
        self.assertTrue(all(d["Pinion T"] == "25" for _, d in first))

    def test_report_requires_prepared_controls_and_lists_applied_values(self):
        prep = norcal_prep(board())
        control = board() | prep
        runs = [dict(id=i+1, phase="validation", variant=i, valid=True, board=control,
                     setup=prep, policy=Loop.initial()) for i in range(2)]
        self.assertEqual(_group(runs, 2, control, control=True, prep=prep), runs)
        for extra in ({"Turbo °": "2"}, {"FL Hex mm": "7"}, {"Rear sidewall glue": "On"}):
            bad = [runs[0], runs[1] | {"setup": prep | extra}]
            self.assertFalse(_group(bad, 2, control, control=True, prep=prep))
        readings = {c: {"center_y_mm": x} for c, x in zip(CORNERS, (-117, 117, -105, 105))}
        view = _hardware(control, readings)
        for value in (ESC_NAME, "4A boost 0°", "5A turbo 0°", "234.00", "210.00", "Sidewall glue"):
            self.assertIn(value, view)

    def test_csv_requires_one_start_guide_and_preparation(self):
        ref = dict(id=1, variant=0, phase="resume", board=board() | norcal_prep(board()),
                   setup={}, targets_sha256="a"*64, valid=True, seconds=15.0)
        candidate = ref | dict(id=2, phase="hex", setup={"FL Hex mm": "6", "FR Hex mm": "6"},
                               readings={"FL": {"center_y_mm": -117}, "FR": {"center_y_mm": 117}})
        failed = candidate | dict(id=3, valid=False, seconds=None, reason="Rollover")
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            self.assertIn("Wheel hexes", _survey(root, [ref, candidate, failed]))
            with (root / "setup-tests.csv").open(encoding="utf-8-sig", newline="") as stream:
                rows = list(csv.DictReader(stream))
            self.assertEqual(rows[1]["Front centers mm"], "234.000")
            self.assertEqual((rows[2]["Valid seconds"], rows[2]["Result"]), ("", "Rollover"))
            for change in (dict(variant=1), dict(targets_sha256="b"*64), dict(board=board())):
                with self.subTest(change=change), self.assertRaises(ValueError):
                    _survey(root, [ref, candidate | change])


if __name__ == "__main__":
    unittest.main()
