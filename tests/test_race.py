"""Level 3, race: drives in free roam on the real GPU (about 10 minutes, on demand).

A frame-capped gamescope window on the desktop, the owner's settings (maximum detail and
densities, display and HUD scaling), no police. Each class is one game start."""
import re
import unittest

from common import OWNER_INI, drive, fixlog, need_free_machine, run_dir


def result(line):
    """Numbers from the driver's RESULT line."""
    return {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", line)} | {"survived": "survived" in line}


class FreeRoam(unittest.TestCase):
    """Three minutes along the lanes with everything as shipped."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        cls.line = drive("test-race", OWNER_INI, 3)
        cls.log = fixlog("test-race")

    def test_survives_and_moves(self):
        r = result(self.line)
        self.assertTrue(r["survived"], self.line)
        self.assertGreater(r.get("driven", 0), 600, f"the car hardly moved: {self.line}")

    def test_no_exception(self):
        self.assertNotIn("EXCEPTION #", self.log)
        self.assertNotIn("biffed", self.log)
        self.assertNotIn("Returning a NULL", self.log)

    def test_frame_rate(self):
        fps = [float(x) for x in re.findall(r"perf: \d+ frames in [\d.]+ s = ([\d.]+) fps", self.log)]
        self.assertTrue(fps, "no perf lines")
        fps.sort()
        self.assertGreater(fps[len(fps) // 2], 50, f"median of the perf lines: {fps}")

    def test_heap_far_from_full(self):
        used = [float(x) for x in re.findall(r"heap=([\d.]+)/", (run_dir("test-race") / "soak.log").read_text())]
        self.assertTrue(used and max(used) < 128, used)


class TrafficRemoval(unittest.TestCase):
    """Research finding 43. The test switch puts every traffic car that is about to be
    taken off the map on to its next road, the state in which the game's own code looks up
    an intersection that does not exist. With the fix: no warning, no fault, no lost car."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        cls.line = drive("test-traffic", OWNER_INI + "[traffic]\nLogAll=1\nTestOnRoad=1\n", 3)
        cls.log = fixlog("test-traffic")

    def test_cars_were_removed_in_the_faulting_state(self):
        avoided = self.log.count("FAULT AVOIDED")
        if avoided == 0:
            self.skipTest("no car with a road number beyond the intersections was removed in this drive: nothing shown")

    def test_no_fault(self):
        self.assertNotIn("Returning a NULL Intersection", self.log)
        self.assertNotIn("EXCEPTION #", self.log)
        self.assertNotIn("biffed", self.log)
        self.assertNotIn("FAULT FOLLOWS", self.log)

    def test_survives(self):
        self.assertTrue(result(self.line)["survived"], self.line)


if __name__ == "__main__":
    unittest.main()
