"""Synthetic event checks. Run with python3 -B Tests/test_b74_corner_metrics.py."""
from types import SimpleNamespace
import unittest

from b74_corner_metrics import Crossing, nor_cal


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
        point = (x,y,speed,self.time)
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


if __name__ == "__main__":
    unittest.main()
