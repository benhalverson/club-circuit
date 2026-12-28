"""Planner checks independent of Unreal. Run python -B Tests/test_race_line.py."""
import copy
import hashlib
import json
import math
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Scripts"))
from race_line import Track, audit_lap, geometry_signature, verify_lap


def straight(**extra):
    # 15 m straights, a start near the first turn and a known 42 m circumference.
    return dict(center=[[-750, -300], [750, -300], [750, 300], [-750, 300], [-750, -300]],
                start=[660, -300], room=[2000, 1200], **extra)


def on_straight(plan, x):
    return min(plan, key=lambda p: math.hypot(p[0]-x, p[1]+300))


class RaceLineTests(unittest.TestCase):
    def test_checked_airborne_trigger_cues_are_one_per_jump(self):
        track = Track(straight(jumps=[{"position": [0, -300], "type": "drop"}]))
        policy = track.initial()
        self.assertEqual(track.plan(policy | {"air_pitch_deg": [-18]}), track.plan(policy))
        for bad in ((-12,), [-18, -12], [], ["0"], [-25], [4], [False], [math.nan]):
            with self.assertRaisesRegex(ValueError, "pitch cue"):
                track.plan(policy | {"air_pitch_deg": bad})

    def test_uniform_stations_wrap_at_start_inside_a_segment(self):
        track = Track(straight(gates=[[[640, -325], [640, -275]], [[720, 0], [780, 0]]]))
        self.assertEqual(track.length, 4200)
        self.assertEqual(track.station(660, -300), 0)
        self.assertAlmostEqual(track.station(750, -120), 270)
        self.assertAlmostEqual(track.station(600, -305), 4140)
        self.assertAlmostEqual(track.gate_stations[0], 4180)
        self.assertAlmostEqual(track.gate_stations[1], 390)
        plan = track.plan(track.initial())
        self.assertEqual(plan[0][:2], [660, -300])
        self.assertAlmostEqual(math.dist(plan[-1][:2], plan[0][:2]), 14)
        self.assertTrue(150 <= track.length/track.count <= 220)

    def test_right_hand_offset_shortens_clockwise_circle_and_changes_corner_speed(self):
        circle = [(120*math.cos(math.radians(i)), 120*math.sin(math.radians(i))) for i in range(360)]
        track = Track(dict(center=circle+[circle[0]], start=circle[0], room=[700, 700]))
        for turn in track.turns:
            self.assertAlmostEqual(turn, 1/120, delta=.00001)
        stock = track.plan(track.initial())
        policy = track.initial()
        policy["offsets"] = [20.]*track.count
        inside = track.plan(policy)
        for (x, y, v), (_, _, ref) in zip(inside, stock):
            self.assertAlmostEqual(math.hypot(x, y), 100., delta=.01)
            self.assertAlmostEqual(v/ref, math.sqrt(100/120), delta=.002)
        policy["pace"] = 1.1
        policy["speeds"] = [1.05]*track.count
        self.assertAlmostEqual(track.plan(policy)[0][2], inside[0][2]*1.1*1.05)

    def test_braking_uses_planned_distance_across_seam(self):
        track = Track(straight())
        line = track.plan(track.initial())
        self.assertTrue(on_straight(line, 0)[2] > line[-1][2] > line[0][2] > on_straight(line, 745)[2])
        for a, b in zip(line, line[1:]+line[:1]):
            self.assertLessEqual(a[2]**2-b[2]**2, 2*650*math.dist(a[:2], b[:2])+1e-6)

    def test_barrier_and_dot_clearance_survive_extreme_commands(self):
        data = straight(rails=[[[-700, -220], [-300, -220]]], dots=[[300, -220]])
        before = copy.deepcopy(data)
        track = Track(data)
        policy = track.initial()
        policy["offsets"] = [300.]*track.count
        line = track.plan(policy)
        rail = on_straight(line, -500)
        dot = on_straight(line, 300)
        self.assertGreater(-220-rail[1], math.hypot(18, 13)+5.1)
        self.assertGreater(-220-dot[1], math.hypot(18, 13)+15)
        self.assertLess(dot[1], rail[1])
        self.assertEqual(data, before)

    def test_double_launch_depends_on_profile_and_stays_straight(self):
        jump = dict(type="double", position=[-250, -300], gap=213.36, lip=26., height=30.48, landing=25.4)
        track = Track(straight(jumps=[jump]))
        policy = track.initial()
        policy["offsets"] = [(-1)**i*35. for i in range(track.count)]
        line = track.plan(policy)
        launch = on_straight(line, -250)
        distance = jump["gap"]+20
        flight = distance/launch[2]
        self.assertAlmostEqual(jump["height"]+distance*math.tan(math.radians(jump["lip"]))
                               - 980*flight**2/2, jump["landing"])
        for x in (-270, -150, -50):
            self.assertAlmostEqual(on_straight(line, x)[1], launch[1])
        jump.update(gap=137.16, lip=21., height=19.812, landing=11.43)
        short = Track(straight(jumps=[jump]))
        self.assertAlmostEqual(on_straight(short.plan(short.initial()), -250)[2], 419.6912, places=3)
        policy["pace"] = 1.5
        self.assertGreater(on_straight(track.plan(policy), -250)[2], launch[2])

    def test_tabletop_and_drop_thresholds(self):
        track = Track(straight(jumps=[dict(type="tabletop", position=[-350, -300]),
                                      dict(type="drop", position=[360, -300])]))
        line = track.plan(track.initial())
        self.assertTrue(on_straight(line, -350)[2] < on_straight(line, 360)[2] < on_straight(line, 0)[2])

    def test_flight_search_leaves_other_jumps_and_approach_speeds_unchanged(self):
        ramp = dict(type="double", position=[-250, -300], gap=213.36, lip=26., height=30.48, landing=25.4)
        track = Track(straight(jumps=[ramp, dict(type="drop", position=[610, 300])]))
        base = track.initial()
        initial = track.plan(base)
        a, b = track.flight_trials(base)
        self.assertEqual(a["air_pitch_deg"], [-18, -12])
        self.assertEqual(b["air_pitch_deg"], [-8, -12])
        self.assertNotIn("air_pitch_deg", base)
        self.assertEqual(track.plan(a), initial)
        self.assertEqual(track.plan(b), initial)
        self.assertEqual(list(track.flight_trials(a)), [b, base])

    def test_independent_pitch_trials_preserve_all_other_cues_and_controls(self):
        ramp = dict(type="double", position=[-250, -300], gap=213.36, lip=26., height=30.48, landing=25.4)
        track = Track(straight(jumps=[ramp, dict(type="drop", position=[610, 300]),
                                      ramp | {"position": [150, 300]}]))
        original = track.initial() | {"air_pitch_deg": [-12, -7, -5]}
        trials = list(track.flight_trials(original))
        cues = [tuple(p["air_pitch_deg"]) for p in trials]
        self.assertEqual(len(cues), len(set(cues)))
        self.assertNotIn((-12, -7, -5), cues)
        self.assertIn((-12, -7, -9), cues)
        self.assertIn((-5, -7, -5), cues)
        self.assertTrue(all(middle == -7 for left, middle, right in cues))
        self.assertEqual(original["air_pitch_deg"], [-12, -7, -5])
        self.assertTrue(all(track.plan(p) == track.plan(original) for p in trials))
        stock = list(track.flight_trials(track.initial()))
        self.assertIn([-12, -12, -5], [p["air_pitch_deg"] for p in stock])
        self.assertIn(track.initial(), list(track.flight_trials(stock[3])))

    def test_high_bank_joins_smoothly_then_returns_to_flat_policy(self):
        # Reduced Nor-Cal geometry with the real room, bank and approach.
        center = [[(x-45.5)*30.48, (y-21.75)*30.48] for x, y in (
            (64, 4), (14, 4), (4.1, 10.8), (4.1, 31.8), (8.15, 35.85),
            (12.2, 31.8), (12.2, 15), (76, 15), (76, 4), (64, 4))]
        data = dict(center=center, start=center[0], room=[91*30.48, 43.5*30.48])
        regular = Track(data)
        track = Track(data | {"bank_width": 7.25*30.48})
        policy = track.initial() | {"bank": True}
        with self.assertRaisesRegex(ValueError, "wall ride"):
            regular.plan(policy)
        flat = track.plan(track.initial())
        bank = track.plan(policy)
        self.assertEqual(len(bank), len(flat))
        self.assertEqual(flat, regular.plan(regular.initial()))
        self.assertEqual(bank[0], flat[0])
        self.assertEqual(bank[len(bank)//2:], flat[len(flat)//2:])
        self.assertAlmostEqual(min(p[0] for p in bank)/30.48+45.5, -4, delta=.01)
        self.assertLess(max(math.dist(a[:2], b[:2]) for a, b in zip(bank, bank[1:])), 19)
        self.assertEqual(min(bank)[2], 310.)

    def test_reject_open_geometry_or_corrupt_policy(self):
        data = straight()
        data["center"].pop()
        with self.assertRaises(ValueError):
            Track(data)
        track = Track(straight())
        for change in (dict(offsets=[]), dict(offsets=[math.nan]*track.count), dict(pace=0),
                       dict(speeds=[-1.]*track.count), dict(pace=math.inf)):
            with self.subTest(change=change), self.assertRaises(ValueError):
                track.plan(track.initial() | change)


class LearnedLineTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        root = Path(folder.name)
        module = patch("race_line.__file__", str(root / "race_line.py"))
        module.start()
        self.addCleanup(module.stop)
        self.file = root / "norcal_ccw.json"
        corner = [-1402, -1402]
        self.course = dict(room=[4200, 4200], start=corner,
                           center=[corner, [1402, -1402], [1402, 1402], [-1402, 1402], corner],
                           rails=[], dots=[], jumps=[], bank_width=0, gates=[])
        # A circular reference on a square sketch exposes use of the wrong
        # normal. Abrupt speed changes expose any second pass of braking.
        self.line = [[800*math.cos(i*math.tau/801), 800*math.sin(i*math.tau/801), 1600 if i == 1 else 200]
                     for i in range(801)]
        self.data = {"geometry": geometry_signature(self.course),
                     "17.5": {"line": self.line, "setup": {"axles": ["left", "right"]}},
                     "13.5": {"line": [[x, y, 333] for x, y, _ in self.line], "setup": {}}}
        self.file.write_text(json.dumps(self.data), encoding="utf-8")
        self.track = Track(self.course)

    def test_signature_excludes_board_and_metadata_but_includes_whole_course(self):
        expected = hashlib.sha256(json.dumps(self.course, sort_keys=True).encode()).hexdigest()
        self.assertEqual(geometry_signature(self.course | {"board": {}, "revision": 5}), expected)
        self.assertIsNone(geometry_signature(straight()))
        for key in self.course:
            with self.subTest(key=key):
                self.assertNotEqual(geometry_signature(self.course | {key: None}), expected)

    def test_neutral_policy_replays_exact_rows_and_returns_independent_copies(self):
        seed = self.track.race_seed("17.5")
        self.assertEqual(seed["policy"], self.track.initial() | {"reference": "17.5"})
        points = self.track.plan(seed["policy"])
        self.assertEqual(json.dumps(points), json.dumps(self.line))
        seed["setup"]["axles"][0] = "modified"
        seed["policy"]["offsets"][0] = 20
        points[1][2] = 42
        again = self.track.race_seed("17.5")
        self.assertEqual(again["setup"], self.data["17.5"]["setup"])
        self.assertEqual(self.track.plan(again["policy"]), self.line)
        other = self.track.race_seed("13.5")
        self.assertEqual(self.track.plan(other["policy"]), self.data["13.5"]["line"])

    def test_seed_skips_unavailable_diff_oil_without_changing_the_line_or_other_edits(self):
        edits = {"Front diff oil": "15K", "Front bar mm": "1.6", "Rear camber delta deg": "-1"}
        self.data["17.5"]["setup"] = edits
        self.file.write_text(json.dumps(self.data), encoding="utf-8")
        for kind, oil in (("Open", "N/A"), ("Spool", "N/A"), ("Gear", "20K")):
            with self.subTest(kind=kind):
                board = {"Front diff type": kind, "Front diff oil": oil, "Front bar mm": "?"}
                track = Track(self.course | {"board": board})
                seed = track.race_seed("17.5")
                expected = edits if kind == "Gear" else {"Front bar mm": "1.6", "Rear camber delta deg": "-1"}
                self.assertEqual(seed["setup"], expected)
                self.assertEqual(track.plan(seed["policy"]), self.line)
                self.assertEqual(board["Front diff oil"], oil)

    def test_shared_line_keeps_same_reference_and_cannot_change_board_or_motor(self):
        self.assertIsNone(self.track.comparison_line("17.5"))
        choice = self.data["17.5"]
        choice["comparison"] = {"offsets": [10]*64, "pace": .96}
        self.file.write_text(json.dumps(self.data), encoding="utf-8")
        track = Track(self.course)
        shared = track.comparison_line("17.5")
        self.assertEqual(shared["reference"], "17.5")
        self.assertEqual(shared["pace"], .96)
        self.assertEqual(track.race_seed("17.5")["policy"]["offsets"], [0]*64)
        self.assertNotEqual(track.plan(shared), self.line)
        choice["comparison"] = {"reference": "13.5"}
        self.file.write_text(json.dumps(self.data), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "comparison targets"):
            Track(self.course).comparison_line("17.5")

    def test_common_control_line_has_separate_targets_and_cues_for_each_class(self):
        path = [[x, y, 400.] for x, y, _ in self.line]
        self.data["control_line"] = path
        self.data["17.5"]["comparison"] = {"pace": .9}
        self.data["13.5"]["comparison"] = {}
        self.data["13.5"]["air_pitch_deg"] = []
        self.file.write_text(json.dumps(self.data), encoding="utf-8")
        track = Track(self.course)
        first = track.comparison_line("17.5")
        second = track.comparison_line("13.5")
        self.assertTrue(first["control_line"])
        self.assertEqual(first["reference"], "17.5")
        self.assertAlmostEqual(track.plan(first)[42][2], 360)
        self.assertEqual(track.plan(second), path)
        self.assertNotIn("air_pitch_deg", second)
        self.assertEqual(track.plan(track.race_seed("17.5")["policy"]), self.line)
        self.data["control_line"] = path[:-1]
        self.file.write_text(json.dumps(self.data), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "reference line"):
            Track(self.course).comparison_line("17.5")

    def test_adjustments_follow_reference_normal_blend_across_seam_and_cap_speed(self):
        policy = self.track.race_seed("17.5")["policy"]
        policy["offsets"][0] = 15
        policy["speeds"][0] = 1.3
        policy["pace"] = 1.1
        line = self.track.plan(policy)
        self.assertAlmostEqual(line[0][0], 790.)
        self.assertAlmostEqual(line[0][1], 0.)
        self.assertAlmostEqual(line[0][2], 200*1.1*1.2)
        self.assertEqual(line[1][2], 1800.)
        self.assertTrue(790 < math.hypot(*line[-1][:2]) < 791)
        self.assertEqual(line[400][:2], self.line[400][:2])
        self.assertAlmostEqual(line[400][2], 220.)

    def test_unknown_motor_missing_file_or_changed_geometry_cannot_load_a_reference(self):
        for motor in (17.5, "8.5", None):
            self.assertIsNone(self.track.race_seed(motor))
            with self.assertRaises(ValueError):
                self.track.plan(self.track.initial() | {"reference": motor})
        changed = Track(self.course | {"dots": [[0, 0]]})
        self.assertIsNone(changed.race_seed("17.5"))
        with self.assertRaises(ValueError):
            changed.plan(changed.initial() | {"reference": "17.5"})
        with self.assertRaisesRegex(ValueError, "bank"):
            self.track.plan(self.track.initial() | {"reference": "17.5", "bank": True})
        self.file.unlink()
        self.assertIsNone(self.track.race_seed("17.5"))

    def test_untrained_and_ineligible_tracks_never_read_reference_file(self):
        self.file.write_text("not json", encoding="utf-8")
        self.track.plan(self.track.initial())
        self.assertIsNone(self.track.race_seed("99"))
        small = Track(straight(gates=[], dots=[], rails=[], jumps=[], bank_width=0))
        self.assertIsNone(small.race_seed("17.5"))
        incomplete = self.course.copy()
        del incomplete["gates"]
        self.assertIsNone(Track(incomplete).race_seed("13.5"))

    def test_reference_rejects_missing_rows_or_invalid_targets(self):
        self.data["13.5"]["line"].pop()
        self.data["17.5"]["line"][0][2] = math.nan
        self.file.write_text(json.dumps(self.data), encoding="utf-8")
        for motor in ("17.5", "13.5"):
            with self.assertRaisesRegex(ValueError, "reference line"):
                self.track.plan(self.track.initial() | {"reference": motor})

    def test_conflicting_motor_does_not_load_another_class_setup(self):
        self.data["13.5"]["setup"]["Wind T"] = "17.5"
        self.file.write_text(json.dumps(self.data), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "motor"):
            self.track.race_seed("13.5")
        with self.assertRaisesRegex(ValueError, "motor"):
            self.track.plan(self.track.initial() | {"reference": "13.5"})


class LapAuditTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.path = Path(folder.name) / "lap.csv"

        def area(a, b):
            return [[-40, a], [40, a], [40, b], [-40, b], [-40, a]]

        # The car heads in +Y. The jumps are deliberately listed out of order.
        self.track = dict(room=[1200, 1200], jumps=[
            dict(type="double", position=[0, 0], yaw=90,
                 areas=[area(-50, 20), area(80, 155), area(20, 80)]),
            dict(type="tabletop", areas=[area(-150, -120), area(-120, -90), area(-90, -65)]),
            dict(type="drop", position=[0, 230], yaw=90, areas=[area(180, 230)])])

    def audit(self, landing=100, contact=15, landings=None):
        rows = ["x_cm,y_cm,z_cm,contacts,yaw_deg" + (",landing_mask" if landings is not None else "")]
        for y in range(-180, 341, 5):
            mask = 0 if 10 <= y < landing or 240 <= y < 300 else contact
            extra = "" if landings is None else f",{landings.get(y, 0)}"
            rows.append(f"0,{y},20,{mask},90{extra}")
        self.path.write_text("\n".join(rows), encoding="utf-8")
        return audit_lap(self.path, self.track)

    def test_footprints_wheel_contact_and_positions_in_jump_frame(self):
        report = self.audit()
        self.assertEqual(report, json.loads(json.dumps(report, allow_nan=False)))
        self.assertEqual(report["visit_order"], [1, 0, 2])
        double, table, drop = report["jumps"]
        self.assertEqual(table["areas"], [0, 1, 2])
        self.assertEqual(table["deck_all_wheels_samples"], 6)
        self.assertEqual(double["areas"], [0, 2, 1])
        self.assertEqual(double["gap_samples"], 12)
        self.assertEqual(double["gap_contact_samples"], 0)
        self.assertEqual(double["landing_contact_samples"], 11)
        self.assertTrue(double["touchdown_on_landing"])
        self.assertFalse(report["landing_masks"])
        self.assertIsNone(double["touchdown_mask"])
        self.assertAlmostEqual(double["touchdown_cm"], 100)
        self.assertEqual(double["departure_sample"], 38)
        self.assertEqual(double["touchdown_sample"], 56)
        self.assertAlmostEqual(drop["touchdown_cm"], 70)

    def test_first_wheel_impact_must_be_on_this_double_at_touchdown(self):
        # Put the observed double at index five, as on Nor-Cal's final jump.
        self.track["jumps"] = [dict(type="double", areas=[]) for _ in range(5)] + self.track["jumps"]
        front_right = 2 << 20
        report = self.audit(contact=3, landings={100: front_right})
        self.assertTrue(report["landing_masks"])
        double = report["jumps"][5]
        self.assertEqual(double["touchdown_mask"], 2)
        self.assertTrue(double["touchdown_on_landing"])
        for impacts in ({}, {100: 2}, {105: front_right}):
            with self.subTest(impacts=impacts):
                missed = self.audit(contact=3, landings=impacts)["jumps"][5]
                self.assertEqual(missed["touchdown_mask"], 0)
                self.assertFalse(missed["touchdown_on_landing"])

    def test_tire_landing_does_not_replace_chassis_and_gap_checks(self):
        short = self.audit(60, contact=1, landings={60: 1})["jumps"][0]
        self.assertEqual(short["touchdown_mask"], 1)
        self.assertGreater(short["gap_contact_samples"], 0)
        self.assertFalse(short["touchdown_on_landing"])

    def test_inconsistent_landing_mask_rejected(self):
        for bad in ({100: -1}, {100: 2}, {100: 1 << 4}, {100: 1 << 24}, {50: 1}):
            with self.subTest(bad=bad), self.assertRaisesRegex(ValueError, "landing mask"):
                self.audit(contact=1, landings=bad)

    def test_reports_short_long_or_missing_jumps_without_disqualifying(self):
        short = self.audit(60, 1)["jumps"][0]
        self.assertEqual(short["gap_contact_samples"], 4)
        self.assertFalse(short["touchdown_on_landing"])
        long = self.audit(165)["jumps"][0]
        self.assertEqual(long["landing_contact_samples"], 0)
        self.assertFalse(long["touchdown_on_landing"])
        grounded = self.audit(0)["jumps"][0]
        self.assertIsNone(grounded["touchdown_on_landing"])
        self.track["jumps"][0]["areas"] = []
        skipped = self.audit()
        self.assertEqual(skipped["visit_order"], [1, 2])
        self.assertEqual(skipped["jumps"][0]["areas"], [])

    def test_parallel_rail_and_marker_use_swept_tire_width(self):
        self.track["rails"] = [[[70, 0], [70, 50]]]
        report = self.audit()
        self.assertEqual(report["max_sample_step_cm"], 5)
        self.assertAlmostEqual(report["clearance_lower_bound_cm"], 70-5-13)
        self.track["dots"] = [[50, 100]]
        bound = self.audit()["clearance_lower_bound_cm"]
        self.assertLessEqual(bound, 50-15-13)
        self.assertGreaterEqual(bound, 50-15-13-.01)

    def rail_bound(self, rail, start, end):
        self.track.update(jumps=[], rails=[rail])
        self.path.write_text("x_cm,y_cm,z_cm,contacts,yaw_deg\n" +
                             "".join(f"{x},{y},0,15,{angle}\n" for x, y, angle in (start, end)),
                             encoding="utf-8")
        return audit_lap(self.path, self.track)["clearance_lower_bound_cm"]

    def test_padded_rail_end_face_contact_and_diagonal_corner_gap(self):
        rail = [[0, 0], [100, 0]]
        for gap in (-.2, 0., .2):
            pose = 100+.1+18+gap, 0, 0
            self.assertAlmostEqual(self.rail_bound(rail, pose, pose), gap)
        # Rotate everything together. The two closest corners are 3 cm
        # apart along the rail and 4 cm apart across it, for 5 cm clearance.
        angle = math.radians(32)
        c, s = math.cos(angle), math.sin(angle)
        x, y = 100+.1+18+3, 5+13+4
        pose = x*c-y*s, x*s+y*c, 32
        self.assertAlmostEqual(self.rail_bound([[0, 0], [100*c, 100*s]], pose, pose), 5.)

    def test_motion_between_safe_endpoints_can_cross_the_rail(self):
        # A rail query expanded by just the 17 cm wall bound and the tire
        # radius would miss both samples, even as the car crosses the rail.
        self.track["room"] = [600, 400]
        rail = [[-15, 0], [15, 0]]
        self.assertLessEqual(self.rail_bound(rail, (0, -85, 0), (0, 85, 0)), 0)
        self.assertAlmostEqual(self.rail_bound(rail, (36, -85, 0), (36, 85, 0)), 36-18-15-.1)

    def test_rotation_sweeps_the_outer_tire_corner_near_a_rail(self):
        radius = math.hypot(18, 13)
        for gap in (-.2, .3):
            x = radius+5+gap
            bound = self.rail_bound([[x, -50], [x, 50]], (0, 0, 0), (0, 0, 90))
            self.assertLessEqual(bound, gap)
            self.assertGreater(bound, gap-.01)
        wrapped = self.rail_bound([[24, -50], [24, 50]], (0, 0, 179), (0, 0, -179))
        angle = math.radians(1)
        actual = 24-5-18*math.cos(angle)-13*math.sin(angle)
        self.assertLessEqual(wrapped, actual)
        self.assertGreater(wrapped, actual-.01)

    def test_marker_clearance_accounts_for_rotation_across_yaw_wrap(self):
        self.track.update(jumps=[], dots=[[50, 0]])
        self.path.write_text("x_cm,y_cm,z_cm,contacts,yaw_deg\n"
                             "0,0,0,15,179\n0,0,0,15,-179\n", encoding="utf-8")
        bound = audit_lap(self.path, self.track)["clearance_lower_bound_cm"]
        closest = 50*math.cos(math.radians(1))-18-15
        self.assertLessEqual(bound, closest)
        self.assertGreaterEqual(bound, closest-.01)

    def test_dot_between_samples_and_centimetre_margin_at_speed(self):
        self.track.update(jumps=[], dots=[[0, 0]])
        for x in (27.7, 28.6):
            self.path.write_text("x_cm,y_cm,z_cm,contacts,yaw_deg\n"
                                 f"{x},-41,0,15,90\n{x},41,0,15,90\n", encoding="utf-8")
            bound = audit_lap(self.path, self.track)["clearance_lower_bound_cm"]
            self.assertLessEqual(bound, x-28+1e-8)
            self.assertGreaterEqual(bound, x-28-.01)


class LapTraceTests(unittest.TestCase):
    gates = [[[0, -1], [0, 1]], [[5, -1], [5, 1]], [[5, 5], [5, 3]]]
    sectors = [.0125, .025, .0325]

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.path = Path(folder.name) / "lap.csv"
        positions = [(0, 0), (2, 0), (4, 0), (6, 0), (8, 0), (8, 2), (8, 4), (6, 4),
                     (4, 4), (2, 4), (0, 4), (-2, 4), (-2, 2), (-2, 0), (0, 0)]
        self.rows = [(i*.005, x, y) for i, (x, y) in enumerate(positions)]

    def save(self, rows):
        self.path.write_text("time_s,x_cm,y_cm\n" + "".join(f"{t},{x},{y}\n" for t, x, y in rows),
                             encoding="utf-8")

    def test_interpolated_crossings_ignore_extensions_of_stripes(self):
        self.save([(0, -.00005, 0), *self.rows[1:-1], (.07, .00005, 0)])
        verify_lap(self.path, self.gates, self.sectors)

    def test_reject_missed_reverse_duplicate_or_out_of_order_crossings(self):
        self.save(self.rows)
        loop, out, back = self.gates
        for gates in ([loop, back, out], [loop, out[::-1], back], [loop, out, [[5, 8], [5, 7]]]):
            with self.subTest(gates=gates), self.assertRaises(ValueError):
                verify_lap(self.path, gates, self.sectors)
        self.save([*self.rows, *((t+.07, x, y) for t, x, y in self.rows[1:])])
        with self.assertRaisesRegex(ValueError, "duplicated"):
            verify_lap(self.path, self.gates, [2*t for t in self.sectors])

    def test_reject_wrong_sector_times_even_when_total_matches(self):
        self.save(self.rows)
        with self.assertRaisesRegex(ValueError, "Sector 1"):
            verify_lap(self.path, self.gates, [.0127, .0248, .0325])

    def test_reject_bad_timestamps_nonfinite_coordinates_or_clipped_endpoints(self):
        for rows in (self.rows[:4]+self.rows[6:], self.rows[:4]+self.rows[3:],
                     [(0, math.nan, 0), *self.rows[1:]], [(0, 0, 4), *self.rows[1:]],
                     self.rows[:-1], self.rows[1:]):
            self.save(rows)
            with self.assertRaises(ValueError):
                verify_lap(self.path, self.gates, self.sectors)


if __name__ == "__main__":
    unittest.main()
