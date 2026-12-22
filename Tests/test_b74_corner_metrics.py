"""Synthetic event checks. Run with python3 -B Tests/test_b74_corner_metrics.py."""
from math import cos, radians, sin
from pathlib import Path
from runpy import run_path
from types import SimpleNamespace
import unittest

from b74_corner_metrics import (Crossing, PresentedSamples, TrackPoint, handling_evidence,
                                nor_cal, tire_clearance_mm)


class CornerTests(unittest.TestCase):
    def setUp(self):
        self.quarter, self.hairpin = nor_cal()
        self.previous = None
        self.time = 0.

    def sample(self, x, y, *, turn=None, speed=300, contacts=15, gap=0., visible=None, roll=0.):
        self.time += .01
        step = SimpleNamespace(time=self.time, speed=speed, contacts=contacts, roll=roll,
                               load_n=[4 if contacts & (1 << i) else 0 for i in range(4)],
                               slip_degrees=(0,0,0,0), wheel_bottom_mm=(gap,0,0,0))
        point = TrackPoint(x,y,speed,self.time)
        mesh = (gap if visible is None else visible,0,0,0)
        (turn or self.quarter).step(self.previous,point,step,mesh)
        self.previous = point

    def enter(self, turn, speed=300):
        for x,y in ((11,4),(9,4),(6,5),(5,7)):
            self.sample(x,y,turn=turn,speed=speed)

    def test_directed_gates_interpolate_time_line_and_speed(self):
        gate = self.quarter.gates[0]
        a,b = (11,3,300,1),(9,5,340,2)
        self.assertEqual(gate.cross(a,b), Crossing(4,320,1.5))
        self.assertIsNone(gate.cross(b,a))
        self.assertIsNone(gate.cross((11,13,300,1),(9,13,340,2)))

    def test_tilted_clearance_bounds_the_authored_front_and_rear_tires(self):
        parts = run_path(str(Path(__file__).resolve().parents[1] / "Art/B74/wheels.py"))["_parts"]
        for front in (True,False):
            for lod in range(4):
                vertices = [p for _,points,_,_,_ in parts(front,lod) for p in points]
                for tilt in (radians(-10),radians(10)):
                    center = 4 + 32.5*cos(tilt)
                    lowest = min(center+z*cos(tilt)+y*sin(tilt) for _,y,z in vertices)
                    clearance = tire_clearance_mm(front,center,sin(tilt))
                    self.assertLessEqual(clearance,lowest+1e-9)
                    self.assertAlmostEqual(clearance,4-(12.5 if front else 18)*abs(sin(tilt)))
                    self.assertLess(clearance,3)

    def test_a_delayed_pose_only_confirms_its_own_physics_sample(self):
        aligner = PresentedSamples()
        a,b,c,d = [SimpleNamespace(time=t) for t in (.005,.01,.015,.02)]
        grounded,visible = (0,0,0,0),(4,0,0,0)
        self.assertEqual(list(aligner.collect([a,b],a.time,grounded)),[(a,grounded)])
        self.assertEqual(list(aligner.collect([c],b.time,visible)),[(b,visible)])
        self.assertEqual(list(aligner.collect([d],b.time,visible,finished=True)),[(c,None),(d,None)])

    def test_lift_onset_is_the_visible_frame_after_trace_loss(self):
        self.enter(self.quarter)
        for _ in range(20):
            self.sample(4,9,contacts=14,gap=2)
        self.assertFalse(self.quarter.lifted)
        self.sample(4,9,contacts=14,gap=4)
        lift, = self.quarter.lifts
        self.assertAlmostEqual(lift.trace_lost_s,.05)
        self.assertAlmostEqual(lift.visible_s,.25)
        self.assertEqual(lift.clearance_mm,4)

    def test_gaps_require_sustained_trace_loss_support_and_visible_clearance(self):
        self.enter(self.quarter)
        for contacts,gap,visible in ((0,5,5),(15,5,5),(14,5,2),(14,2,5)):
            for _ in range(5):
                self.sample(4,9,contacts=contacts,gap=gap,visible=visible)
            self.sample(4,9)
        for _ in range(3):
            self.sample(4,9,contacts=14,gap=4)
        self.assertFalse(self.quarter.lifts)
        self.sample(4,9,contacts=14,gap=4)
        self.assertTrue(self.quarter.lifted)
        for _ in range(4):
            self.sample(4,10)
        self.assertEqual(len(self.quarter.recoveries),1)
        self.assertFalse(self.quarter.lifted)
        self.sample(4,12)
        self.sample(4,18)
        self.sample(4,19,roll=92)
        self.assertFalse(self.quarter.rolled)
        for x,y in ((4,26),(4,32),(10,36),(12,30),(12,19)):
            self.sample(x,y,turn=self.hairpin)
        self.assertTrue(self.hairpin.complete)
        self.assertFalse(self.hairpin.lifts)
        self.assertFalse(self.quarter.same_line(self.hairpin))

    def test_matched_turns_require_actual_speed_and_the_same_exit(self):
        self.enter(self.quarter)
        self.sample(4,12)
        self.sample(4,18)
        for speed,offset,matched in ((302,0,True),(310,0,False),(300,1,False)):
            other = nor_cal()[0]
            self.enter(other,speed)
            self.sample(4+offset,12,turn=other)
            self.sample(4,18,turn=other)
            self.assertEqual(self.quarter.matched_pair(other),matched)

    def test_matching_gates_alone_cannot_hide_a_different_line(self):
        other = nor_cal()[0]
        for turn,offset in ((self.quarter,0),(other,2)):
            self.enter(turn)
            self.sample(4,12,turn=turn)
            self.sample(4+offset,14,turn=turn)
            self.sample(4,16,turn=turn)
            self.sample(4,18,turn=turn)
        self.assertEqual([c.line_ft for c in self.quarter.crossings], [c.line_ft for c in other.crossings])
        self.assertFalse(self.quarter.matched_pair(other))

    def test_line_stations_are_anchored_at_both_interpolated_gates(self):
        other = nor_cal()[0]
        # Both see the same four gates. Starting at the first sample beyond
        # the gate hides 0.13 ft of a 0.599 ft mismatch between the gates.
        for turn,first,early,late in ((self.quarter,10,[],[(5,7.7),(5,8)]),
                                      (other,9.87,[(7.87,4.4095),(7.74,4)],[])):
            for x,y in [(11,4),(first,4),(8,4),*early,(6,4),(5,7),(5,8),*late,(5,12),(5,17.1)]:
                self.sample(x,y,turn=turn)
            self.assertEqual(turn.path[0],(10,4))
            self.assertEqual(turn.path[-1],(5,17))
        self.assertEqual([c.line_ft for c in self.quarter.crossings], [c.line_ft for c in other.crossings])
        self.assertIn("line offset",self.quarter.pair_mismatch(other))

    def drive_turn(self, index, speed, roll):
        turn = nor_cal()[index]
        self.previous = None
        if index == 0:
            self.enter(turn,speed)
            x,y,end = 4,9,[(4,12),(4,18)]
        else:
            for x,y in ((4,26),(4,32),(10,36)):
                self.sample(x,y,turn=turn,speed=speed)
            x,y,end = 12,34,[(12,30),(12,19)]
        for _ in range(4):
            self.sample(x,y,turn=turn,speed=speed,contacts=14,gap=4)
        if roll:
            self.sample(x,y,turn=turn,speed=speed,contacts=14,gap=5,roll=95)
        else:
            for _ in range(4):
                self.sample(x,y,turn=turn,speed=speed)
            for x,y in end:
                self.sample(x,y,turn=turn,speed=speed)
        return turn

    def test_rolled_setups_compare_the_shared_approach_in_both_turns(self):
        for index in (0,1):
            clean = self.drive_turn(index,300,False)
            rolled = self.drive_turn(index,300,True)
            self.assertTrue(rolled.rolled)
            self.assertTrue(clean.matched_pair(rolled))
            self.assertTrue(rolled.matched_pair(clean))
            self.assertTrue(rolled.matched_pair(self.drive_turn(index,300,True)))
            self.assertIn("entry speeds",rolled.pair_mismatch(self.drive_turn(index,310,False)))
            rolled.path[1] = (0,0)
            self.assertIn("line offset",clean.pair_mismatch(rolled))

    def test_handling_requires_both_setups_and_both_turns(self):
        attempts = []
        for setup in ("stock","+1 mm"):
            for index in (0,1):
                attempts.append((setup,60,True,self.drive_turn(index,300,False)))
                attempts.append((setup,60,True,self.drive_turn(index,310,True)))
        matched,missing = handling_evidence(attempts[:-1])
        self.assertEqual(len(matched),3)
        self.assertEqual(missing,["+1 mm hairpin no flat roll"])
        self.assertTrue(handling_evidence(attempts[:2])[1])
        self.assertEqual(handling_evidence(attempts)[1],[])
        attempts[-1] = ("+1 mm",120,True,attempts[-1][-1])
        self.assertIn("FPS",handling_evidence(attempts)[1][0])

    def test_roll_must_follow_lift_on_the_same_faster_approach(self):
        self.enter(self.quarter)
        for _ in range(5):
            self.sample(4,9,contacts=14,gap=4)
        for _ in range(5):
            self.sample(4,10)
        self.sample(4,12)
        self.sample(4,18)
        for speed,contacts,matched in ((300,14,False),(310,15,False),(310,14,True)):
            other = nor_cal()[0]
            self.enter(other,speed)
            for _ in range(4):
                self.sample(4,9,turn=other,contacts=contacts,gap=4)
            self.sample(4,10,turn=other,contacts=contacts,gap=6,roll=95)
            self.assertEqual(self.quarter.faster_roll(other),matched)

    def test_roll_after_leaving_the_exit_is_not_a_traction_roll(self):
        self.enter(self.quarter)
        for _ in range(4):
            self.sample(4,9,contacts=14,gap=4)
        self.sample(8,10,contacts=14,gap=6,roll=95)
        self.assertTrue(self.quarter.left_exit)
        self.assertFalse(self.quarter.rolled)

    def test_roll_beyond_interpolated_exit_cannot_count(self):
        self.enter(self.quarter)
        for y in (9,10,12,16.9):
            self.sample(4,y,contacts=14,gap=4)
        self.assertTrue(self.quarter.lifted)
        self.sample(4,17.1,contacts=14,gap=6,roll=95)
        self.assertTrue(self.quarter.complete)
        self.assertFalse(self.quarter.rolled)


if __name__ == "__main__":
    unittest.main()
