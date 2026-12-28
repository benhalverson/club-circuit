"""Search and validation contracts. Run python3 -B Tests/test_race_search.py."""
from copy import deepcopy
from math import nan
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Scripts"))
from race_search import _Attempt, _adjustments, _combine_sectors, search
sys.path.pop(0)


class Track:
    count, length = 20, 3500
    turns = [.005, -.006, .003, 0.] * 5
    gate_stations = [300, 1900]

    @classmethod
    def initial(cls):
        return {"pace": 1., "offsets": [0.]*cls.count, "speeds": [1.]*cls.count}


BOARD = {"Pinion T": "25", "Front bar mm": "1.7", "Rear bar mm": "?",
         "Front shock Oil wt": "37.5", "Rear shock Oil wt": "32.5",
         "Front diff oil": "20K", "Rear diff oil": "30K", "Offset mm": "0",
         "FL spacers": "0", "FR spacers": "1", "FL Toe trim °": ".3",
         "FR Toe trim °": ".1", "RL Toe trim °": "0", "RR Toe trim °": "0",
         "Pack V": "7.4", "Base RPM": "30000"}
BOARD.update({f"{corner} {field}": value for corner in ("FL", "FR", "RL", "RR")
              for field, value in (("collar", "0"), ("link", "60"))})


class Simulation:
    """Return scripted observations and preserve each proposal at call time."""
    def __init__(self, measure):
        self.measure = measure
        self.runs = {}

    def __call__(self, policy, setup, phase, variant):
        index = len(self.runs) + 10
        self.runs[index] = deepcopy((policy, setup, phase, variant))
        t, progress = self.measure(policy, setup, phase, variant)
        return {"id": index, "valid": t is not None, "seconds": t,
                "progress": progress, "reason": "" if t else "Barrier clearance",
                "sectors": [t*.4, t*.6] if t else []}


class RaceSearch(unittest.TestCase):
    def test_short_restart_tests_seeded_line_and_braking_before_hardware(self):
        initial = {"policy": Track.initial() | {"reference": "17.5"},
                   "setup": {"Pinion T": "27"}}

        def trials(seed):
            sim = Simulation(lambda p, s, *_: (17.-sum(p["offsets"])*.01, 1.))
            search(Track, BOARD | {"Wind T": "17.5"}, sim, 22, 2, seed, initial=initial)
            return [(p, phase) for p, _, phase, _ in sim.runs.values() if phase != "validation"]

        a = trials(74)
        self.assertEqual(a, trials(74))
        self.assertNotEqual(a, trials(79))
        phases = [phase for _, phase in a]
        self.assertLess(phases.index("sector"), phases.index("front-bar"))
        lines = [p for p, k in a if k == "line"]
        speeds = [p for p, k in a if k == "sector"]
        self.assertEqual(len(lines), 2)
        self.assertEqual(len(speeds), 2)
        self.assertEqual(lines[0]["offsets"], [-v for v in lines[1]["offsets"]])
        self.assertTrue(all(p["offsets"] == lines[0]["offsets"] for p in speeds))
        self.assertNotEqual(speeds[0]["speeds"], speeds[1]["speeds"])

    def test_crossover_builds_new_targets_only_from_complete_drives(self):
        def attempt(n, times, valid=True):
            p = {"offsets": [n]*4, "speeds": [1+n/100]*4, "pace": 1., "reference": "17.5"}
            return _Attempt(p, {}, {"seconds": sum(times), "sectors": times, "valid": valid})

        base = attempt(0, [9, 9])
        candidates = [attempt(1, [8, 9.2]), attempt(2, [9.1, 8]), attempt(3, [2, 2], False)]
        combined = _combine_sectors(Track, base, candidates, [1, 0, 0, 1])
        self.assertEqual(combined["offsets"], [2, 1, 1, 2])
        self.assertEqual(combined["speeds"], [1.02, 1.01, 1.01, 1.02])
        self.assertNotIn("seconds", combined)
        self.assertEqual(base.policy["offsets"], [0]*4)

    def test_learned_line_starts_from_the_same_targets_on_each_board(self):
        class Learned(Track):
            @classmethod
            def race_seed(cls, motor):
                return {"policy": cls.initial() | {"reference": motor},
                        "setup": {"Pinion T": "27", "Rear diff oil": "15K"}}

        sim = Simulation(lambda p, s, *_: (17.-.2*("Pinion T" in s), 1.))
        decision = search(Learned, BOARD | {"Wind T": "17.5"}, sim, 38, 3, 74, motor="13.5")
        baseline, original, _, _ = sim.runs[10]
        self.assertEqual(baseline["reference"], "13.5")
        self.assertEqual(original, {"Wind T": "13.5"})
        self.assertEqual(sim.runs[11][:2], (baseline, original | {"Pinion T": "27", "Rear diff oil": "15K"}))
        self.assertEqual(decision["baseline"], decision["matched"])
        self.assertNotEqual(decision["winner"], decision["baseline"])
        phases = {phase for _, _, phase, _ in sim.runs.values()}
        self.assertTrue({"revert", "pace", "line", "sector", "setup", "explore"} <= phases)
        for policy, setup, _, _ in sim.runs.values():
            self.assertEqual(policy.get("reference"), "13.5")
            self.assertEqual(setup["Wind T"], "13.5")
            self.assertFalse(policy.get("bank"))

    def test_learned_route_recovers_under_different_hardware(self):
        class Changed(Track):
            @classmethod
            def race_seed(cls, motor):
                return {"policy": cls.initial() | {"reference": motor}, "setup": {}}

        sim = Simulation(lambda p, *_: (None, .45) if p.get("reference") else (22., 1.))
        decision = search(Changed, {}, sim, 16, 2, 7, motor="17.5")
        self.assertTrue(decision["winner"])
        self.assertNotIn("reference", sim.runs[decision["winner"][0]][0])
        with self.assertRaisesRegex(ValueError, "different motor"):
            search(Changed, {"Wind T": "17.5"}, sim, 3, 2, 7, motor="17.5", initial=Changed.race_seed("13.5"))

    def test_pitch_cues_are_identical_on_saved_and_fitted_boards(self):
        cues = [-12, -18, -18, -12, -12, -18]
        tuned = Track.initial() | {"reference": "17.5", "air_pitch_deg": cues}
        sim = Simulation(lambda p, s, *_: (17.-.2*("Pinion T" in s), 1.))
        result = search(Track, BOARD | {"Wind T": "17.5"}, sim, 2, 3, 74, motor="17.5",
                        initial={"policy": tuned, "setup": {"Pinion T": "27"}})
        self.assertEqual(result["baseline"], result["matched"])
        self.assertNotEqual(result["matched"], result["winner"])
        for policy, _, _, _ in sim.runs.values():
            self.assertEqual(policy["air_pitch_deg"], cues)

    def test_shared_targets_get_independent_repeats_when_a_fast_control_later_fails(self):
        class Learned(Track):
            @classmethod
            def race_seed(cls, motor):
                return {"policy": cls.initial() | {"reference": motor}, "setup": {"Pinion T": "27"}}

            @classmethod
            def comparison_line(cls, motor):
                return cls.initial() | {"reference": motor, "pace": .90}

        def measure(p, s, phase, variant):
            if "Pinion T" not in s and p["pace"] > .9 and variant == 2:
                return None, .6
            return 18.-p["pace"]-.4*("Pinion T" in s), 1.

        sim = Simulation(measure)
        decision = search(Learned, BOARD | {"Wind T": "17.5"}, sim, 7, 3, 74)
        slower = decision["comparison"]
        self.assertNotEqual(slower["matched"], decision["matched"])
        self.assertEqual(sim.runs[decision["winner"][0]][0]["pace"], 1.015)
        for label in ("matched", "winner"):
            group = [sim.runs[i] for i in slower[label]]
            self.assertEqual([p["pace"] for p, _, _, _ in group], [.9]*3)
            self.assertEqual([v for _, _, _, v in group], [0, 1, 2])
            self.assertTrue(all(phase == "validation" for _, _, phase, _ in group))
            self.assertTrue(all(("Pinion T" in s) == (label == "winner") for _, s, _, _ in group))

    def test_reduced_shared_targets_hold_the_double_approaches(self):
        class Learned(Track):
            count = 64

            @classmethod
            def race_seed(cls, motor):
                return {"policy": cls.initial() | {"reference": motor}, "setup": {"Pinion T": "27"}}

        def measure(p, s, phase, variant):
            return (16., 1.) if s else (17., 1.) if p["speeds"][4] < 1 else (None, .6)

        sim = Simulation(measure)
        decision = search(Learned, BOARD | {"Wind T": "17.5"}, sim, 7, 3, 74)
        paired = decision["comparison"]
        control = sim.runs[paired["matched"][0]][0]
        self.assertEqual(control, sim.runs[paired["winner"][0]][0])
        self.assertEqual(control["speeds"][4], .965)
        self.assertTrue(all(control["speeds"][k] == 1. for k in [21, 22, 27, 28, 56, 57, 58]))

    def test_motor_is_fixed_for_search_reverts_and_matched_controls(self):
        board = BOARD | {"Wind T": "17.5"}
        for wind in ("13.5", "17.5"):
            with self.subTest(wind=wind):
                sim = Simulation(lambda p, s, *_: (20. - p["pace"] - .5*("Pinion T" in s), 1.))
                decision = search(Track, board, sim, 60, 3, 74, motor=wind)
                self.assertEqual(decision["motor"], wind)
                for _, setup, _, _ in sim.runs.values():
                    self.assertEqual(setup["Wind T"], wind)
                self.assertIn("Pinion T", sim.runs[decision["winner"][0]][1])
                for group in ("baseline", "matched"):
                    for i in decision[group]:
                        self.assertEqual(sim.runs[i][1], {"Wind T": wind})
        self.assertEqual(board, BOARD | {"Wind T": "17.5"})

    def test_resumes_infer_the_class_and_keep_controls_distinct_from_tuning(self):
        board = BOARD | {"Wind T": "17.5"}
        saved = {"policy": Track.initial() | {"pace": 1.2}, "setup": {}}
        for wind, extra in (("17.5", {}), ("13.5", {"setup": {"Wind T": "13.5"}}),
                            ("13.5", {"board": {"Wind T": "13.5"}}), ("13.5", {"motor": "13.5"})):
            with self.subTest(extra=extra):
                initial = saved | extra
                snapshot = deepcopy(initial)
                sim = Simulation(lambda p, *_: (20. - p["pace"], 1.))
                decision = search(Track, board, sim, 2, 3, 74, initial)
                self.assertEqual(initial, snapshot)
                self.assertEqual(decision["motor"], wind)
                self.assertEqual(decision["matched"], decision["winner"])
                self.assertEqual(len(decision["groups"]), 2)
                for _, setup, _, _ in sim.runs.values():
                    self.assertEqual(setup, {} if wind == "17.5" else {"Wind T": "13.5"})

    def test_different_or_conflicting_resumed_class_rejected_before_driving(self):
        board = BOARD | {"Wind T": "17.5"}
        base = {"policy": Track.initial(), "setup": {}}
        override = base | {"setup": {"Wind T": "13.5"}}
        for initial, wind in ((base, "13.5"), (override, "17.5"), (override | {"board": board}, None),
                              (override | {"motor": "17.5"}, None), (base | {"motor": "5.5"}, None),
                              (None, "5.5")):
            with self.subTest(initial=initial, wind=wind), self.assertRaisesRegex(ValueError, "motor"):
                search(Track, board, self.fail, 2, 3, 74, initial, wind)

    def test_brake_and_tire_options_are_separate_trials(self):
        board = {"Brake EPA %": "80", "Front sidewall glue": "On", "Rear tread": "Mezzo yellow U6891",
                 "Front insert": "As supplied", "Rear insert": "As supplied", "Wind T": "17.5"}
        sim = Simulation(lambda *_: (21., 1.))
        search(Track, board, sim, 40, 2, 74)
        edits = [s for _, s, phase, _ in sim.runs.values() if phase == "setup"]
        self.assertEqual(edits[:5], [{"Brake EPA %": "90"}, {"Brake EPA %": "100"},
                                     {"Front insert": "Closed cell"},
                                     {"Rear insert": "Closed cell"}, {"Rear tread": "Mini Dart yellow U6835"}])
        self.assertTrue(all("Wind T" not in s for _, s, _, _ in sim.runs.values()))
        sim = Simulation(lambda *_: (21., 1.))
        search(Track, {"Front sidewall glue": "Off", "Brake EPA %": "90",
                       "Rear insert": "N/A", "Rear tread": "?"}, sim, 25, 2, 74)
        self.assertEqual([s for _, s, phase, _ in sim.runs.values() if phase == "setup"],
                         [{"Brake EPA %": "100", "Front sidewall glue": "On"}])

    def test_throttle_endpoint_can_limit_wheelspin_without_changing_the_motor(self):
        for saved, options in (("100", ("95", "90")), ("95", ("90", "100"))):
            board = {"Throttle EPA %": saved, "Wind T": "13.5", "Mechanical °": "28"}
            sim = Simulation(lambda *_: (16.2, 1.))
            search(Track, board, sim, 25, 2, 74)
            changes = [s for _, s, phase, _ in sim.runs.values() if phase == "setup"]
            self.assertEqual(changes, [{"Throttle EPA %": v} for v in options])
            self.assertEqual(board["Throttle EPA %"], saved)

    def test_slipper_trials_keep_the_saved_pad_build_and_skip_center_diffs(self):
        key = "Turns from locked"
        for drive, saved, values in (("Decoupled", "?", ["0.5", "0.625", "0.75"]),
                                     ("Slipper", "0.5", ["0.625", "0.75"]),
                                     ("Center diff", "N/A", [])):
            board = {"Center drive": drive, key: saved, "Pad count": "2"}
            changes = dict(_adjustments(board)).get((key,), [{}])
            self.assertEqual(changes, [{}] + [{key: value} for value in values])
            self.assertEqual(board[key], saved)

    def test_episode_budget_clean_finalists_and_seeded_proposals(self):
        def measure(policy, setup, phase, variant):
            if policy["pace"] > 1.32:
                return None, .61
            return (28 - policy["pace"] - sum(policy["offsets"])/1000
                    - (.2 if setup.get("Pinion T") == "24" else 0) + variant*.005, 1)

        board = deepcopy(BOARD)
        first = Simulation(measure)
        decision = search(Track, board, first, 80, 5, seed=123)
        self.assertEqual(board, BOARD)
        second = Simulation(measure)
        self.assertEqual(search(Track, board, second, 80, 5, seed=123), decision)
        self.assertEqual(first.runs, second.runs)
        groups = decision["groups"]
        self.assertLessEqual(len(groups), 5)
        self.assertEqual(len(first.runs), 80 + len(groups)*5)
        self.assertEqual(first.runs[10], (Track.initial(), {}, "baseline", 0))
        for ids in groups:
            # No observation from training is allowed to double as a repeat.
            self.assertEqual([first.runs[i][2:] for i in ids], [("validation", j) for j in range(5)])
            self.assertTrue(all(i >= 90 for i in ids))
        chosen, control, base = [first.runs[decision[k][0]] for k in ("winner", "matched", "baseline")]
        self.assertEqual(base[:2], (Track.initial(), {}))
        self.assertEqual(control[:2], (chosen[0], {}))
        self.assertEqual(chosen[1]["Pinion T"], "24")
        self.assertTrue(any(chosen[0]["offsets"]))
        self.assertGreater(chosen[0]["pace"], 1.)

    def test_allowed_board_changes_are_relative_paired_and_bounded(self):
        board = BOARD | {"Rear diff oil": "N/A", "FL spacers": "2", "FR spacers": "3"}
        sim = Simulation(lambda *_: (21., 1.))
        search(Track, board, sim, 100, 3, 100)
        edits = [s for _, s, phase, _ in sim.runs.values() if phase == "setup"]
        self.assertEqual(set().union(*edits),
                         {"Pinion T", "Front bar mm", "Rear bar mm", "Offset mm",
                          "Front camber delta deg", "Rear camber delta deg",
                          "Front height delta mm", "Rear height delta mm",
                          "Front shock Oil wt", "Rear shock Oil wt", "Front diff oil",
                          "FL Inner stack mm", "FR Inner stack mm", "FL Toe trim °",
                          "FR Toe trim °", "RL Toe trim °", "RR Toe trim °"})
        for edit in edits:
            self.assertTrue(-4.1 <= float(edit.get("Offset mm", 0)) <= .88)
            self.assertIn(int(edit.get("Pinion T", "25")), range(23, 28))
            self.assertIn(edit.get("Front diff oil", "20K"), ("10K", "15K", "20K", "25K", "30K"))
            if "FL Inner stack mm" in edit:
                self.assertEqual(int(edit["FR Inner stack mm"]), int(edit["FL Inner stack mm"]) + 1)
                self.assertLessEqual(int(edit["FR Inner stack mm"]), 3)
            if "FL Toe trim °" in edit:
                self.assertAlmostEqual(float(edit["FL Toe trim °"]) - float(edit["FR Toe trim °"]), .2)

    def test_relative_alignment_and_guided_apex_moves(self):
        class Bend(Track):
            turns = [0.]*Track.count
            turns[4] = .01
            turns[10] = -.01
        sim = Simulation(lambda *_: (21., 1.))
        search(Bend, BOARD, sim, 35, 3, 123)
        setups = [s for _, s, phase, _ in sim.runs.values() if phase == "setup"]
        self.assertEqual(setups[0], {"Front camber delta deg": "-2", "Rear camber delta deg": "-2"})
        for axle in ("Front", "Rear"):
            self.assertIn({f"{axle} camber delta deg": "-1"}, setups)
            self.assertIn({f"{axle} height delta mm": "0.5"}, setups)
        line = next(p for p, _, phase, _ in sim.runs.values() if phase == "line")
        self.assertLess(line["offsets"][2], 0)
        self.assertGreater(line["offsets"][4], 0)
        self.assertLess(line["offsets"][6], 0)
        self.assertLess(line["offsets"][10], 0)

    def test_failure_moves_braking_before_the_stalled_turn(self):
        def stall(policy, *_):
            if policy["speeds"][9] > .9:
                return None, .5
            return 22., 1.

        sim = Simulation(stall)
        decision = search(Track, BOARD, sim, 18, 3, 99)
        policy, setup, phase, _ = sim.runs[11]
        self.assertEqual((setup, phase), ({}, "recover"))
        self.assertLess(policy["speeds"][9], .9)
        self.assertEqual(policy["speeds"][0], 1.)
        self.assertTrue(decision["winner"])
        self.assertNotEqual(decision["winner"], decision["baseline"])

    def test_bank_is_measured_against_flat_and_retained_if_faster(self):
        class Bank(Track):
            bank_width = 221.
        sim = Simulation(lambda p, *_: (24. - p["pace"] - .4*p.get("bank", False), 1.))
        decision = search(Bank, BOARD, sim, 25, 3, 123)
        routes = [p["bank"] for p, _, phase, _ in sim.runs.values() if phase == "bank"]
        self.assertEqual(routes, [True, False])
        best = sim.runs[decision["winner"][0]][0]
        self.assertTrue(best["bank"])
        self.assertGreater(best["pace"], 1.)

    def test_lucky_setup_cannot_beat_a_repeatable_saved_car(self):
        def measure(policy, setup, phase, variant):
            if setup:
                if phase == "validation" and variant == 2:
                    return None, .95
                return 17., 1.
            return (18. if policy["pace"] > 1 else 20.), 1.

        sim = Simulation(measure)
        warm = {"policy": Track.initial() | {"pace": 1.1}, "setup": {"Pinion T": "24"}}
        decision = search(Track, BOARD, sim, 2, 3, 2, initial=warm)
        self.assertEqual(decision["winner"], decision["matched"])
        self.assertEqual(sim.runs[decision["winner"][0]][:2], (warm["policy"], {}))
        self.assertEqual(sim.runs[decision["baseline"][0]][:2], (Track.initial(), {}))

    def test_isolated_straight_speed_and_gearing_against_previous_validated_line(self):
        class Straight(Track):
            turns = [0.]*9 + Track.turns[9:]

        def measure(policy, setup, *_):
            return (22 - policy["pace"] - policy["speeds"][3]
                    - .1*(setup.get("Pinion T") == "26"), 1.)

        sim = Simulation(measure)
        initial = {"policy": Straight.initial() | {"pace": 1.3}, "setup": {"Rear diff oil": "25K"}}
        decision = search(Straight, BOARD, sim, 10, 3, 74, initial=initial)
        sweep = [(p, s) for p, s, phase, _ in sim.runs.values() if phase == "straight"]
        self.assertEqual(len(sweep), 4)
        for policy, setup in sweep:
            self.assertEqual(setup, initial["setup"])
            self.assertEqual(policy["pace"], 1.3)
            self.assertTrue(all(v > 1 for v in policy["speeds"][:6]))
            self.assertEqual(policy["speeds"][6:], [1.]*(Track.count-6))
        groups = [sim.runs[ids[0]][:2] for ids in decision["groups"]]
        self.assertIn((initial["policy"], initial["setup"]), groups)
        winner, setup, _, _ = sim.runs[decision["winner"][0]]
        self.assertEqual(winner["speeds"][3], 1.35)
        self.assertEqual(setup, {"Rear diff oil": "25K", "Pinion T": "26"})

    def test_does_not_spend_laps_repeating_a_known_training_proposal(self):
        sim = Simulation(lambda p, *_: (20., 1) if p["pace"] < 1.2 else (None, .38))
        search(Track, BOARD, sim, 80, 3, 7, initial={"policy": Track.initial(), "setup": {}})
        proposals = [(p, s) for p, s, phase, _ in sim.runs.values() if phase != "validation"]
        self.assertEqual(len(proposals), 80)
        for i, proposal in enumerate(proposals):
            self.assertNotIn(proposal, proposals[:i])

    def test_refinement_retries_a_close_cut_on_both_boards(self):
        def measure(policy, setup, phase, variant):
            offset = policy["offsets"][10]
            if offset > 40 and not setup:
                return None, .5
            return 22. - policy["pace"] - offset/200 - .2*len(setup), 1.

        initial = {"policy": Track.initial() | {"pace": 1.25}, "setup": {"Rear diff oil": "25K"}}
        initial["policy"]["offsets"][10] = 60
        initial["policy"]["offsets"][11] = 40
        sim = Simulation(measure)
        decision = search(Track, BOARD, sim, 15, 3, 74, initial=initial)
        moves = [p["offsets"][10] for p, _, phase, _ in sim.runs.values() if phase == "clearance"]
        self.assertEqual(moves, [45, 30, 15])
        repeats = [(sim.runs[g[0]][0]["offsets"][10], bool(sim.runs[g[0]][1])) for g in decision["groups"]]
        self.assertIn((30, True), repeats)
        self.assertIn((30, False), repeats)
        paired = decision["comparison"]
        self.assertEqual(sim.runs[paired["winner"][0]][0], sim.runs[paired["matched"][0]][0])
        self.assertEqual(sim.runs[paired["winner"][0]][0]["offsets"][10], 30)
        self.assertEqual(sim.runs[paired["matched"][0]][1], {})
        self.assertEqual(initial["policy"]["offsets"][10], 60)

    def test_second_lap_failure_uses_station_not_total_progress(self):
        saved = Simulation(lambda *_: (None, 1.))
        def evaluate(*args):
            return dict(saved(*args), fraction=.72)
        search(Track, BOARD, evaluate, 2, 2, 7)
        recovery = saved.runs[11][0]
        self.assertLess(recovery["speeds"][14], .9)
        self.assertEqual(recovery["speeds"][0], 1.)

    def test_noise_floor_and_paired_median_deviation(self):
        for gains in ([.009]*5, [-.1, -.08, .03, .12, .15], [.02]*5):
            with self.subTest(gains=gains):
                def measure(policy, setup, phase, variant):
                    return (20. - gains[variant] if setup else 20.), 1.
                decision = search(Track, BOARD, Simulation(measure), 2, 5, 10,
                                  initial={"policy": Track.initial(), "setup": {"Pinion T": "26"}})
                self.assertEqual(decision["winner"] == decision["baseline"], gains != [.02]*5)

    def resumed_winner(self, challenger, *, incumbent=16.5, baseline=19., previous_control=18., new_control=18.):
        policy = Track.initial() | {"reference": "17.5", "pace": 1.1}
        initial = {"policy": policy, "setup": {"Pinion T": "26"}}

        def measure(p, setup, phase, variant):
            if p["pace"] == 1.:
                value = baseline
            elif p == policy:
                value = incumbent if setup else previous_control
            else:
                value = challenger if setup else new_control
            return (value[variant] if isinstance(value, list) else value), 1.

        sim = Simulation(measure)
        decision = search(Track, BOARD | {"Wind T": "17.5"}, sim, 3, 5, 74, initial=initial)
        selected, edits = sim.runs[decision["winner"][0]][:2]
        self.assertEqual(sim.runs[decision["matched"][0]][:2], (selected, {}))
        return selected["pace"], edits

    def test_resume_requires_a_repeatable_gain_over_the_eligible_incumbent(self):
        for times in ([16.499, 16.499, 16.499, 16.72, 16.78], [16.60, 16.58, 16.47, 16.38, 16.35]):
            with self.subTest(times=times):
                self.assertEqual(self.resumed_winner(times), (1.1, {"Pinion T": "26"}))
        self.assertEqual(self.resumed_winner(16.40, new_control=16.45), (1.1*1.015, {"Pinion T": "26"}))

    def test_failed_or_ineligible_incumbent_does_not_block_an_eligible_challenger(self):
        for change in ({"incumbent": [16.5, 16.5, None, 16.5, 16.5]}, {"previous_control": 16.501}):
            with self.subTest(change=change):
                self.assertEqual(self.resumed_winner(16.499, **change), (1.1*1.015, {"Pinion T": "26"}))

    def test_resume_preserves_a_clean_baseline_or_a_faster_same_line_control(self):
        self.assertEqual(self.resumed_winner(16.499, baseline=16.501), (1., {}))
        self.assertEqual(self.resumed_winner(16.45, new_control=16.40), (1.1*1.015, {}))

    def test_faster_median_that_loses_most_pairs_is_rejected(self):
        def measure(policy, setup, phase, variant):
            return ([19., 18., 20.] if setup else [18., 20., 19.5])[variant], 1.

        decision = search(Track, BOARD, Simulation(measure), 2, 3, 10,
                          initial={"policy": Track.initial(), "setup": {"Pinion T": "26"}})
        self.assertEqual(decision["winner"], decision["baseline"])

    def test_invalid_trials_never_count_even_at_full_progress(self):
        for t in (None, nan, 0., -1.):
            sim = Simulation(lambda *_: (t, 1.))
            decision = search(Track, BOARD, sim, 12, 3, 45)
            self.assertEqual(decision["winner"], [])
            self.assertEqual(decision["matched"], [])

    def test_identical_times_keep_the_saved_setup_and_line(self):
        sim = Simulation(lambda *_: (20., 1.))
        decision = search(Track, BOARD, sim, 12, 3, 50)
        self.assertEqual(decision["winner"], decision["baseline"])
        self.assertEqual(decision["matched"], decision["baseline"])


if __name__ == "__main__":
    unittest.main()
