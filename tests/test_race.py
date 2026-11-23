"""Level 3, race: drives in free roam on the real GPU (about 10 minutes, on demand).

A frame-capped gamescope window on the desktop, the owner's settings (maximum detail and
densities, display and HUD scaling), no police. Each class is one game start."""
import os
import shutil
import re
import subprocess
import threading
import unittest

from common import OWNER_INI, ROOT, drive, fixlog, need_free_machine, run_dir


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
        # (a drive that did not reach the state shows nothing: that is a failure, not a skip)
        self.assertGreater(self.log.count("FAULT AVOIDED"), 0, "no car with a road number beyond the intersections was removed in this drive: nothing shown")

    def test_no_fault(self):
        self.assertNotIn("Returning a NULL Intersection", self.log)
        self.assertNotIn("EXCEPTION #", self.log)
        self.assertNotIn("biffed", self.log)
        self.assertNotIn("FAULT FOLLOWS", self.log)

    def test_survives(self):
        self.assertTrue(result(self.line)["survived"], self.line)


class LaneChain(unittest.TestCase):
    """Research finding 56. The test switch cuts one lane's chain of cars short 20 s into
    the race: the state in which the game's vehicle update reads through a null pointer
    outside its own safety net and the game is gone. With the guard the lane is put right
    and the game goes on."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        cls.line = drive("test-lane", OWNER_INI + "[traffic]\nTestBreakLane=1\n", 1.5)
        cls.log = fixlog("test-lane")

    def test_a_chain_was_cut_and_put_right(self):
        self.assertIn("TEST AID: road", self.log)
        self.assertIn("LANE CHAIN SHORT", self.log)

    def test_no_fault(self):
        self.assertNotIn("EXCEPTION #", self.log)
        self.assertNotIn("biffed", self.log)

    def test_survives(self):
        self.assertTrue(result(self.line)["survived"], self.line)


class OwnRenderer(unittest.TestCase):
    """The experimental renderer (module vkr) on a rainy night, the condition with the most
    kinds of draws: two minutes along the lanes. Everything the game draws must be
    something the renderer reproduces; what it cannot is logged by the module. Module scene
    is on as well: nearly every draw must come with what it belongs to. About a minute
    into the drive the renderer is switched from the original look to its modern mode."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        switch = threading.Timer(110, lambda: (run_dir("test-vkr") / "game/mm2fix.modern").touch())   # counted from the game's start
        # late in the drive: the camera on the bumper, where the game does not draw the player's car
        bumper = threading.Timer(150, lambda: subprocess.run([str(ROOT / "scripts/ctl.sh"), "test-vkr", "key", "c"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
        switch.start()
        bumper.start()
        # the surface-detail maps as a player gets them: none of ours copied in, none kept from an earlier run,
        # so the DLL makes them from the game's archive (research 55)
        shutil.rmtree(run_dir("test-vkr") / "game/mm2fix-cache", ignore_errors=True)
        before = os.environ.get("MM2_MAPS")
        os.environ["MM2_MAPS"] = "off"
        try:
            cls.line = drive("test-vkr", OWNER_INI + "[vkr]\nEnabled=1\nVerify=120\n[scene]\nEnabled=1\n", 2, enter_env={"MM2_TIME": "2", "MM2_WEATHER": "3"})
        finally:
            switch.cancel()
            bumper.cancel()
            if before is None:
                del os.environ["MM2_MAPS"]
            else:
                os.environ["MM2_MAPS"] = before
        cls.log = fixlog("test-vkr")
        cls.stats = re.findall(r"vkr: (\d+) frames, (\d+) draws per frame.*?skipped draws (\d+).*?state mismatches (\d+), draws in a state not reproduced (\d+)", cls.log)

    def test_renderer_ran(self):
        self.assertIn("vkr: Vulkan on", self.log)
        self.assertGreaterEqual(len(self.stats), 6, "fewer than six statistics lines: the renderer was not drawing most of the time")
        self.assertTrue(all(int(s[1]) > 300 for s in self.stats), self.stats)

    def test_every_draw_reproduced(self):
        self.assertNotIn("STATE NOT REPRODUCED", self.log)
        self.assertNotIn("draw not handled", self.log)
        self.assertNotIn("texture format not handled", self.log)
        self.assertEqual([s for s in self.stats if int(s[2]) or int(s[4])], [], "skipped draws or draws in a state not reproduced")

    def test_state_followed(self):
        self.assertEqual([s for s in self.stats if int(s[3])], [], "remembered Direct3D state differs from the device's")

    def test_no_exception_and_survives(self):
        self.assertNotIn("EXCEPTION #", self.log)
        self.assertTrue(result(self.line)["survived"], self.line)

    def test_both_modes_drew(self):
        before, _, after = self.log.partition("vkr: modern mode")
        self.assertTrue(after, "the switch to the modern mode did not happen")
        cost = lambda text: [float(x) for x in re.findall(r"render ([\d.]+) ms per frame", text)]
        self.assertGreaterEqual(len(cost(before)), 2, "original look: fewer than two statistics lines")
        self.assertGreaterEqual(len(cost(after)), 2, "modern mode: fewer than two statistics lines")
        self.assertNotRegex(self.log, r"vkr: [^\n;]* failed: -?\d+", "a Vulkan call failed")
        self.assertLess(max(cost(after)), 8.0, f"modern mode: render cost per frame {cost(after)} (original look {cost(before)})")

    def test_lamps_light_the_night(self):
        # research 50: after the switch to the modern mode the street lamps seen so far are lights
        lit = [(int(a), int(b)) for a, b in re.findall(r"night lights on: (\d+) lamps known, (\d+) lit in the last frame", self.log)]
        self.assertTrue(lit, "no line about the night lights")
        self.assertGreater(max(n for n, _ in lit), 20, f"lamps known: {lit}")
        self.assertGreater(max(n for _, n in lit), 10, f"lamps lit: {lit}")

    def test_headlights(self):
        # research 50: beams of the cars in view, and of the player's own car when the game does not draw it
        heads = [(int(a), int(b)) for a, b in re.findall(r"(\d+) of them headlights \(.*?beams of cars not drawn (\d+)\)", self.log)]
        self.assertTrue(heads, "no line about headlights")
        self.assertGreater(max(n for n, _ in heads), 0, f"headlights: {heads}")
        self.assertGreater(max(n for _, n in heads), 0, f"no beam of a car that is not drawn (the bumper camera): {heads}")
        small = [int(n) for n in re.findall(r"signals and tail lights (\d+)", self.log)]
        self.assertTrue(small and max(small) > 0, f"signals and tail lights as lights: {small}")

    def test_surface_detail_maps(self):
        # research 53, 55: the DLL makes the maps from the game's archive, and textures that have one are drawn with it
        made = re.search(r"mapgen: (\d+) textures with a night twin, (\d+) maps made, (\d+) without glass, (\d+) skipped", self.log)
        self.assertTrue(made, "the DLL did not make the maps")
        self.assertGreater(int(made[2]), 300)
        self.assertLess(int(made[4]), 20)
        self.assertEqual(len(list((run_dir("test-vkr") / "game/mm2fix-cache/maps").glob("*.pam"))), int(made[2]))
        with_map = [int(n) for n in re.findall(r"surface detail on: (\d+) textures drawn with a map", self.log)]
        self.assertTrue(with_map and max(with_map) > 20, f"textures drawn with a map: {with_map}")

    def test_draws_are_told_apart(self):
        self.assertIn("scene: the game's drawing is followed", self.log)
        self.assertNotIn("NOT IN THE TABLE", self.log, "a class of moving objects the scene module does not know: a vehicle?")
        kinds = [[int(x) for x in re.findall(r"\d+", line)] for line in re.findall(r"vkr: draws per frame by kind: (.*)", self.log)]
        self.assertGreaterEqual(len(kinds), 6)
        for k in kinds:
            with self.subTest(kinds=k):
                self.assertLessEqual(k[0], 0.02 * sum(k), "draws of unknown kind")
                self.assertGreater(k[2], 100, "ground and buildings")
        self.assertTrue(any(k[4] > 0 for k in kinds), "no vehicle draws")
        self.assertTrue(any(k[8] > 0 for k in kinds), "none of the game's shadows")


class SunShadows(unittest.TestCase):
    """Research findings 47 to 49: the modern mode's sun shadows, ambient occlusion and
    reflections, on a clear noon (in rain there are no sun shadows; wet-road reflections
    run in OwnRenderer's rainy night). A minute and a half along the lanes with the
    shadow map and the passes after the scene drawn every frame."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        cls.line = drive("test-shadows", OWNER_INI + "[vkr]\nEnabled=1\nModern=1\n[scene]\nEnabled=1\n", 1.5)
        cls.log = fixlog("test-shadows")

    def test_shadows_were_drawn(self):
        drawn = re.findall(r"vkr: sun shadows drawn, view \d+ of \d+, (\d+) draws cast", self.log)
        self.assertGreaterEqual(len(drawn), 4, "fewer than four statistics lines with sun shadows drawn")
        cast = sorted(int(n) for n in drawn)   # one frame facing a wall has few; most have over a thousand
        self.assertTrue(cast[0] > 20 and cast[len(cast) // 2] > 300, f"draws that cast: {drawn}")
        self.assertIn("sun shadows drawn: weather 0", self.log)
        self.assertNotIn("sun shadows not drawn", self.log, "they stopped during the drive")

    def test_ambient_occlusion_was_drawn(self):
        self.assertGreaterEqual(self.log.count("ambient occlusion drawn"), 4)
        self.assertNotIn("ambient occlusion not drawn", self.log)
        self.assertNotIn("no ambient occlusion", self.log, "the device lacks what the pass needs")

    def test_reflections_were_drawn(self):
        self.assertGreaterEqual(self.log.count("reflections drawn"), 4)
        self.assertNotIn("reflections not drawn", self.log)

    def test_no_lamp_is_lit_by_day(self):
        # research 50: by day the game shows no lamp glows; a signal's amber (the lamps' texture) must not count
        lit = [int(n) for n in re.findall(r"night lights on: \d+ lamps known, (\d+) lit in the last frame", self.log)]
        self.assertTrue(lit, "no line about the night lights")
        self.assertEqual(max(lit), 0, f"lamps lit at noon: {lit}")

    def test_no_fault(self):
        self.assertNotIn("EXCEPTION #", self.log)
        self.assertNotIn("STATE NOT REPRODUCED", self.log)
        self.assertNotRegex(self.log, r"vkr: [^\n;]* failed: -?\d+", "a Vulkan call failed")
        self.assertTrue(result(self.line)["survived"], self.line)

    def test_cost(self):
        cost = [float(x) for x in re.findall(r"render ([\d.]+) ms per frame", self.log)]
        self.assertTrue(cost and max(cost) < 8.0, f"render cost per frame: {cost}")
        fps = sorted(float(x) for x in re.findall(r"perf: \d+ frames in [\d.]+ s = ([\d.]+) fps", self.log))
        self.assertTrue(fps and fps[len(fps) // 2] > 50, f"perf lines: {fps}")


class GameMemoryReads(unittest.TestCase):
    """Research finding 49: three times the game ended ("FindHeap") because our code
    followed a pointer of the game's into memory that could not be read: in the walk of
    the game's texture list (a lower-detail pointer of -1, memory freed since the last
    check, a pointer that was none at 0x0900020A). All such reads now go through a copy
    that fails instead of faulting. Here: the owner's scene (evening, rain), every
    texture's name asked from the game in every frame instead of once, the maps stepped
    through while driving, and the guarded read tried on addresses that cannot be read."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        tab = lambda: subprocess.run([str(ROOT / "scripts/ctl.sh"), "test-reads", "key", "Tab"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        presses = [threading.Timer(t, tab) for t in (80, 95, 110, 125, 140, 155)]   # counted from the game's start: small map, large map, none, and again
        for p in presses:
            p.start()
        try:
            cls.line = drive("test-reads", OWNER_INI + "[vkr]\nEnabled=1\nModern=1\nTestRename=1\n[scene]\nEnabled=1\nTestGuard=1\n", 2,
                             enter_env={"MM2_TIME": "1", "MM2_WEATHER": "3"})
        finally:
            for p in presses:
                p.cancel()
        cls.log = fixlog("test-reads")

    def test_unreadable_addresses_are_refused(self):
        self.assertIn("guarded read self-test: 5 of 5 unreadable addresses refused, a readable one read", self.log)

    def test_list_was_walked_all_the_time(self):
        walks = [(int(a), int(b)) for a, b in re.findall(r"texture list walked (\d+) times, (\d+) objects read", self.log)]
        self.assertTrue(walks, "no line about the texture list")
        self.assertGreater(walks[-1][0], 3000, f"walked in few frames only: {walks[-1]}")
        self.assertGreater(walks[-1][1], 100 * walks[-1][0], f"few objects per walk: {walks[-1]}")

    def test_names_were_found(self):
        named = [int(n) for n in re.findall(r"textures with the game's name (\d+)", self.log)]
        self.assertTrue(named and max(named) > 300, f"textures named: {named}")
        self.assertIn("vkr: water texture: ", self.log)

    def test_rooms_out_of_sight_were_drawn(self):
        self.assertRegex(self.log, r"scene: the city has \d+ rooms")
        drawn = [int(n) for n in re.findall(r"(\d+) more drawn once out of sight", self.log)]
        self.assertTrue(drawn and max(drawn) > 20, f"rooms drawn out of sight: {drawn}")

    def test_no_fault_and_survives(self):
        self.assertNotIn("EXCEPTION #", self.log)
        self.assertNotRegex(self.log, r"vkr: [^\n;]* failed: -?\d+", "a Vulkan call failed")
        self.assertTrue(result(self.line)["survived"], self.line)


if __name__ == "__main__":
    unittest.main()
