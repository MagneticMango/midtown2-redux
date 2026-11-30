"""Level 3, race: drives in free roam on the real GPU (about 10 minutes, on demand).

A frame-capped gamescope window on the desktop, the owner's settings (maximum detail and
densities, display and HUD scaling), no police. Each class is one game start."""
import math
import os
import shutil
import re
import subprocess
import sys
import threading
import time
import unittest

from common import key_colour_share, original_look_ini, OWNER_INI, ROOT, drive, fixlog, need_free_machine, run_dir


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
    and the game goes on. The diagnostic [traffic] CheckLanes runs along: it must report
    the cut with the lane's history, and nothing else (no false finding in a drive)."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        cls.line = drive("test-lane", OWNER_INI + "[traffic]\nTestBreakLane=1\nCheckLanes=1\n", 1.5)
        cls.log = fixlog("test-lane")

    def test_a_chain_was_cut_and_put_right(self):
        self.assertIn("TEST AID: road", self.log)
        self.assertIn("LANE CHAIN SHORT", self.log)

    def test_the_lane_check_saw_the_cut_and_nothing_else(self):
        """Research 56: the diagnostic follows every change of the lanes."""
        self.assertIn("lane check on", self.log)
        found = [l for l in self.log.splitlines() if "LANE CHECK " in l and "history" not in l]
        self.assertTrue(found and "the lane guard found the walk running off the chain" in found[0], f"the cut was not reported: {found[:2]}")
        self.assertEqual(len(found), 1, f"findings besides the cut: {found[1:3]}")
        self.assertIn("LANE CHECK history:", self.log)
        changes = [int(n) for n in re.findall(r"lane check: (\d+) changes followed", self.log)]
        self.assertTrue(changes and max(changes) > 500, f"few changes followed: {changes}")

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

    def test_texture_memory_stays_bounded(self):
        """Pieces of texture memory given back are used again (until research 63 none was)."""
        mem = [(int(a), int(b)) for a, b in re.findall(r"vkr: texture memory: \d+ blocks, (\d+) MB reserved, (\d+) MB in use", self.log)]
        self.assertGreaterEqual(len(mem), 3, "no texture memory lines")
        self.assertTrue(all(0 < use <= res for res, use in mem), mem)
        self.assertLessEqual(max(res for res, _ in mem), 192, mem)
        self.assertLessEqual(mem[-1][0] - mem[len(mem) // 2][0], 16, f"still growing in the second half of the drive: {mem}")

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


class ShippedDefaults(unittest.TestCase):
    """The kit's other settings file, mm2fix-original.ini: our renderer in the game's original
    look, the modern look and every part of it off (until 2026-11-24 this was what a player
    got as installed, hence the class's name). Nothing of the modern look runs and module
    scene does not have blocks out of sight drawn. Then, as a player would in the menu,
    the modern look and every part of it are switched on one after another, from "off at
    the start": each must come on. (The first version of this test switched on shadows
    alone and missed that window glass and pavement joints never came on.)"""

    PARTS = ("shadows", "ao", "reflections", "lights", "detail", "ground")   # the switch files of scripts/ctl.sh

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ini = original_look_ini()
        game = run_dir("test-shipped") / "game"
        (game / "mm2fix-graphics.ini").unlink(missing_ok=True)   # a player's first start: nothing saved
        shutil.rmtree(game / "mm2fix-cache", ignore_errors=True)  # and no maps made yet
        before = os.environ.get("MM2_MAPS")
        os.environ["MM2_MAPS"] = "off"                           # none of ours copied in: the DLL makes them
        timers = [threading.Timer(95, lambda: (game / "mm2fix.modern").touch())]
        timers += [threading.Timer(100 + 4 * i, lambda p=p: (game / f"mm2fix.{p}").touch()) for i, p in enumerate(cls.PARTS)]
        for x in timers:
            x.start()
        try:
            cls.line = drive("test-shipped", ini, 2)
        finally:
            for x in timers:
                x.cancel()
            if before is None:
                del os.environ["MM2_MAPS"]
            else:
                os.environ["MM2_MAPS"] = before
        cls.log = fixlog("test-shipped")
        cut = cls.log.find("vkr: modern mode")
        cls.before, cls.after = (cls.log[:cut], cls.log[cut:]) if cut >= 0 else (cls.log, "")

    def test_our_renderer_draws_the_original_look(self):
        frames = [int(n) for n in re.findall(r"vkr: (\d+) frames, \d+ draws per frame", self.before)]
        self.assertTrue(len(frames) >= 3 and min(frames[1:]) > 300, f"frames per statistics line: {frames}")
        for word in ("sun shadows drawn,", "ambient occlusion drawn", "reflections drawn", "surface-detail maps made", "ground map for"):
            self.assertNotIn(word, self.before, "a part of the modern look ran with the shipped settings")
        self.assertNotIn("scene: blocks out of sight are drawn", self.before, "the survey ran although nothing needs it")
        self.assertNotIn("STATE NOT REPRODUCED", self.log)

    def test_every_part_comes_on_when_switched_on(self):
        self.assertTrue(self.after, "the modern mode was not switched on")
        for word in ("sun shadows drawn,", "scene: blocks out of sight are drawn", "ambient occlusion drawn", "reflections drawn",
                     "vkr: night lights on", "vkr: surface detail on", "surface-detail maps made from the game's textures"):
            with self.subTest(part=word):
                self.assertIn(word, self.after)
        with self.subTest(part="window glass"):
            drawn = [int(n) for n in re.findall(r"surface detail on: (\d+) textures drawn with a map", self.after)]
            self.assertTrue(drawn and max(drawn) > 20, f"textures drawn with a map after the switch: {drawn}")
        with self.subTest(part="pavement joints"):
            self.assertRegex(self.after, r"ground map for \w+ \(\d+x\d+\): joints")

    def test_no_fault_and_frame_rate(self):
        self.assertNotIn("EXCEPTION #", self.log)
        self.assertNotRegex(self.log, r"vkr: [^\n;]* failed: -?\d+")
        self.assertTrue(result(self.line)["survived"], self.line)
        fps = sorted(float(x) for x in re.findall(r"perf: \d+ frames in [\d.]+ s = ([\d.]+) fps", self.log))
        self.assertTrue(fps and fps[len(fps) // 2] > 50, f"perf lines: {fps}")


class PadDrive(unittest.TestCase):
    """A game pad, as a player has it: the shipped settings (the pad module selects the
    Joystick controller type itself), a virtual Xbox pad plugged in, and the car driven
    through the pad's stick and triggers alone. Until research 63 the pad had no test.
    The virtual pad is visible to the whole system while the class runs."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        fifo = ROOT / "work/vpad-test.fifo"
        fifo.unlink(missing_ok=True)
        os.mkfifo(fifo)
        serve = subprocess.Popen(["uv", "run", "--no-project", str(ROOT / "scripts/vpad.py"), "serve", str(fifo)], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
        try:
            time.sleep(2)
            if serve.poll() is not None:
                raise AssertionError(f"NOT RUN: the virtual pad could not be made: {serve.stderr.read()[-300:]}")
            (run_dir("test-pad") / "game/mm2fix-graphics.ini").unlink(missing_ok=True)
            cls.line = drive("test-pad", (ROOT / "packaging/mm2fix.ini").read_text(), 1, soak_args=("--pad", str(fifo)))
        finally:
            if serve.poll() is None:
                with open(fifo, "w") as f:
                    f.write("quit\n")
                try:
                    serve.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    serve.kill()
            if serve.stderr:
                serve.stderr.close()
            fifo.unlink(missing_ok=True)
        cls.log = fixlog("test-pad")

    def test_the_pad_was_found_and_used(self):
        self.assertRegex(self.log, r"pad: \d XInput pad\(s\) connected")
        self.assertIn("a pad's state takes its place while one is connected", self.log)
        self.assertNotIn("a wheel", self.log)

    def test_the_car_drove(self):
        r = result(self.line)
        self.assertTrue(r["survived"], self.line)
        self.assertGreater(r.get("driven", 0), 150, f"the car hardly moved with the pad: {self.line}")
        self.assertNotIn("EXCEPTION #", self.log)


class NoVulkan(unittest.TestCase):
    """The shipped settings switch our renderer on for every player. On a machine without
    Vulkan the game's own picture must stay (the kit's readme says so). Here: a race with
    no Vulkan driver to be found by the game. (First a smoke test at the menu: there the
    renderer only sometimes tried to start, so the test passed or failed by timing.)"""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        status = run_dir("test-novulkan") / "game/mm2fix.status"

        def script(name):
            time.sleep(8)
            a = int(status.read_text().split()[1])
            time.sleep(5)
            return a, int(status.read_text().split()[1])

        ini = (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0")
        cls.frames = drive("test-novulkan", ini, 0.4, script=script, game_env={"MM2_NO_VULKAN": "1"})
        cls.log = fixlog("test-novulkan")

    def test_the_game_draws_by_itself(self):
        self.assertIn("module vkr: on", self.log)
        self.assertNotIn("vkr: Vulkan on", self.log, "a Vulkan driver was found after all: the test shows nothing")
        self.assertIn("vkr: renderer not available, the game draws by itself", self.log)
        self.assertNotIn("EXCEPTION #", self.log)
        self.assertGreater(self.frames[1], self.frames[0] + 100, "the frame counter stopped")


class DisplayAndHud(unittest.TestCase):
    """What every player gets and no test looked at until research 64: the full window (module
    display), the enlarged HUD (module hud) and a race picture that is ours, not the key
    colour. The shipped settings, with the HUD's copies of one frame listed in the log."""
    NAME = "test-display"
    EXTRA = ""       # more lines for [display]
    VKR_EXTRA = ""   # more lines for [vkr]
    SIZE = "1280x960"

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        game = run_dir(cls.NAME) / "game"

        def ctl(*args):
            subprocess.run([str(ROOT / "scripts/ctl.sh"), cls.NAME, *args], capture_output=True, env=dict(os.environ, MM2_SCALE="2"))

        def script(name):
            time.sleep(6)
            (game / "mm2fix.hudlog").touch(); time.sleep(2)
            ctl("shot", "race")
            a = int((game / "mm2fix.status").read_text().split()[1]); time.sleep(5)
            b = int((game / "mm2fix.status").read_text().split()[1])
            # the pause menu, its Options, there Control Options: a screen whose pieces lie all over the picture
            cls.cut = len(fixlog(name))
            ctl("down", "Escape"); time.sleep(0.15); ctl("up", "Escape"); time.sleep(2)
            ctl("click", "320", "163"); time.sleep(2)
            ctl("click", "320", "207"); time.sleep(2)
            (game / "mm2fix.hudlog").touch(); time.sleep(2)
            ctl("shot", "controls")
            return a, b

        ini = (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0")
        ini = ini.replace("[hud]\n", "[hud]\nLog=1\n", 1).replace("[display]\n", "[display]\n" + cls.EXTRA, 1).replace("[vkr]\n", "[vkr]\n" + cls.VKR_EXTRA, 1)
        (run_dir(cls.NAME) / "race.png").unlink(missing_ok=True)
        cls.frames = drive(cls.NAME, ini, 0.5, script=script)
        cls.log = fixlog(cls.NAME)
        cls.shot = run_dir(cls.NAME) / "race.png"

    def test_the_window_is_filled_and_the_race_has_its_size(self):
        self.assertIn("display: window set to borderless 1280x960", self.log)
        self.assertRegex(self.log, rf"display: race asked for \d+x\d+, rendering at {self.SIZE}")
        self.assertNotIn("display: unexpected code", self.log)

    def test_the_hud_is_enlarged(self):
        pieces = re.findall(r"hud: BltFast (\d+)x(\d+) at (\d+),(\d+) flags=\w+ on (\d+)x(\d+)", self.log)
        self.assertGreaterEqual(len(pieces), 3, "the HUD's copies were not seen (module hud's hook)")
        self.assertEqual({(p[4], p[5]) for p in pieces}, {tuple(self.SIZE.split("x"))}, "the HUD is drawn onto a frame of another size")

    def test_menus_over_the_race_are_left_as_they_are(self):
        """While driving the HUD's pieces are enlarged; on the pause menu's controls screen
        nothing is (reported by the owner at 2560x1440: the option screens garbled)."""
        driving = re.findall(r"hud: BltFast [^\n]*: (enlarged|left as it is)", self.log[:self.cut])
        menu = re.findall(r"hud: BltFast (\d+)x\d+ [^\n]*: (enlarged|left as it is)", self.log[self.cut:])
        if self.SIZE.split("x")[1] > "480" and int(self.SIZE.split("x")[1]) * 0.6 > 480:
            self.assertIn("enlarged", driving, "no piece of the HUD was enlarged while driving")
        self.assertGreaterEqual(len([w for w, _ in menu if int(w) >= int(self.SIZE.split("x")[0]) // 4]), 6, f"the controls screen was not reached: {menu[:8]}")
        self.assertEqual([w for w, what in menu if what == "enlarged"], [], "pieces of a menu over the race were enlarged")

    def test_the_picture_is_ours(self):
        self.assertTrue(self.shot.exists(), "no screenshot")
        size = subprocess.run(["magick", "identify", "-format", "%wx%h", str(self.shot)], capture_output=True, text=True).stdout
        self.assertEqual(size, "1280x960")
        self.assertLess(key_colour_share(self.shot), 0.01, "the key colour shows: our picture does not cover the game's surface")
        self.assertRegex(self.log, r"vkr: \d+ frames, \d+ draws per frame")
        self.assertGreater(self.frames[1], self.frames[0] + 150, "the frame counter stopped")
        self.assertNotIn("EXCEPTION #", self.log)
        self.assertNotRegex(self.log, r"vkr: [^\n;]* failed: -?\d+")


class SetResolution(DisplayAndHud):
    """The same with a race resolution set below the window's size ([display] Width, Height;
    research 62): the picture is worked out at that size and stretched over the window."""
    NAME = "test-setres"
    EXTRA = "Width=800\nHeight=600\n"
    SIZE = "800x600"

    def test_the_picture_is_worked_out_at_the_set_size(self):
        self.assertIn("the picture is worked out at 800x600 and stretched", self.log)


class GameSettingResolution(DisplayAndHud):
    """[display] Width=-1 (the F9 menu's "game setting", research 106): the race at the size the
    game's own options ask for, 640x480 in the test profile. Until research 106 our renderer took
    a picture 640 wide for a menu and stayed off, the F9 menu with it; module display now says
    when a race is on."""
    NAME = "test-res-game"
    EXTRA = "Width=-1\nHeight=-1\n"
    SIZE = "640x480"

    def test_our_renderer_draws_the_race(self):
        self.assertIn("display: race asked for 640x480, rendering at 640x480", self.log)
        self.assertIn("the picture is worked out at 640x480 and stretched", self.log)


class AboveWindowResolution(DisplayAndHud):
    """A race resolution larger than the window (research 106: the menu's 4K on a smaller
    screen): drawn at that size and made smaller into the window."""
    NAME = "test-res-above"
    EXTRA = "Width=1920\nHeight=1440\n"
    SIZE = "1920x1440"

    def test_the_picture_is_made_smaller(self):
        self.assertIn("the picture is worked out at 1920x1440 and made smaller into the window", self.log)


class ResolutionMenu(unittest.TestCase):
    """The F9 menu's race resolution (research 106), changed in one game: the first race at the
    screen's size (1280x960), the menu's line lowered to 1280x720 with the mouse, Quit to Race
    Menu, the second race at 1280x720 with black bars above and below (the picture keeps its
    shape); there a click on the edge smoothing line through the bars lands on it (the
    mouse is mapped round the bars) and is saved at once."""

    NAME = "test-res-menu"

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        game = run_dir(cls.NAME) / "game"
        (game / "mm2fix-graphics.ini").unlink(missing_ok=True)

        def ctl(*a, scale=None):
            subprocess.run([str(ROOT / "scripts/ctl.sh"), cls.NAME, *a], capture_output=True, env=dict(os.environ, **({"MM2_SCALE": scale} if scale else {})))

        def tap(k):
            ctl("down", k); time.sleep(0.15); ctl("up", k); time.sleep(0.5)

        def loops():
            return fixlog(cls.NAME).count("Just before GameLoop")

        def wait_loops(n, timeout=120):
            t = time.time()
            while loops() < n and time.time() - t < timeout:
                time.sleep(1)
            if loops() < n:
                raise AssertionError(f"the game did not reach its loop {n} times (only {loops()})")

        def script(name):
            time.sleep(6)
            # the panel at 960 lines: scale 2, lines 20 pixels from y 60, x from 24
            tap("F9"); time.sleep(1)
            ctl("click", "124", str(60 + menu_row("Width") * 20 + 7)); time.sleep(1)   # chooses the line (left on SCREEN, the last choice: no change)
            for _ in range(4):   # left: one choice down each, from SCREEN to 1280X720
                tap("Left")
            ctl("shot", "menu1")
            tap("F9")
            n = loops()
            ctl("key", "Escape"); time.sleep(2)
            ctl("click", "640", "422")                 # the pause menu (window coordinates): Quit to Race Menu
            wait_loops(n + 1); time.sleep(4)
            ctl("click", "525", "447", scale="2")      # Select Vehicle
            time.sleep(6)
            ctl("click", "525", "447", scale="2")      # Go Drive
            wait_loops(n + 2); time.sleep(8)
            ctl("shot", "race2")
            # the panel at 720 lines: scale 1, lines 10 pixels from y 30, x from 12; in the window
            # 120 pixels lower (the bar above)
            cls.cut = len(fixlog(name))
            tap("F9"); time.sleep(1)
            ctl("click", "72", str(120 + 30 + menu_row("Msaa") * 10 + 4)); time.sleep(1)
            ctl("shot", "menu2")
            tap("F9"); time.sleep(2)

        drive(cls.NAME, shipped_ini(), 5, script=script)
        cls.log = fixlog(cls.NAME)
        cls.dir = run_dir(cls.NAME)

    def test_the_line_lowers_the_size_for_the_next_race(self):
        self.assertIn("display: races at 1280x720 from the next race on", self.log)
        races = re.findall(r"display: race asked for \d+x\d+, rendering at (\d+x\d+)", self.log)
        self.assertEqual(races[:2], ["1280x960", "1280x720"], races)
        self.assertIn("the picture is worked out at 1280x720 and stretched", self.log)

    def test_bars_above_and_below(self):
        shot = self.dir / "race2.png"
        self.assertTrue(shot.exists(), "no screenshot of the second race")
        top, bottom, middle = crop_mean(shot, "1280x110+0+5"), crop_mean(shot, "1280x110+0+845"), crop_mean(shot, "1280x600+0+180")
        print(f"\nsecond race: bar above {top:.4f}, below {bottom:.4f}, picture {middle:.4f}")
        self.assertLess(top, 0.02, "the band above the 1280x720 picture is not black")
        self.assertLess(bottom, 0.02, "the band below the 1280x720 picture is not black")
        self.assertGreater(middle, 0.08, "the picture between the bars is dark")

    def test_the_menu_says_what_applies_later(self):
        """The owner, 2026-11-29: a changed setting that applies only after a restart or at the
        next race must say so in the menu. In orange, above the bottom line."""
        before, after = self.log[:self.cut], self.log[self.cut:]
        self.assertIn("vkr: menu: notice: the race resolution changes at the next race", before)
        self.assertIn("vkr: menu: notice: restart the game for edge smoothing or filtering", after)
        for shot in ("menu1", "menu2"):
            png = self.dir / f"{shot}.png"
            share = float(subprocess.run(["magick", str(png), "-fuzz", "10%", "-fill", "black", "+opaque", "#FF9628", "-colorspace", "gray",
                                          "-format", "%[fx:mean]", "info:"], capture_output=True, text=True).stdout or 0)
            print(f"\n{shot}: orange share {share:.5f}")
            self.assertGreater(share, 0.0003, f"{shot}: no notice in orange in the menu")

    def test_a_click_through_the_bars_lands_on_its_line(self):
        after = self.log[self.cut:]
        self.assertIn("vkr: menu: Msaa set to 4X", after, "the click on the edge smoothing line did not raise it")
        self.assertIn("vkr: menu: Msaa saved at once", after)
        self.assertRegex((self.dir / "game/mm2fix-graphics.ini").read_text(), r"(?m)^Msaa=4$")
        self.assertNotIn("EXCEPTION #", self.log)


class CopyToWindow(DisplayAndHud):
    """[vkr] CopyToWindow=1: at the window's full size the finished picture is copied into the
    window's image, as it is with a set resolution, instead of being drawn into it. For the
    owner's Nvidia machine, where the kit showed nothing but the key colour at 2560x1440 and
    a picture with a resolution set (research 64). The modern look, as on that machine."""
    NAME = "test-copy"
    VKR_EXTRA = "CopyToWindow=1\n"

    def test_the_picture_is_copied(self):
        self.assertIn("the picture is worked out at 1280x960 and copied into the window's image", self.log)
        self.assertNotIn("vkr: window image:", self.log, "a call for the window's images did not succeed")


class Mirror(unittest.TestCase):
    """The rear mirror (Backspace held) is a second view drawn before the road view. Reported
    by the owner 2026-11-24: with the mirror on, the fog distance of our picture changed.
    A view's fog was taken at the view's first draw, which is drawn before the game sets
    that view's fog: the road view got the mirror's. Here: the road view's fog range with
    the mirror held is the one it has without."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()

        def ctl(*args):
            subprocess.run([str(ROOT / "scripts/ctl.sh"), "test-mirror", *args], capture_output=True)

        def script(name):
            ctl("warp", "66.5", "0.5", "85", "40"); time.sleep(14)   # one statistics line at least without the mirror
            cls.cut = len(fixlog(name))
            ctl("down", "BackSpace"); time.sleep(24); ctl("up", "BackSpace")
            return ""

        ini = (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0") + "\n[warp]\nEnabled=1\n"
        drive("test-mirror", ini, 1, script=script)
        cls.log = fixlog("test-mirror")

    @staticmethod
    def road_views(text):
        """(number of views, fog range of the largest view) per statistics line."""
        out = []
        for line in re.findall(r"vkr: views of the last frame: ([^\n]*)", text):
            views = re.findall(r"\d+: (\d+)% x (\d+)% of the picture, fog (-?\d+) to (-?\d+)", line)
            if views:
                big = max(views, key=lambda v: int(v[0]) * int(v[1]))
                out.append((len(views), (int(big[2]), int(big[3]))))
        return out

    def test_the_road_view_keeps_its_fog_with_the_mirror_on(self):
        before, during = self.road_views(self.log[:self.cut]), self.road_views(self.log[self.cut:])
        self.assertTrue(before, "no statistics line before the mirror")
        mirrored = [fog for n, fog in during if n > before[-1][0]]
        self.assertTrue(mirrored, f"the mirror did not add a view: {before} then {during}")
        self.assertEqual(set(mirrored), {before[-1][1]}, f"the road view's fog without the mirror {before[-1][1]}, with it {mirrored}")
        self.assertNotIn("EXCEPTION #", self.log)


class DetailDistance(unittest.TestCase):
    """Module lod: the distances at which the game changes an object's version are multiplied
    ([lod] Scale, 300 percent as shipped). The game sets them when a race starts; the
    module's line says what they were and what they are."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ini = (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0")
        cls.line = drive("test-lod", ini, 1)
        cls.log = fixlog("test-lod")

    def test_the_distances_are_scaled(self):
        self.assertIn("module lod: on", self.log)
        m = re.findall(r"lod: the game set its object detail: full detail to (\d+) m \(the game: (\d+)\), medium to (\d+) \((\d+)\), low to (\d+) \((\d+)\), nothing beyond (\d+) \((\d+)\)", self.log)
        self.assertTrue(m, "the game did not set its object detail, or the module did not see it")
        got = [int(x) for x in m[-1]]
        self.assertIn(tuple(got[1::2]), {(20, 70, 150, 200), (30, 90, 175, 250), (40, 100, 200, 300), (70, 130, 200, 300)}, "the game's own distances are not one of its four sets")
        self.assertEqual(got[0::2], [3 * x for x in got[1::2]])

    def test_the_drive_survives(self):
        self.assertTrue(result(self.line)["survived"], self.line)
        self.assertNotIn("EXCEPTION #", self.log)
        fps = sorted(float(x) for x in re.findall(r"perf: \d+ frames in [\d.]+ s = ([\d.]+) fps", self.log))
        self.assertTrue(fps and fps[len(fps) // 2] > 50, f"perf lines: {fps}")


class CarHalves(unittest.TestCase):
    """The two halves of a car are lit alike (research 69). The game draws the VW New Beetle's
    right half with the alpha test on; our lamps lit such pieces from both sides, and at the
    evening start in San Francisco, with cars' beams ahead, the right half of its back came
    out 1.4 times as bright as the left (the game's own picture: 1.05)."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ini = (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0")

        def script(name):
            time.sleep(1.5)   # before the bus arrives (8 s)
            subprocess.run([str(ROOT / "scripts/ctl.sh"), name, "shot", "halves"], capture_output=True)
            time.sleep(25)    # one statistics line

        drive("test-halves", ini, 1, script=script, enter_env={"MM2_VEHICLE": "-7", "MM2_TIME": "1"})
        cls.log = fixlog("test-halves")

    def test_both_halves_alike(self):
        shot = run_dir("test-halves") / "halves.png"
        self.assertTrue(shot.exists(), "no screenshot")
        mean = [float(subprocess.run(["magick", str(shot), "-crop", box, "+repage", "-colorspace", "Gray", "-format", "%[fx:mean]", "info:"], capture_output=True, text=True).stdout or 0)
                for box in ("120x70+500+755", "120x70+660+755")]   # the back of the car left and right of its middle (1280x960)
        self.assertGreater(min(mean), 0.3, f"the car is not where the picture is measured: {mean}")
        self.assertLess(max(mean) / min(mean), 1.2, f"left and right half of the car's back: {mean}")
        self.assertIn("vkr: night lights on", self.log)
        heads = [int(x) for x in re.findall(r"(\d+) of them headlights", self.log)]
        self.assertTrue(heads and max(heads) > 0, f"no beams in the picture: the test would pass without the fix ({heads})")


class SirenLights(unittest.TestCase):
    """The lamps of a police car's light bar are lights (research 68): by day, in the police
    Mustang with its siren on (Enter), the renderer counts them, and it is still day for it
    (their glows have the headlights' texture, and the headlights that flash with them say nothing about the hour)."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ini = (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0")

        def script(name):
            ctl = str(ROOT / "scripts/ctl.sh")
            time.sleep(3)
            subprocess.run([ctl, name, "down", "Return"]); time.sleep(0.3); subprocess.run([ctl, name, "up", "Return"])
            time.sleep(40)

        drive("test-siren", ini, 1, script=script, enter_env={"MM2_VEHICLE": "-2"})
        cls.log = fixlog("test-siren")

    def test_the_lamps_are_lights(self):
        n = [int(x) for x in re.findall(r"lamps of police light bars lit at once, at most (\d+)", self.log)]
        self.assertTrue(n and max(n) >= 2, f"lamps of the light bar counted as lights: {n}")

    def test_the_headlights_strobe(self):
        """The beam of a car with its siren on follows the game's strobing headlight glows
        (research 70): such beams are counted, and a full flash is among them."""
        m = [(int(a), float(b)) for a, b in re.findall(r"strobing police beams (\d+) \(strongest flash ([\d.]+)\)", self.log)]
        self.assertTrue(m and max(n for n, _ in m) > 0, f"no strobing beam counted: {m}")
        self.assertGreater(max(f for _, f in m), 0.8, f"no full flash seen: {m}")

    def test_it_stays_day(self):
        """With its siren the game also flashes the car's own headlights: one car with headlight
        glows, and that must not make it night for the renderer (signals and tail lights
        throw light only at night, the bar's lamps always)."""
        heads = [int(x) for x in re.findall(r"cars with headlight glows (\d+)", self.log)]
        self.assertTrue(heads, "no line about the night lights")
        self.assertLessEqual(max(heads), 1, f"more than the police car's own headlights: {heads}")
        small = [(int(a), int(b)) for a, b in re.findall(r"signals and tail lights (\d+); lamps of police light bars lit at once, at most (\d+)", self.log)]
        self.assertTrue(all(a <= b for a, b in small), f"small lights beyond the bar's lamps by day (small lights now, the bar's lamps at most): {small}")
        self.assertNotIn("EXCEPTION #", self.log)


class SirenBehind(unittest.TestCase):
    """A light bar that is not drawn still throws its light (research 72): the game draws
    nothing behind the camera, so a police car there gave no light unless the mirror was
    up. Here the player's own police car seen from its bumper (the game does not draw it
    then, nor its bar's glows), siren on, at night: the bar's lamps are read from the game
    and made lights, and its headlights strobe (research 78). Run once more with
    [vkr] SirenBehind=0: no lamps, and a steady beam."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ini = (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0")

        def script(name):
            ctl = [str(ROOT / "scripts/ctl.sh"), name]
            subprocess.run(ctl + ["down", "Up"]); time.sleep(4); subprocess.run(ctl + ["up", "Up"])   # away from the start, where a bus arrives
            subprocess.run(ctl + ["down", "space"]); time.sleep(3); subprocess.run(ctl + ["up", "space"])
            subprocess.run(ctl + ["key", "c"], capture_output=True); time.sleep(1)                     # the bumper camera
            subprocess.run(ctl + ["down", "Return"]); time.sleep(0.3); subprocess.run(ctl + ["up", "Return"])   # the siren
            time.sleep(4)
            subprocess.run(ctl + ["shot", "bumper"], capture_output=True)
            time.sleep(28)

        cls.logs = {}
        for which, text in (("on", ini), ("off", ini.replace("SirenBehind=1", "SirenBehind=0"))):
            drive("test-sirenbehind", text, 1, script=script, enter_env={"MM2_VEHICLE": "-2", "MM2_TIME": "2"})
            cls.logs[which] = fixlog("test-sirenbehind")

    @staticmethod
    def lamps(log):
        return [int(n) for n in re.findall(r"lamps of light bars of cars not drawn (\d+)", log)]

    def test_the_bar_of_a_car_not_drawn_gives_light(self):
        n = self.lamps(self.logs["on"])
        self.assertTrue(n and max(n) > 0, f"no lamp of a bar that is not drawn made a light: {n}")
        self.assertNotIn("EXCEPTION #", self.logs["on"])

    def test_switched_off_there_is_none(self):
        n = self.lamps(self.logs["off"])
        self.assertTrue(n, "no line about the night lights")
        self.assertEqual(max(n), 0, f"lamps though switched off: {n}")

    @staticmethod
    def strobes(log):
        return [(int(n), float(t)) for n, t in re.findall(r"police cars not drawn: beams strobing with the siren (\d+) \(research 79\); the game's frame time as last read ([0-9.]+) s", log)]

    def test_the_headlights_of_a_car_not_drawn_strobe(self):
        """Research 78: its two headlamps turned by the game's rule (one turn in nine frames),
        not a steady beam; the frame time read from the game is about a sixtieth of a second."""
        rows = self.strobes(self.logs["on"])
        self.assertTrue(rows, "no line about police cars not drawn")
        self.assertTrue(max(n for n, _ in rows) > 0, f"no strobing beam for the police car not drawn: {rows}")
        self.assertTrue(any(0.008 < t < 0.034 for _, t in rows), f"the frame time read is not a frame's: {rows}")

    def test_switched_off_its_beam_is_steady(self):
        rows = self.strobes(self.logs["off"])
        self.assertTrue(rows, "no line about police cars not drawn")
        self.assertEqual(max(n for n, _ in rows), 0, f"strobing though switched off: {rows}")


class TrafficBehind(unittest.TestCase):
    """Traffic that is not drawn still throws its light (research 78): the game draws nothing
    behind the camera, so the cars there had no beams and no tail lights. Now the traffic
    cars on the map are read from the game (its list of free cars left out) and those not
    drawn get both. At night in free roam, a short drive and a stop among the traffic: beams
    are made for cars not drawn, no look at the list is refused; with [vkr] TrafficBehind=0
    none."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ini = (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0")

        def script(name):
            ctl = [str(ROOT / "scripts/ctl.sh"), name]
            subprocess.run(ctl + ["down", "Up"]); time.sleep(4); subprocess.run(ctl + ["up", "Up"])   # away from the start, where a bus arrives
            subprocess.run(ctl + ["down", "space"]); time.sleep(3); subprocess.run(ctl + ["up", "space"])
            time.sleep(30)

        cls.logs = {}
        for which, text in (("on", ini), ("off", ini.replace("TrafficBehind=1", "TrafficBehind=0"))):
            drive("test-trafficbehind", text, 1, script=script, enter_env={"MM2_TIME": "2"})
            cls.logs[which] = fixlog("test-trafficbehind")

    @staticmethod
    def lines(log):
        return re.findall(r"traffic not drawn (on|off): cars on the map, at most (\d+); not drawn though in view [^,]*, at most \d+; beams made for those out of view, at most (\d+); tail lights, at most (\d+); looks refused [^)]*\) (\d+)", log)

    def test_traffic_not_drawn_gives_light(self):
        rows = self.lines(self.logs["on"])
        self.assertTrue(rows, "no line about traffic not drawn")
        self.assertTrue(max(int(r[1]) for r in rows) > 0, f"no traffic car read from the game: {rows}")
        self.assertTrue(max(int(r[2]) for r in rows) > 0, f"no beam made for a traffic car not drawn: {rows}")
        self.assertEqual(int(rows[-1][4]), 0, f"looks at the list of free cars refused: {rows[-1]}")
        self.assertNotIn("EXCEPTION #", self.logs["on"])

    def test_switched_off_there_is_none(self):
        rows = self.lines(self.logs["off"])
        self.assertTrue(rows, "no line about traffic not drawn")
        self.assertTrue(all(r[0] == "off" and r[1] == r[2] == r[3] == "0" for r in rows), f"traffic read or lit though switched off: {rows}")


class RaceWithOpponents(unittest.TestCase):
    """A race with opponents costs no more than its picture (research 73). The HUD's pieces
    (a race has about twenty: place, checkpoints, the numbers over the opponents) were each
    enlarged by a stretching copy of DirectDraw's, which under Wine cost 15 ms per frame at
    2560x1440 and about 4 ms at the size of this test. Now they are enlarged in our own
    picture of the 2D layer. Here: a checkpoint race, standing at the start among the
    opponents; with [vkr] HudPieces=0 (the old way) the game's drawing phase takes clearly longer."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ini = (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0")
        cls.logs = {}
        for which, text in (("ours", ini), ("stretched", ini.replace("[vkr]\n", "[vkr]\nHudPieces=0\n", 1))):
            drive("test-opponents", text, 0.5, stay=True, enter_env={"MM2_RACE": "checkpoint"})
            cls.logs[which] = fixlog("test-opponents")

    @staticmethod
    def scene_ms(log):
        v = sorted(float(x) for x in re.findall(r"perf: \d+ frames in [\d.]+ s = [\d.]+ fps;[^\n]*\(scene avg ([\d.]+) max", log.split("Just before GameLoop")[-1])[1:])
        return v[len(v) // 2] if v else None

    def test_it_is_a_race_with_opponents(self):
        self.assertIn("LoadCSV: Waypoint", self.logs["ours"], "no race with checkpoints was loaded")
        pieces = [float(x) for x in re.findall(r"pieces of the HUD enlarged in our own picture of the 2D layer: ([\d.]+) per frame", self.logs["ours"])]
        self.assertTrue(pieces and max(pieces) >= 10, f"HUD pieces per frame enlarged by us: {pieces}")
        self.assertNotIn("EXCEPTION #", self.logs["ours"])

    def test_the_hud_no_longer_costs_milliseconds(self):
        ours, stretched = self.scene_ms(self.logs["ours"]), self.scene_ms(self.logs["stretched"])
        self.assertIsNotNone(ours, "no perf line in the race"); self.assertIsNotNone(stretched, "no perf line in the race (old way)")
        self.assertLess(ours, 5.0, f"the game's drawing phase: {ours} ms per frame (the old way: {stretched})")
        self.assertGreater(stretched, ours + 1.5, f"the old way is no slower ({stretched} against {ours} ms): the test does not show what it is for")
        none = [float(x) for x in re.findall(r"pieces of the HUD enlarged in our own picture of the 2D layer: ([\d.]+) per frame", self.logs["stretched"])]
        # research 77: a draw's values are not sent again when they repeat the draw before's
        skipped = [int(x) for x in re.findall(r"blocks not sent again \(the same as the one before\): shadow \d+, probe \d+, main (\d+)", self.logs["ours"])]
        self.assertTrue(skipped and max(skipped) > 0, f"blocks not sent again in the main pass: {skipped}")
        self.assertEqual(max(none or [0]), 0, "pieces enlarged by us although switched off")


class TexturesRefused(unittest.TestCase):
    """A texture the renderer cannot make is drawn white, and is tried again only once a
    second (research 74). Before, it was tried again at every use, every frame: with the
    city's 64x64 textures refused on purpose ([vkr] TestRefuse=1) the frame rate fell to
    half (the owner's report from the Nvidia machine: streets and trees white, the frame
    rate "SUPER low"). [vkr] TestRetryEveryUse=1 is the old way, to show the difference."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ini = (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0")
        cls.logs = {}
        for which, extra in (("paced", "TestRefuse=1\n"), ("every use", "TestRefuse=1\nTestRetryEveryUse=1\n")):
            drive("test-refused", ini.replace("[vkr]\n", "[vkr]\n" + extra, 1), 0.5, stay=True)
            cls.logs[which] = fixlog("test-refused")

    @staticmethod
    def fps(log):
        v = sorted(float(x) for x in re.findall(r"perf: \d+ frames in [\d.]+ s = ([\d.]+) fps", log.split("Just before GameLoop")[-1])[1:])
        return v[len(v) // 2] if v else None

    def test_refusals_are_told(self):
        log = self.logs["paced"]
        self.assertIn("refused on purpose (TestRefuse)", log)
        self.assertRegex(log, r"vkr: TEXTURES REFUSED by the renderer since the last line: [1-9]")
        self.assertLessEqual(log.count("vkr: could not create a texture"), 20, "the log is flooded")
        self.assertNotIn("EXCEPTION #", log)

    def test_the_frame_rate_holds(self):
        paced, every = self.fps(self.logs["paced"]), self.fps(self.logs["every use"])
        self.assertIsNotNone(paced); self.assertIsNotNone(every)
        self.assertGreater(paced, 50, f"frames per second with textures refused: {paced} (old way {every})")
        self.assertLess(every, paced - 10, f"the old way is not slower ({every} against {paced}): the test does not show what it is for")


def menu_table():
    """The F9 menu's lines in order (vkr_settings.inc): (kind, key or None)."""
    text = (ROOT / "src/modules/vkr_settings.inc").read_text()
    start = text.index("g_menu[]")
    return re.findall(r'\{ "[^"]*", MENU_(\w+), [^,]+, (?:"(\w+)"|NULL)', text[start:text.index("};", start)])


def menu_row(key):
    """The row of a line with this key in its column of the panel (the first column's heading
    line is row 0; vkr_menu.c place())."""
    row = 0
    for kind, k in menu_table():
        if kind == "COLUMN":
            row = 0
        if k == key:
            return row
        row += 1
    raise AssertionError(f"no menu line {key}")


def downs_to(key):
    """How many presses of Down take the menu from its first line to the line with this key."""
    lines = [k for kind, k in menu_table() if kind not in ("HEADING", "COLUMN")]
    return lines.index(key)


def downs_to_save():
    """How many presses of Down take the menu from its first line to its save line (vkr_settings.inc:
    Down goes through the table in order, over headings and the column break). Until research 88 the
    test pressed Down 30 times for "the last line", which since the second column (research 86)
    went past the save line."""
    text = (ROOT / "src/modules/vkr_settings.inc").read_text()
    start = text.index("g_menu[]")
    kinds = re.findall(r'\{ "[^"]*", MENU_(\w+),', text[start:text.index("};", start)])
    lines = [k for k in kinds if k not in ("HEADING", "COLUMN")]
    return lines.index("SAVE")


class MenuKeys(unittest.TestCase):
    """The settings menu (F9) is worked with the arrow keys, which also drive the car. While
    the menu is open its keys must not reach the game: until research 64 the car drove off
    (and steered) while the player went through the menu. The same key press with the menu
    shut is the control. Also here, because it needs the menu worked by hand: a changed
    setting saved with Enter lands in mm2fix-graphics.ini."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        game = run_dir("test-menukeys") / "game"
        (game / "mm2fix-graphics.ini").unlink(missing_ok=True)

        def ctl(*args):
            subprocess.run([str(ROOT / "scripts/ctl.sh"), "test-menukeys", *args], capture_output=True)

        def place():
            return [float(x) for x in (game / "mm2fix.status").read_text().split()[2:5]]

        def tap(*keys):   # as a finger does it: down for a moment (an instant tap can fall between two looks of the menu)
            for k in keys:
                ctl("down", k); time.sleep(0.12); ctl("up", k); time.sleep(0.12)

        def hold_up():
            a = place()
            ctl("down", "Up"); time.sleep(3); ctl("up", "Up"); time.sleep(1.5)
            b = place()
            return sum((x - y) ** 2 for x, y in zip(a, b)) ** 0.5

        def script(name):
            ctl("warp", "66.5", "0.5", "85", "40"); time.sleep(5)   # the quay: nobody runs into the car there
            tap("F9"); time.sleep(1)
            cls.moved_open = hold_up()
            ctl("shot", "menu")                              # (a picture of the open menu, to look at)
            tap("Right"); time.sleep(0.5)                    # the line the menu opens on: switched on
            tap(*["Down"] * downs_to_save(), "Return"); time.sleep(1)   # down to the line that saves (the last of the first column)
            cls.saved = (game / "mm2fix-graphics.ini").read_text() if (game / "mm2fix-graphics.ini").exists() else ""
            tap("F9"); time.sleep(1)
            cls.moved_shut = hold_up()
            tap("space")
            return ""

        ini = (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0") + "\n[warp]\nEnabled=1\n"
        if os.environ.get("MM2_TEST_MENU_KEYS_OFF"):   # to see this test fail: the fix switched off
            ini = ini.replace("[vkr]\n", "[vkr]\nMenuTakesKeys=0\n", 1)
        drive("test-menukeys", ini, 1, script=script)
        cls.log = fixlog("test-menukeys")

    def test_the_menu_opened_and_shut(self):
        self.assertIn("vkr: menu opened", self.log)
        self.assertIn("vkr: menu closed", self.log)

    def test_with_the_menu_shut_the_key_drives(self):
        self.assertGreater(self.moved_shut, 3.0, "the control failed: Up for 3 s with the menu shut did not move the car")

    def test_with_the_menu_open_the_car_stays(self):
        self.assertLess(self.moved_open, 0.5, f"the car moved {self.moved_open:.1f} m while the menu was open and Up was held")

    def test_enter_saves_what_was_changed(self):
        self.assertIn("vkr: menu: settings saved as the default", self.log)
        self.assertRegex(self.saved, r"(?m)^Modern=\d")
        self.assertNotIn("EXCEPTION #", self.log)


class Validation(unittest.TestCase):
    """Our renderer under the Vulkan validation layer, every effect of the modern mode on,
    at night in rain (lamps, headlights, wet roads, rain rings). How we work, rule 5: a
    shader or renderer change is not done before this is clean. Only the game runs under
    the layer, not gamescope around it. The layer also reports two functions our renderer
    never calls (vkMapMemory2KHR and vkFlushMappedMemoryRanges: something beneath us in the
    game's process makes them, Wine's own Vulkan use by all appearance, not established);
    those are left out, and the static level checks that we really do not call them."""

    NOT_OUR_CALLS = ("vkMapMemory2KHR", "vkFlushMappedMemoryRanges")

    ON_PURPOSE = "VUID-VkWriteDescriptorSet-descriptorCount-arraylength"
    ITS_COMPANION = "VUID-vkUpdateDescriptorSets-pDescriptorWrites-06493"   # the same call, reported a second way
    NAME = "test-validation"
    ENTER = {"MM2_TIME": "2", "MM2_WEATHER": "3"}   # night and rain: lights and wet roads too
    RAN = "reflections drawn"                       # the log line that shows the route under test ran

    @staticmethod
    def ini():
        # what a player gets as installed: the modern look with every part on
        return (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0").replace("[vkr]\n", "[vkr]\nTestInvalid=1\n", 1)

    @classmethod
    def script(cls):
        """What to do once the race is on (None: drive along the lanes)."""
        return None

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        if not os.environ.get("MM2_VK_LAYERS"):
            raise AssertionError("NOT RUN: MM2_VK_LAYERS is not set (run inside `nix develop`)")
        cls.out = run_dir(cls.NAME) / "validation.log"
        cls.out.parent.mkdir(parents=True, exist_ok=True)
        cls.out.unlink(missing_ok=True)
        cls.line = drive(cls.NAME, cls.ini(), 1, enter_env=cls.ENTER, game_env={"MM2_VALIDATE": str(cls.out)}, script=cls.script())
        cls.log = fixlog(cls.NAME)
        cls.text = cls.out.read_text(errors="replace") if cls.out.exists() else None

    def test_the_layer_was_loaded(self):
        """One invalid call is made on purpose ([vkr] TestInvalid=1): the layer must report it.
        An empty file would otherwise read as "clean" when the layer was never loaded."""
        self.assertIsNotNone(self.text, "the validation layer wrote no file: it was not loaded")
        self.assertIn("one invalid call made on purpose", self.log)
        self.assertIn(self.ON_PURPOSE, self.text, "the layer did not report the invalid call made on purpose: it does not listen to the game")
        self.assertGreaterEqual(self.log.count(self.RAN), 2, "the route under test did not run")

    def test_no_message_about_our_renderer(self):
        self.assertIsNotNone(self.text)
        kinds = {}
        for block in re.split(r"(?=Validation (?:Error|Warning|Performance Warning):)", self.text):
            m = re.search(r"\[ ([\w-]+) \]", block)
            if m and m[1] not in (self.ON_PURPOSE, self.ITS_COMPANION) and not any(w in block for w in self.NOT_OUR_CALLS):
                kinds.setdefault(m[1], " ".join(block.split())[:500])
        self.assertEqual(kinds, {}, f"{len(kinds)} kinds of validation messages")

    def test_survives(self):
        self.assertTrue(result(self.line)["survived"], self.line)
        self.assertNotIn("EXCEPTION #", self.log)


def enhanced_keys():
    """The settings of the F9 menu's Enhanced options column (vkr_settings.inc: the lines after its MENU_COLUMN)."""
    text = (ROOT / "src/modules/vkr_settings.inc").read_text()
    after = text[text.index(', MENU_COLUMN,'):]
    return re.findall(r'\{ "[^"]+", MENU_(SWITCH|PERCENT|CM), &\w+, "(\w+)"', after[:after.index("};")])


def enhanced_all_on(ini):
    """The ini with every enhanced option switched on (its switches; values as shipped)."""
    on = "".join(f"{key}=1\n" for kind, key in enhanced_keys() if kind == "SWITCH")
    return ini.replace("[vkr]\n", "[vkr]\n" + on, 1)


class WaterColour(unittest.TestCase):
    """The bay's water in the modern look keeps the game's teal (the owner, 2026-11-29: ours was
    far bluer; research 107): at the water view, frozen, the water near the car is at least as
    bright in green as the game's own water colour (our reflections off: the texture as the
    game draws it), and not burnt out. Before: green 76 against 85, blue-dominated."""

    NAME = "test-water"
    BOX = "560x150+20+420"   # the water between the quay and the far shore, left of the car

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        game = run_dir(cls.NAME) / "game"

        def ctl(*a):
            subprocess.run([str(ROOT / "scripts/ctl.sh"), cls.NAME, *a], capture_output=True)

        def script(name):
            time.sleep(6)
            ctl("warp", "66.5", "0.5", "85", "220"); time.sleep(6)   # the water view (CLAUDE.md): the car turned from the start's heading
            ctl("freeze"); time.sleep(2)
            cls.status = (game / "mm2fix.status").read_text().split()
            ctl("shot", "water"); ctl("reflections"); time.sleep(1.5); ctl("shot", "plain"); ctl("reflections"); time.sleep(1)
            ctl("freeze")

        ini = shipped_ini() + "\n[warp]\nEnabled=1\n"
        drive(cls.NAME, ini, 1, script=script, enter_env={"MM2_TRAFFIC": "0"})
        cls.dir = run_dir(cls.NAME)

    def rgb(self, shot):
        out = subprocess.run(["magick", str(self.dir / f"{shot}.png"), "-crop", self.BOX, "+repage", "-format",
                              "%[fx:mean.r*255] %[fx:mean.g*255] %[fx:mean.b*255]", "info:"], capture_output=True, text=True).stdout
        return [float(x) for x in out.split()]

    def test_the_water_keeps_the_games_teal(self):
        dx, dz = float(self.status[7]), float(self.status[8])
        self.assertTrue(dx > 0.5 and dz > 0.6, f"the camera does not look over the bay: {dx} {dz}")
        ours, plain = self.rgb("water"), self.rgb("plain")
        print(f"\nwater near the car: ours {ours}, the game's colour {plain}")
        self.assertGreaterEqual(ours[1], plain[1] * 0.97, "our water is darker in green than the game's: the sky's blue decides its colour")
        self.assertLess(ours[1], plain[1] * 1.4, "our water is burnt out")
        self.assertGreater(ours[1] / ours[2], 0.74, "our water is blue, not teal")


class FrameLimit(unittest.TestCase):
    """The F9 menu's frame rate limit ([display] MaxFps, at once): in a race lowered with the
    keys from the screen's refresh rate to 30, then raised back to it. Never to unlimited
    (CLAUDE.md: an uncapped run is said first)."""

    NAME = "test-framelimit"
    FPS = re.compile(r"perf: \d+ frames in [\d.]+ s = ([\d.]+) fps")

    @classmethod
    def setUpClass(cls):
        need_free_machine()

        def ctl(*a):
            subprocess.run([str(ROOT / "scripts/ctl.sh"), cls.NAME, *a], capture_output=True)

        def tap(k, n=1):
            for _ in range(n):
                ctl("down", k); time.sleep(0.15); ctl("up", k); time.sleep(0.4)

        def fps_since(cut, wait=24):
            time.sleep(wait)
            return [float(x) for x in cls.FPS.findall(fixlog(cls.NAME)[cut:])][1:]   # (the first may span the change)

        def script(name):
            time.sleep(4)
            cut = len(fixlog(name)); cls.before = fps_since(cut)
            tap("F9"); tap("Down", downs_to("MaxFps")); tap("Left", 6); tap("F9")   # SCREEN, 144, 120, 100, 80, 60, 30
            cut = len(fixlog(name)); cls.at30 = fps_since(cut)
            tap("F9"); tap("Right", 6); tap("F9")   # back to SCREEN (one more would be unlimited; the menu keeps its chosen line)
            cut = len(fixlog(name)); cls.after = fps_since(cut)

        drive(cls.NAME, shipped_ini(), 3, script=script)
        cls.log = fixlog(cls.NAME)

    def test_the_limit_follows_the_menu(self):
        print(f"\nframe rate: screen {self.before}, at 30 {self.at30}, screen again {self.after}")
        self.assertIn("vkr: menu: MaxFps set to 30 FPS", self.log)
        self.assertIn("display: frame limit 30 fps", self.log)
        self.assertTrue(self.before and self.at30 and self.after, "no statistics lines")
        self.assertTrue(all(27 <= f <= 31 for f in self.at30), f"at 30: {self.at30}")
        self.assertGreater(min(self.before), 45)
        self.assertGreater(min(self.after), 45, "the limit did not go back to the screen's rate")
        self.assertNotIn("display: frame limit 0 fps", self.log, "the test went to unlimited")
        self.assertNotRegex(self.log, r"vkr: menu: (?!MaxFps)\w+ set to", "a line other than the frame limit changed")


class ValidationBars(Validation):
    """The validation layer with a race resolution of another shape than the window (research
    106): the window's image cleared to black for the bars, then the picture copied in."""
    NAME = "test-validation-bars"

    @staticmethod
    def ini():
        return Validation.ini().replace("[display]\n", "[display]\nWidth=1280\nHeight=720\n", 1)

    def test_the_copy_with_bars_ran(self):
        self.assertIn("the picture is worked out at 1280x720 and stretched", self.log)


class ValidationEnhanced(Validation):
    """The same with every enhanced option on (research 86 on): their passes after the scene
    are under the layer too."""
    NAME = "test-validation-enh"
    RAN = "temporal smoothing 1, motion blur 1, bloom 1, automatic exposure 1"

    @staticmethod
    def ini():
        return enhanced_all_on(Validation.ini())


class ValidationEnhancedEach(Validation):
    """The layer with the enhanced options switched on one at a time, then all of them
    together (research 87): the states between all off and all on are where a picture that
    a shader names but no pass of the frame wrote shows up (ValidationEnhanced sees only all
    on). Standing at the race start at night in rain (not at the Golden Gate mark: the jump
    there with module warp draws an image before it was written, with or without these
    options, research 87); each option on for 4 s."""
    NAME = "test-validation-each"
    RAN = "(modern mode only)"                      # the toggles' log lines
    TOGGLES = ("taa", "motionblur", "bloom", "exposure", "sky", "fog", "volumetric", "flare", "materials")

    @classmethod
    def script(cls):
        def run(name):
            ctl = lambda *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), name, *a], capture_output=True)
            time.sleep(4)
            for t in cls.TOGGLES:
                ctl(t); time.sleep(4); ctl(t); time.sleep(1)
            for t in cls.TOGGLES:
                ctl(t)
            time.sleep(15)
            return "scripted"
        return run

    def test_each_was_switched(self):
        for what in ("temporal smoothing", "motion blur", "bloom", "automatic exposure", "sky", "fog", "volumetric light", "lens flare", "materials"):
            self.assertIn(f"vkr: {what} on (modern mode only)", self.log)
            self.assertIn(f"vkr: {what} off (modern mode only)", self.log)
        self.assertIn("motion blur 1, bloom 1, automatic exposure 1", self.log)

    def test_survives(self):
        self.assertNotIn("EXCEPTION #", self.log)
        self.assertNotRegex(self.log, r"vkr: [^\n;]* failed: -?\d+", "a Vulkan call failed")


class TemporalSmoothing(unittest.TestCase):
    """Temporal smoothing ([vkr] Taa, an enhanced option, research 86) at the Golden Gate
    mark, paused, switched on and off in the same scene: the picture changes at its edges by
    more than the paused scene changes by itself, and otherwise stays the same (no
    darkening, no smear: few pixels apart)."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ini = (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0").replace("\nTaa=0\n", "\nTaa=1\n") + "\n[warp]\nEnabled=1\n"
        ctl = lambda name, *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), name, *a], capture_output=True)

        def script(name):
            ctl(name, "warp", *GGB_WARP); time.sleep(8)
            ctl(name, "key", "Escape"); time.sleep(3)
            ctl(name, "shot", "on1"); time.sleep(1); ctl(name, "shot", "on2")
            time.sleep(12)
            ctl(name, "taa"); time.sleep(2); ctl(name, "shot", "off1"); time.sleep(1); ctl(name, "shot", "off2")
            time.sleep(12)

        drive("test-taa", ini, 1, script=script)
        cls.log = fixlog("test-taa")
        cls.dir = run_dir("test-taa")

    def test_it_changes_the_edges(self):
        """The smoothed picture differs from the plain one by more than the paused scene by itself
        does (both ways round): the history is really mixed in. (Whether it is steadier cannot be
        told from a paused scene: the shifted samples keep a few edge pixels moving, research 86.)"""
        noise = max(pixels_apart(self.dir / "on1.png", self.dir / "on2.png"), pixels_apart(self.dir / "off1.png", self.dir / "off2.png"))
        apart = pixels_apart(self.dir / "on1.png", self.dir / "off1.png")
        self.assertGreater(apart, 1.5 * noise, f"with and without smoothing {apart} pixels apart; the scene by itself {noise}")

    def test_otherwise_the_same(self):
        apart = pixels_apart(self.dir / "on1.png", self.dir / "off1.png")
        self.assertLess(apart, 0.015 * 1280 * 960, f"with and without smoothing: {apart} pixels apart")

    def test_it_ran(self):
        self.assertIn("enhanced passes drawn in the last frame: motion vectors 1, temporal smoothing 1", self.log)
        self.assertIn("vkr: temporal smoothing off", self.log)
        self.assertNotIn("EXCEPTION #", self.log)


class ValidationOriginalLook(Validation):
    """The same for the original look (mm2fix-original.ini), which is drawn straight into the
    window's image. Until research 64 only the modern look had been under the layer."""
    NAME = "test-validation-orig"
    ENTER = None
    RAN = "ambient occlusion not drawn"

    @staticmethod
    def ini():
        return original_look_ini().replace("[vkr]\n", "[vkr]\nTestInvalid=1\n", 1)


class RendererFailures(unittest.TestCase):
    """Review, research 63: a frame of our renderer that failed after it had begun (no room
    for its vertices, the submit refused) left its fence unsignalled, and the next frame in
    that slot waited for it for ever: the game stood still. The test switch makes every
    200th frame fail, in turn at both places; the game must go on drawing."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        cls.line = drive("test-vkfail", OWNER_INI + "[vkr]\nEnabled=1\nModern=1\nTestFail=200\n[scene]\nEnabled=1\n", 1)
        cls.log = fixlog("test-vkfail")

    def test_both_failures_happened(self):
        self.assertGreaterEqual(self.log.count("no room for the vertices, on purpose"), 3)
        self.assertGreaterEqual(self.log.count("submit refused, on purpose"), 3)

    def test_the_game_went_on(self):
        frames = [int(n) for n in re.findall(r"vkr: TEST: frame (\d+)", self.log)]
        self.assertGreater(max(frames, default=0), 2000, f"the renderer stopped at frame {max(frames, default=0)}")
        self.assertTrue(result(self.line)["survived"], self.line)
        self.assertNotIn("EXCEPTION #", self.log)
        self.assertNotIn("hangwatch: thread", self.log.split("vkr: TEST: frame")[-1], "the game stood still after a failed frame")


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


def music_profile():
    """work/profiles/music-on: cruise-max with Options > Audio > Music ticked. The game keeps
    its audio switches in one word at offset 0x14 of players/player0.cfg (research 81):
    bit 4 Music, bit 0x800 Ambience."""
    src, dst = ROOT / "work/profiles/cruise-max", ROOT / "work/profiles/music-on"
    shutil.rmtree(dst, ignore_errors=True)
    shutil.copytree(src, dst)
    cfg = dst / "players/player0.cfg"
    data = bytearray(cfg.read_bytes())
    flags = int.from_bytes(data[0x14:0x18], "little")
    if flags & 0xFFFFF000 or not flags & 0x800:
        raise AssertionError(f"offset 0x14 of player0.cfg does not hold the audio switches: {flags:#x}")
    data[0x14:0x18] = (flags | 4).to_bytes(4, "little")
    cfg.write_bytes(data)
    return "music-on"


class MusicOn(unittest.TestCase):
    """Music ticked in Options > Audio and the launcher's -nomusic off ([wine] NoMusic=0):
    the race crashed at load (0x5179B1), playing a band of the music that had not loaded
    (research 81). [music] TestBandFails=1 makes that band fail on any system, so the test
    does not rest on what Wine does; module music's guard skips it. Then a start with the
    DirectMusic performance made to fail ([music] TestNoPerformance=1, research 35's
    experiment, which also crashed)."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        profile = music_profile()
        ini = (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0").replace("NoMusic=1", "NoMusic=0")
        cls.logs = {}
        for which, switch in (("band", "TestBandFails=1"), ("performance", "TestNoPerformance=1")):
            name = f"test-music-{which}"
            try:
                drive(name, ini.replace("[music]\n", f"[music]\n{switch}\n"), 0.3, stay=True, profile=profile)
                cls.logs[which] = fixlog(name)
            except AssertionError as e:   # the race was not reached: keep the log for the test to show
                cls.logs[which] = fixlog(name) + f"\nRACE NOT REACHED: {e}"

    def check_loaded(self, log):
        self.assertIn("module music: on", log)
        self.assertNotIn("RACE NOT REACHED", log)
        self.assertNotIn("EXCEPTION #", log)

    def test_a_band_that_did_not_load_is_not_played(self):
        log = self.logs["band"]
        self.assertIn("music: test: band loads made to fail", log)
        self.assertIn("music: a band that did not load was not played", log)
        self.check_loaded(log)

    def test_without_a_performance_nothing_is_played(self):
        log = self.logs["performance"]
        self.assertIn("music: test: the DirectMusic performance made to fail", log)
        self.assertIn("music: no DirectMusic performance: ", log)
        self.check_loaded(log)


# The Golden Gate mark (research 82): the car's warp and the costliest view known
GGB_WARP = ("-1748.1", "25.3", "-756.5", "222")


def pixels_apart(a, b):
    """How many pixels of two pictures differ by more than 2 % (ImageMagick's count)."""
    r = subprocess.run(["magick", "compare", "-metric", "AE", "-fuzz", "2%", str(a), str(b), "null:"], capture_output=True, text=True)
    return float((r.stderr or r.stdout).split()[0])


class CityJoined(unittest.TestCase):
    """The city's pieces drawn in groups of one state each (research 83; on by default, no
    menu line, [vkr] BatchCity=0 for the old way): at the Golden Gate mark, paused, the
    picture with the draws joined and drawn one by one differs no more than two pictures
    of the same paused scene do (water, grass and wind keep moving), the main pass draws
    the city in far fewer calls, and it takes less of the processor's time."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ini = (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0") + "\n[warp]\nEnabled=1\n"
        ctl = lambda name, *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), name, *a], capture_output=True)

        def script(name):
            ctl(name, "warp", *GGB_WARP); time.sleep(8)
            ctl(name, "key", "Escape"); time.sleep(3)
            ctl(name, "shot", "on1"); time.sleep(1); ctl(name, "shot", "on2")
            time.sleep(21)                                   # two statistics lines joined
            ctl(name, "batch"); time.sleep(2); ctl(name, "shot", "off")
            time.sleep(21)                                   # two one by one
            ctl(name, "batch"); time.sleep(2); ctl(name, "shot", "on3")

        drive("test-joined", ini, 1, script=script)
        cls.log = fixlog("test-joined")
        cls.dir = run_dir("test-joined")

    def test_the_picture_is_the_same(self):
        for shot in ("on1", "on2", "off", "on3"):
            self.assertTrue((self.dir / f"{shot}.png").exists(), f"no picture {shot}")
        noise = max(pixels_apart(self.dir / "on1.png", self.dir / "on2.png"), pixels_apart(self.dir / "on2.png", self.dir / "on3.png"))
        apart = max(pixels_apart(self.dir / "on2.png", self.dir / "off.png"), pixels_apart(self.dir / "off.png", self.dir / "on3.png"))
        self.assertLess(apart, 2 * noise + 0.001 * 1280 * 960, f"joined against one by one: {apart} pixels; the paused scene by itself: {noise}")

    def test_fewer_calls_and_less_time(self):
        self.assertIn("vkr: the city's draws one by one", self.log)
        joined = [(int(a), int(b)) for a, b in re.findall(r"city draws joined per frame: main pass (\d+) in (\d+) calls", self.log)]
        self.assertTrue(joined and max(j for j, _ in joined) > 3000, f"the city was not joined at the mark: {joined}")
        self.assertTrue(all(c * 5 < j for j, c in joined if j > 3000), f"draws and calls: {joined}")
        # the main pass's time in the lines while joined, then while one by one (paused: the same scene)
        lines = re.findall(r"(renderer time per frame.*?main pass ([\d.]+) \((\d+) draws\)|the city's draws (?:one by one|joined))", self.log)
        mains, state, by = [], "joined", {"joined": [], "apart": []}
        for whole, ms, _ in lines:
            if whole.startswith("the city's draws"):
                state = "apart" if whole.endswith("one by one") else "joined"
            else:
                by[state].append(float(ms))
        self.assertTrue(by["joined"] and by["apart"], f"timing lines: {by}")
        self.assertLess(min(by["joined"][-2:]), min(by["apart"][-2:]), f"main pass ms: {by}")
        self.assertNotIn("EXCEPTION #", self.log)


class MotionVectors(unittest.TestCase):
    """Motion vectors (research 84; worked out only while an enhanced option needs them, here
    by the test view [vkr] MotionShow=1: red across, green up and down, magenta not known):
    standing at the Golden Gate mark the city does not move on the picture; driving on,
    the ground near the camera does, most at the bottom of the picture."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ini = (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0").replace("[vkr]\n", "[vkr]\nMotionShow=1\n", 1) + "\n[warp]\nEnabled=1\n"
        ctl = lambda name, *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), name, *a], capture_output=True)

        def script(name):
            ctl(name, "warp", *GGB_WARP); time.sleep(8)
            ctl(name, "shot", "still")
            ctl(name, "down", "Up"); time.sleep(2.5); ctl(name, "shot", "driving"); ctl(name, "up", "Up")
            time.sleep(20)

        drive("test-motion", ini, 1, script=script)
        cls.log = fixlog("test-motion")
        cls.dir = run_dir("test-motion")

    def mean(self, shot, box, channel):
        r = subprocess.run(["magick", str(self.dir / f"{shot}.png"), "-crop", box, "+repage", "-format", f"%[fx:mean.{channel}]", "info:"], capture_output=True, text=True)
        return float(r.stdout or "nan")

    def test_standing_the_city_is_still(self):
        self.assertLess(self.mean("still", "1280x700+0+0", "g"), 0.01, "green (up and down) while standing")
        self.assertLess(self.mean("still", "1280x700+0+0", "r"), 0.02, "red (across) while standing")
        self.assertLess(self.mean("still", "1280x700+0+0", "b"), 0.2, "magenta: motion not known")

    def test_driving_the_ground_moves(self):
        self.assertGreater(self.mean("driving", "1280x150+0+620", "g"), 0.15, "the ground at the bottom while driving")
        self.assertGreater(self.mean("driving", "1280x150+0+620", "g"), 3 * self.mean("driving", "1280x200+0+0", "g"), "more motion near than far")

    def test_logged(self):
        moved = [int(x) for x in re.findall(r"motion vectors: (\d+) draws per frame moved", self.log)]
        self.assertTrue(moved and max(moved) > 0, f"no draw moved: {moved}")
        self.assertNotIn("EXCEPTION #", self.log)


def brightest_change(a, b, box):
    """How much lighter the brightest tenth of a part of picture a is than picture b there, in
    grey levels (0 to 255): a thin line drawn over a box (the lens flare's ring) shows in it
    where the box's mean would hide it."""
    grey = lambda png: subprocess.run(["magick", str(png), "-crop", box, "+repage", "-colorspace", "gray", "-depth", "8", "gray:-"], capture_output=True).stdout
    d = sorted(x - y for x, y in zip(grey(a), grey(b)))
    return float(d[int(0.9 * (len(d) - 1))]) if d else float("nan")


def crop_mean(png, box):
    """The mean grey (0 to 1) of a part of a picture, box as ImageMagick's WxH+X+Y."""
    r = subprocess.run(["magick", str(png), "-crop", box, "+repage", "-colorspace", "gray", "-format", "%[fx:mean]", "info:"], capture_output=True, text=True)
    return float(r.stdout or "nan")


def mean_diff(a, b, box):
    """The mean difference in grey (0 to 1) between the same part of two pictures."""
    r = subprocess.run(["magick", str(a), str(b), "-crop", box, "+repage", "-compose", "difference", "-composite", "-colorspace", "gray",
                        "-format", "%[fx:mean]", "info:"], capture_output=True, text=True)
    return float(r.stdout or "nan")


def detail(png, box):
    """The fine detail in a part of a picture: the mean difference between it and itself
    blurred by about a pixel and a half (0 to 1)."""
    r = subprocess.run(["magick", str(png), "-crop", box, "+repage", "-colorspace", "gray", "(", "+clone", "-blur", "0x1.5", ")",
                        "-compose", "difference", "-composite", "-format", "%[fx:mean]", "info:"], capture_output=True, text=True)
    return float(r.stdout or "nan")


# At the Golden Gate mark, paused: the game's pause panel covers about x 256 to 1024, y 96 to
# 864 (1280x960), the scene shows through it dimmed; these parts show the scene itself.
GGB_CORNERS = ("128x96+0+0", "128x96+1152+0", "128x96+0+864", "128x96+1152+864")
GGB_CENTRE = "160x80+560+560"     # under the panel, around the picture's centre (no text there)
GGB_SKY = "360x80+420+8"          # sky above the panel


STATS_LINE = re.compile(r"vkr: \d+ frames, \d+ draws per frame")


def fast_stats(ini):
    """The ini with the renderer's statistics lines every 3 s instead of 10 ([vkr] TestStatsEvery):
    a test that waits for lines with wait_stats then waits a few seconds, not 22."""
    return ini.replace("[vkr]\n", "[vkr]\nTestStatsEvery=3\n", 1)


def wait_stats(run, lines=2, timeout=30):
    """Wait until the run's mm2fix.log has `lines` more statistics lines than now (at most
    `timeout` seconds; the owner, 2026-11-27: the tests lingered at the end for no good reason)."""
    count = lambda: len(STATS_LINE.findall(fixlog(run)))
    start, end = count(), time.time() + timeout
    while time.time() < end:
        if count() >= start + lines:
            return True
        time.sleep(0.5)
    raise AssertionError(f"{run}: not {lines} statistics lines within {timeout} s (is [vkr] TestStatsEvery set?)")


def paused_at_ggb(name, ini, toggle, settle=3, extra=None, enter_env=None, warp=GGB_WARP):
    """A run that stands at the Golden Gate mark (or at `warp`, from the race's start), paused, and takes the pictures off1, off2
    (a second apart), switches `toggle` (scripts/ctl.sh; several: a tuple), waits `settle`
    seconds and takes on1, on2; then waits for statistics lines. `enter_env`: the time of day
    and weather (scripts/enter-race.sh). Returns the run's folder and mm2fix.log."""
    ctl = lambda run, *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), run, *a], capture_output=True)

    def script(run):
        ctl(run, "warp", *warp); time.sleep(8)
        ctl(run, "key", "Escape"); time.sleep(3)
        ctl(run, "shot", "off1"); time.sleep(1); ctl(run, "shot", "off2")
        for t in (toggle if isinstance(toggle, tuple) else (toggle,)):
            ctl(run, t)
        time.sleep(settle)
        ctl(run, "shot", "on1"); time.sleep(1); ctl(run, "shot", "on2")
        if extra:
            extra(run, ctl)
        wait_stats(run, 2)                               # two statistics lines with it on

    drive(name, fast_stats(ini) + "\n[warp]\nEnabled=1\n", 1, enter_env=enter_env, script=script)
    return run_dir(name), fixlog(name)


def masked_mean(png, mask_from, box, dark, threshold="40%"):
    """The mean grey of a part of `png` over the pixels that are darker (dark=True) or
    lighter than `threshold` in the same part of `mask_from`."""
    mask = ["(", str(mask_from), "-crop", box, "+repage", "-colorspace", "gray", "-threshold", threshold] + (["-negate"] if dark else []) + [")"]
    run = lambda args: float(subprocess.run(["magick"] + args + ["-format", "%[fx:mean]", "info:"], capture_output=True, text=True).stdout or "nan")
    both = run([str(png), "-crop", box, "+repage", "-colorspace", "gray"] + mask + ["-compose", "multiply", "-composite"])
    share = run(mask[1:-1])
    return both / share if share > 0 else float("nan")


def kit_ini():
    """The kit's mm2fix.ini as it ships (every Enhanced option on since 0.9.1), without the pad's
    automatic set-up, which would take the keys from the driver."""
    return (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0")


def shipped_ini():
    """The base the classes switch single effects on from: the kit's settings with the Enhanced
    options off (the modern look as of 0.9; the kit switched them all on in 0.9.1, the owner,
    2026-11-30). A class that switched an option on from the kit itself would switch it off."""
    text = kit_ini()
    for kind, key in enhanced_keys():
        if kind == "SWITCH":
            text = re.sub(rf"(?m)^{key}=1$", f"{key}=0", text)
    return text


class Bloom(unittest.TestCase):
    """Bloom ([vkr] Bloom, an enhanced option, research 87, 92) at the Golden Gate mark,
    paused, switched on in the same scene. Only light above a knee spreads (research 92:
    without one, every pixel gave a share and the colours greyed by day): by day the picture
    and its colours stay as they were; at night the dark around the lamps gets lighter."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        cls.dir, cls.log = {}, {}
        cls.dir["day"], cls.log["day"] = paused_at_ggb("test-bloom", shipped_ini(), "bloom")
        cls.dir["night"], cls.log["night"] = paused_at_ggb("test-bloom-night", shipped_ini(), "bloom", enter_env={"MM2_TIME": "2"})

    def test_by_day_the_colours_stay(self):
        d = self.dir["day"]
        for box in ("1280x960+0+0", "1280x96+0+0"):
            with self.subTest(box=box):
                on, off, again = (chroma(d / f"{s}.png", box) for s in ("on1", "off1", "off2"))
                self.assertLess(abs(on / off - 1), 0.02 + 2 * abs(again / off - 1), f"colour {on:.2f} with bloom, {off:.2f} without ({again:.2f} a second later)")
        whole = crop_mean(d / "on1.png", "1280x960+0+0") / crop_mean(d / "off1.png", "1280x960+0+0")
        self.assertLess(abs(whole - 1), 0.01, f"the whole picture by day: {whole:.4f} of what it was")

    def test_at_night_the_lamps_glow(self):
        d = self.dir["night"]
        on, off = (masked_mean(d / f"{s}.png", d / "off1.png", "1280x260+0+0", True, "25%") for s in ("on1", "off1"))   # (the dark sky round the lamps' heads)
        noise = masked_mean(d / "off2.png", d / "off1.png", "1280x260+0+0", True, "25%") / off
        self.assertGreater(on / off, 1.02, f"the dark at night {on:.4f} with bloom, {off:.4f} without")
        self.assertGreater(on / off - 1, 5 * abs(noise - 1), f"the paused scene by itself: {noise:.4f}")

    def test_it_ran(self):
        for when in self.log:
            self.assertIn("vkr: bloom on", self.log[when])
            self.assertRegex(self.log[when], r"enhanced passes drawn in the last frame: motion vectors 0, temporal smoothing 0, .*bloom 1")
            self.assertNotIn("EXCEPTION #", self.log[when])


def chroma(png, box):
    """The mean of each pixel's largest channel less its smallest (0 to 255): how colourful (research 92)."""
    r = subprocess.run(["magick", str(png), "-crop", box, "+repage", "-fx", "max(r,max(g,b))-min(r,min(g,b))", "-format", "%[fx:mean*255]", "info:"], capture_output=True, text=True)
    return float(r.stdout or "nan")


class Colours(unittest.TestCase):
    """The enhanced options keep the game's colours (research 92; the owner, 2026-11-27: "the
    colours are all washed out with the effects on"). Standing at the Golden Gate mark at noon,
    not paused (the pause panel would darken automatic exposure's meter): the base picture, each
    option alone, all of them together, with each picture's chroma (the mean of a pixel's
    largest channel less its smallest) in the whole picture and in the sky. Before research 92:
    all on 36.9 against the base's 50.1, the sky 48.1 against 98.0."""

    OPTIONS = ("taa", "sky", "fog", "volumetric", "flare", "materials", "bloom", "exposure", "motionblur")
    WHOLE, SKY = "1280x860+0+0", "1280x140+0+0"
    HILLSIDE = "540x70+360+160"   # the houses on the hill behind the Palace of Fine Arts

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ctl = lambda run, *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), run, *a], capture_output=True)

        def script(run):
            ctl(run, "warp", *GGB_WARP); time.sleep(8)
            ctl(run, "shot", "base"); time.sleep(1); ctl(run, "shot", "base2")
            ctl(run, "vkr"); time.sleep(3); ctl(run, "shot", "original"); ctl(run, "vkr"); time.sleep(3)   # (the game's own renderer)
            for o in cls.OPTIONS:
                ctl(run, o); time.sleep(4); ctl(run, "shot", o); ctl(run, o); time.sleep(2)
            for o in cls.OPTIONS:
                ctl(run, o)
            time.sleep(5); ctl(run, "shot", "all")

        drive("test-colours", shipped_ini() + "\n[warp]\nEnabled=1\n", 1, script=script)
        cls.dir, cls.log = run_dir("test-colours"), fixlog("test-colours")

    def c(self, name, box):
        return chroma(self.dir / f"{name}.png", box)

    def test_all_on_keeps_the_colours(self):
        base = self.c("base", self.WHOLE)
        self.assertGreater(self.c("all", self.WHOLE), 0.95 * base, f"all on {self.c('all', self.WHOLE):.1f}, the base {base:.1f}")
        self.assertGreaterEqual(self.c("all", self.SKY), self.c("base", self.SKY), "the sky with all on is less blue than the base's")

    def test_each_option_keeps_the_colours(self):
        base, noise = self.c("base", self.WHOLE), abs(self.c("base2", self.WHOLE) / self.c("base", self.WHOLE) - 1)
        for o in self.OPTIONS:
            with self.subTest(option=o):
                self.assertGreater(self.c(o, self.WHOLE), (0.97 - noise) * base, f"{o}: {self.c(o, self.WHOLE):.1f}, the base {base:.1f}")

    def test_the_distant_city_as_bright_as_the_original(self):
        """Research 93: beyond the sun shadows' reach the side turned away from the sun is no
        longer darkened (it was, while the cast shadows there had already ended): the houses on
        the hillside, all turned away at the mark, were 83 % as bright as with the game's own
        renderer."""
        lum = lambda name: float(subprocess.run(["magick", str(self.dir / f"{name}.png"), "-crop", self.HILLSIDE, "+repage", "-colorspace", "gray", "-format", "%[fx:mean]", "info:"], capture_output=True, text=True).stdout or "nan")
        self.assertGreater(lum("base"), 0.93 * lum("original"), f"the hillside {lum('base'):.3f}, with the game's renderer {lum('original'):.3f}")

    def test_it_ran(self):
        for what in ("temporal smoothing", "sky", "fog", "volumetric light", "lens flare", "materials", "bloom", "automatic exposure", "motion blur"):
            self.assertIn(f"vkr: {what} on (modern mode only)", self.log)
        self.assertNotIn("EXCEPTION #", self.log)


class AutoExposure(unittest.TestCase):
    """Automatic exposure ([vkr] AutoExposure, an enhanced option, research 87), standing at
    the Golden Gate mark (not paused: the pause panel is part of the scene and darkens what
    the meter reads), switched on in the same scene, by day and at night: by day the picture
    stays about as bright as with the fixed exposure (the target is the meter's reading
    there), at night it gets brighter, but by no more than the limit (night stays night). It
    never makes the picture darker than the fixed exposure (the owner, 2026-11-27)."""

    REGION = "400x200+880+80"   # the hill and sky at the top right: no traffic, no headlight beams sweeping over it at night

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ini = fast_stats(shipped_ini()) + "\n[warp]\nEnabled=1\n"
        ctl = lambda run, *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), run, *a], capture_output=True)

        def script(run):
            ctl(run, "warp", *GGB_WARP); time.sleep(10)
            ctl(run, "shot", "off1"); time.sleep(1); ctl(run, "shot", "off2")
            ctl(run, "exposure"); time.sleep(5)               # about five of the eye's time constants
            ctl(run, "shot", "on1")
            wait_stats(run, 2)                               # two statistics lines with it on

        cls.dir, cls.log = {}, {}
        for when, env in (("day", None), ("night", {"MM2_TIME": "2"})):
            name = f"test-exposure-{when}"
            drive(name, ini, 1, enter_env=env, script=script)
            cls.dir[when], cls.log[when] = run_dir(name), fixlog(name)

    def ratio(self, when):
        d = self.dir[when]
        return crop_mean(d / "on1.png", self.REGION) / crop_mean(d / "off1.png", self.REGION), crop_mean(d / "off2.png", self.REGION) / crop_mean(d / "off1.png", self.REGION)

    def factors(self, when):
        return [float(x) for x in re.findall(r"automatic exposure: the meter reads [-\d.]+, the eye [-\d.]+ \(log2 of the luminance\), the picture times ([\d.]+)", self.log[when])]

    def test_by_day_as_bright_as_before(self):
        on, noise = self.ratio("day")
        self.assertLess(abs(on - 1), 0.04, f"by day the picture is {on:.3f} times as bright (the scene by itself {noise:.3f})")
        self.assertTrue(self.factors("day") and all(1.0 <= x < 1.15 for x in self.factors("day")), f"factors by day: {self.factors('day')}")

    def test_never_darker_than_the_base(self):
        """The owner, 2026-11-27: automatic exposure must never make the picture darker than the
        fixed exposure (at noon it did not look good)."""
        for when in ("day", "night"):
            self.assertTrue(self.factors(when) and min(self.factors(when)) >= 1.0, f"factors {when}: {self.factors(when)}")

    def test_at_night_brighter_within_the_limit(self):
        on, noise = self.ratio("night")
        self.assertGreater(on, 1.06, f"at night the picture is {on:.3f} times as bright (the scene by itself {noise:.3f})")
        self.assertGreater(on - 1, 3 * abs(noise - 1))
        self.assertLess(on, 1.3, f"at night the picture is {on:.3f} times as bright: night must stay night")
        self.assertTrue(self.factors("night") and max(self.factors("night")) <= 2 ** 0.6 + 0.01, f"factors at night: {self.factors('night')}")

    def test_it_ran(self):
        for when in ("day", "night"):
            self.assertIn("vkr: automatic exposure on", self.log[when])
            self.assertRegex(self.log[when], r"enhanced passes drawn in the last frame: motion vectors 0, temporal smoothing 0, .*automatic exposure 1")
            self.assertNotIn("EXCEPTION #", self.log[when])


class MotionBlur(unittest.TestCase):
    """Motion blur ([vkr] MotionBlur, an enhanced option, research 87): from the Golden Gate
    mark the car drives off for 2.5 s, in two runs, with motion blur and without (two runs:
    module warp turns the car by its angle from where it faces, so only the first warp of a
    run leaves it facing the same way): the ground near the camera loses fine detail, the
    player's car (moving with the camera) does not."""

    GROUND = ("300x100+200+840", "300x120+980+820")  # the ground at the bottom (the speed and damage meters are left of it)
    CAR = "200x90+580+680"                          # the car's number plate and bumper (the camera pulls back while it drives)

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ctl = lambda run, *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), run, *a], capture_output=True)

        def script(run):
            sizes = []
            ctl(run, "warp", *GGB_WARP); time.sleep(8)
            ctl(run, "down", "Up"); time.sleep(2.5)
            for _ in range(3):                               # (a picture of the window, not the compositor's, has its frame: once more)
                ctl(run, "shot", "drive")
                sizes.append(subprocess.run(["magick", "identify", "-format", "%wx%h", str(run_dir(run) / "drive.png")], capture_output=True, text=True).stdout)
                if sizes[-1] == "1280x960":
                    break
            ctl(run, "up", "Up")
            (run_dir(run) / "sizes.txt").write_text(" ".join(sizes))
            time.sleep(12)                                   # a statistics line

        cls.dir, cls.log = {}, {}
        for which, on in (("blur", "1"), ("sharp", "0")):
            name = f"test-mblur-{which}"
            drive(name, shipped_ini().replace("\nMotionBlur=0\n", f"\nMotionBlur={on}\n") + "\n[warp]\nEnabled=1\n", 1, script=script)
            cls.dir[which], cls.log[which] = run_dir(name), fixlog(name)
            sizes = (cls.dir[which] / "sizes.txt").read_text().split()
            if sizes[-1:] != ["1280x960"]:   # (the compositor gave no picture of the drive: the window's is seconds old, the car has driven on)
                raise AssertionError(f"NOT RUN: no picture from the compositor while driving ({which}: {' '.join(sizes)})")

    def pic(self, which):
        return self.dir[which] / "drive.png"

    def test_the_ground_blurred(self):
        for box in self.GROUND:
            with self.subTest(box=box):
                blur, sharp = detail(self.pic("blur"), box), detail(self.pic("sharp"), box)
                self.assertLess(blur, 0.85 * sharp, f"fine detail {blur:.4f} with motion blur, {sharp:.4f} without")

    def test_the_car_sharp(self):
        blur, sharp = detail(self.pic("blur"), self.CAR), detail(self.pic("sharp"), self.CAR)
        self.assertGreater(blur, 0.85 * sharp, f"the car's fine detail {blur:.4f} with motion blur, {sharp:.4f} without")

    def test_it_ran(self):
        self.assertRegex(self.log["blur"], r"enhanced passes drawn in the last frame: motion vectors 1, temporal smoothing 0, motion blur 1")
        self.assertNotRegex(self.log["sharp"], r"enhanced passes drawn")
        for which in ("blur", "sharp"):
            self.assertNotIn("EXCEPTION #", self.log[which])


def colour_mean(png, box):
    """The mean red, green and blue (0 to 1) of a part of a picture."""
    r = subprocess.run(["magick", str(png), "-crop", box, "+repage", "-format", "%[fx:mean.r] %[fx:mean.g] %[fx:mean.b]", "info:"], capture_output=True, text=True)
    return [float(x) for x in r.stdout.split()] if r.stdout.strip() else [float("nan")] * 3


def blueness(rgb):
    return rgb[2] / max(sum(rgb), 1e-6)


# The same place facing the evening sun (heading 241: the sun travels 0.86 -0.20 0.47 in the
# evening, research 88); where the sun stands on the picture, and sky far from it.
GGB_EVENING_SUN = ("-1748.1", "25.3", "-756.5", "61")
SUN_BOX = "80x80+592+222"
SUN_FAR = "150x60+300+10"
GGB_TOP = "500x40+500+0"          # sky high above the pause panel
GGB_LOW_SKY = "200x40+1060+130"   # sky just above the hill on the right, near the horizon
# The same place facing away from the noon sun (heading 222, towards the bridge): sky high up
# and just above the horizon, clear of lamp posts, trees and traffic.
GGB_AWAY = ("-1748.1", "25.3", "-756.5", "42")
AWAY_HIGH, AWAY_LOW = "400x40+400+0", "400x30+400+150"


class Sky(unittest.TestCase):
    """The sky ([vkr] Sky, an enhanced option, research 88). At the Golden Gate mark by day,
    paused, switched on in the same scene: the sky changes; switched off again the picture is
    the one before (the base look is left alone). Facing away from the noon sun: high up the
    sky is darker and bluer than just above the horizon (towards the sun, 30 degrees from it,
    it is paler and brighter high up: physics, not a fault). Facing the evening sun: a bright
    glow and disc where the sun is, the sky away from it as the game paints it. At night: the
    sky stays the game's, dark."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        cls.dir, cls.log = {}, {}

        def back_off(run, ctl):
            ctl(run, "sky"); time.sleep(3); ctl(run, "shot", "back1")
            time.sleep(10); ctl(run, "shot", "back2")   # (about as long after back1 as back1 is after off2)

        cls.dir["day"], cls.log["day"] = paused_at_ggb("test-sky-day", shipped_ini(), "sky", extra=back_off)
        cls.dir["night"], cls.log["night"] = paused_at_ggb("test-sky-night", shipped_ini(), "sky", enter_env={"MM2_TIME": "2"})
        ctl = lambda run, *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), run, *a], capture_output=True)

        def evening(run):   # not paused: the pause panel covers the sun
            ctl(run, "warp", *GGB_EVENING_SUN); time.sleep(8)
            ctl(run, "shot", "off1"); time.sleep(1); ctl(run, "shot", "off2")
            ctl(run, "sky"); time.sleep(2); ctl(run, "shot", "on1")
            time.sleep(12)

        drive("test-sky-evening", shipped_ini() + "\n[warp]\nEnabled=1\n", 1, enter_env={"MM2_TIME": "1"}, script=evening)
        cls.dir["evening"], cls.log["evening"] = run_dir("test-sky-evening"), fixlog("test-sky-evening")

        def away(run):
            ctl(run, "warp", *GGB_AWAY); time.sleep(8)
            ctl(run, "shot", "off1"); ctl(run, "sky"); time.sleep(2); ctl(run, "shot", "on1")
            time.sleep(12)

        drive("test-sky-away", shipped_ini() + "\n[warp]\nEnabled=1\n", 1, script=away)
        cls.dir["away"], cls.log["away"] = run_dir("test-sky-away"), fixlog("test-sky-away")

    def test_by_day_the_sky_changes(self):
        d = self.dir["day"]
        on, still = mean_diff(d / "on1.png", d / "off1.png", GGB_TOP), mean_diff(d / "off2.png", d / "off1.png", GGB_TOP)
        self.assertGreater(on, 0.03, f"the sky high up changed by {on:.4f}")
        self.assertGreater(on, 5 * still, f"switched on {on:.4f}, the paused scene by itself {still:.4f}")

    def test_by_day_darker_and_bluer_overhead(self):
        d = self.dir["away"]
        top, low = colour_mean(d / "on1.png", AWAY_HIGH), colour_mean(d / "on1.png", AWAY_LOW)
        self.assertGreater(mean_diff(d / "on1.png", d / "off1.png", AWAY_LOW), 0.02, "the sky above the horizon did not change")
        self.assertLess(sum(top), 0.97 * sum(low), f"high up {top}, near the horizon {low}")
        self.assertGreater(blueness(top), blueness(low) + 0.01, f"high up {top}, near the horizon {low}")

    def test_off_again_as_before(self):
        """Switched off again, the paused frame is the one before it was switched on, within the
        paused scene's own noise (as CityJoined measures; also over the same 13 s, in which the
        cloud shadows drift): the base look is not changed."""
        d = self.dir["day"]
        noise = max(pixels_apart(d / "off1.png", d / "off2.png"), pixels_apart(d / "back1.png", d / "back2.png"))   # (over a second, and over as long as between off2 and back1: drifting cloud shadows)
        apart = pixels_apart(d / "off2.png", d / "back1.png")
        self.assertLess(apart, 2 * noise + 0.001 * 1280 * 960, f"off before and after: {apart} pixels apart; the paused scene by itself {noise}")

    def test_the_evening_sun(self):
        d = self.dir["evening"]
        sun, sun_off = crop_mean(d / "on1.png", SUN_BOX), crop_mean(d / "off1.png", SUN_BOX)
        far, far_off, still = crop_mean(d / "on1.png", SUN_FAR), crop_mean(d / "off1.png", SUN_FAR), crop_mean(d / "off2.png", SUN_FAR)
        self.assertGreater(sun, 1.08 * sun_off, f"where the sun is: {sun:.4f} with the sky, {sun_off:.4f} without")
        self.assertLess(abs(far / far_off - 1), 0.02 + abs(still / far_off - 1), f"the sky away from the sun: {far:.4f} with, {far_off:.4f} without")

    def test_the_night_stays_dark(self):
        d = self.dir["night"]
        on, off = crop_mean(d / "on1.png", GGB_TOP), crop_mean(d / "off1.png", GGB_TOP)
        self.assertLess(on, 0.15, f"the night sky with the sky on: {on:.4f}")
        self.assertLess(abs(on - off), 0.01, f"the night sky {on:.4f} with, {off:.4f} without")

    def test_it_ran(self):
        self.assertRegex(self.log["day"], r"vkr: sky on, fog off in the last frame: the model's share in the sky 1\.00, the sun's disc 1\.00")
        self.assertRegex(self.log["evening"], r"vkr: sky on, fog off in the last frame: the model's share in the sky 0\.0\d, the sun's disc 1\.00")
        self.assertRegex(self.log["night"], r"vkr: sky on, fog off in the last frame: the model's share in the sky 0\.00, the sun's disc 0\.00")
        for when in self.log:
            self.assertIn("vkr: sky on (modern mode only)", self.log[when])
            self.assertNotIn("EXCEPTION #", self.log[when])


GGB_CITY = ("250x110+0+150", "600x70+400+130")   # the hillside of houses left of the pause panel, and the city seen through it
GGB_CITY_SKY = (GGB_LOW_SKY, "200x20+420+100")   # the sky beside each: outside the panel, and seen through it
GGB_NEAR = ("400x60+440+870", "200x80+1060+860") # the car's back below the panel, the grass beside it


class Fog(unittest.TestCase):
    """The distance fog reshaped ([vkr] Fog, an enhanced option, research 95; it took the place
    of the physical haze, which the owner found made the distance "dull and boring"). At the
    Golden Gate mark by day, paused, switched on in the same scene: the far city keeps more of
    its fine detail and its colour stands farther from the sky's; the car and the ground near
    it stay as they were; switched off again the picture is the one before. In the game's fog
    weather nothing changes: there the fog is the weather."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        cls.dir, cls.log = {}, {}
        def back_off(run, ctl):
            ctl(run, "fog"); time.sleep(3); ctl(run, "shot", "back1")
            time.sleep(10); ctl(run, "shot", "back2")   # (about as long after back1 as back1 is after off2)

        cls.dir["day"], cls.log["day"] = paused_at_ggb("test-fog-day", shipped_ini(), "fog", extra=back_off)
        cls.dir["fog"], cls.log["fog"] = paused_at_ggb("test-fog-fog", shipped_ini(), "fog", enter_env={"MM2_WEATHER": "2"})

    def test_the_far_city_clearer(self):
        """The city seen through the pause panel lies in the fog's range: 1.18 times the detail
        and 1.11 times as far from the sky's colour in the stills of research 95. Since research
        109 the fog turns back into the game's from half its range (the game stops drawing at
        three quarters, and the cut showed): much of that city is beyond, so its colour is now
        held only to be no hazier than the game's (0.098 against 0.100 measured, 1.11 before)."""
        d, box = self.dir["day"], GGB_CITY[1]
        sky = colour_mean(d / "off1.png", GGB_CITY_SKY[1])
        on, off, again = (detail(d / f"{s}.png", box) for s in ("on1", "off1", "off2"))
        self.assertGreater(on, 1.1 * off, f"fine detail {on:.4f} with the fog reshaped, {off:.4f} without ({again:.4f} a second later)")
        c_on, c_off = colour_mean(d / "on1.png", box), colour_mean(d / "off1.png", box)
        to_sky = lambda c: sum((a - b) ** 2 for a, b in zip(c, sky)) ** 0.5
        print(f"\nthe far city: fine detail {on:.4f} reshaped, {off:.4f} the game's; from the sky's colour {to_sky(c_on):.4f}, {to_sky(c_off):.4f}")
        self.assertGreater(to_sky(c_on), 0.95 * to_sky(c_off), f"colour {c_on} with the fog reshaped, {c_off} without; the sky {sky}")

    def test_the_hillside_unchanged(self):
        """The hillside left of the panel is nearer than where the fog starts (research 95: 0.0183
        and 0.0184 of fine detail)."""
        d, box = self.dir["day"], GGB_CITY[0]
        on, off, again = (detail(d / f"{s}.png", box) for s in ("on1", "off1", "off2"))
        self.assertLess(abs(on - off), max(0.001, 3 * abs(again - off)), f"fine detail {on:.4f} with the fog reshaped, {off:.4f} without ({again:.4f} a second later)")

    def test_near_things_unchanged(self):
        d = self.dir["day"]
        for box in GGB_NEAR:
            with self.subTest(box=box):
                on, still = mean_diff(d / "on1.png", d / "off1.png", box), mean_diff(d / "off2.png", d / "off1.png", box)
                self.assertLess(on, max(0.006, 2 * still), f"changed by {on:.4f} with the fog reshaped; the paused scene by itself {still:.4f}")

    def test_off_again_as_before(self):
        d = self.dir["day"]
        noise = max(pixels_apart(d / "off1.png", d / "off2.png"), pixels_apart(d / "back1.png", d / "back2.png"))
        apart = pixels_apart(d / "off2.png", d / "back1.png")
        self.assertLess(apart, 2 * noise + 0.001 * 1280 * 960, f"off before and after: {apart} pixels apart; the paused scene by itself {noise}")

    def test_in_fog_weather_unchanged(self):
        d = self.dir["fog"]
        noise = pixels_apart(d / "off1.png", d / "off2.png")
        apart = pixels_apart(d / "off1.png", d / "on1.png")
        self.assertLess(apart, 2 * noise + 0.001 * 1280 * 960, f"in fog weather: {apart} pixels changed with the option on; the paused scene by itself {noise}")

    def test_it_ran(self):
        self.assertRegex(self.log["day"], r"vkr: sky off, fog on in the last frame: .*the fog's strength 1\.00")
        self.assertRegex(self.log["fog"], r"vkr: sky off, fog on in the last frame: .*the fog's strength 0\.00")   # (the weather's own fog)
        for when in self.log:
            self.assertIn("vkr: fog on (modern mode only)", self.log[when])
            self.assertNotIn("EXCEPTION #", self.log[when])



class Volumetric(unittest.TestCase):
    """Volumetric light ([vkr] Volumetric, an enhanced option, research 96): in the game's fog
    and rain only, the lamps, signals and car lights light up the fog round them. At the
    Golden Gate mark at night, paused, switched on in the same scene: in fog the picture beside
    the pause panel gets lighter (the fog glows), in clear weather nothing changes; switched off
    again the fog's picture is the one before. The lamps' glows show past the fog's end
    ([vkr] VolumetricReach, research 102; the owner on the bridge in fog: "only the closest ones
    are lit"): with the shipped reach the far part of the view gains more light than at 100 %."""

    SIDES = ("250x600+0+340", "250x600+1030+340")
    FAR = "250x100+1030+250"  # right of the pause panel at the horizon: the far road and its lamps, beyond the fog's end   # left and right of the pause panel, down to the ground

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        cls.dir, cls.log = {}, {}
        def back_off(run, ctl):
            ctl(run, "volumetric"); time.sleep(3); ctl(run, "shot", "back1")
            time.sleep(10); ctl(run, "shot", "back2")

        cls.dir["fog"], cls.log["fog"] = paused_at_ggb("test-volumetric-fog", shipped_ini(), "volumetric", extra=back_off, enter_env={"MM2_TIME": "2", "MM2_WEATHER": "2"})
        cls.dir["clear"], cls.log["clear"] = paused_at_ggb("test-volumetric-clear", shipped_ini(), "volumetric", enter_env={"MM2_TIME": "2"})
        short = re.sub(r"\nVolumetricReach=\d+\n", "\nVolumetricReach=100\n", shipped_ini())
        cls.dir["short"], cls.log["short"] = paused_at_ggb("test-volumetric-short", short, "volumetric", enter_env={"MM2_TIME": "2", "MM2_WEATHER": "2"})

    def lighter(self, when):
        d = self.dir[when]
        on = sum(crop_mean(d / "on1.png", b) for b in self.SIDES)
        return on / sum(crop_mean(d / "off1.png", b) for b in self.SIDES), sum(crop_mean(d / "off2.png", b) for b in self.SIDES) / sum(crop_mean(d / "off1.png", b) for b in self.SIDES)

    def test_in_fog_the_fog_glows(self):
        on, still = self.lighter("fog")
        print(f"\nvolumetric light at night in fog: beside the panel {on:.3f} times as light (the paused scene by itself {still:.3f})")
        self.assertGreater(on, 1.15, f"{on:.3f} times as light; the paused scene by itself {still:.3f}")
        self.assertLess(on, 3.0, f"{on:.3f} times as light: the fog must not turn white")

    def test_far_lamps_glow_past_the_fog(self):
        gain = {w: crop_mean(self.dir[w] / "on1.png", self.FAR) - crop_mean(self.dir[w] / "off1.png", self.FAR) for w in ("fog", "short")}
        print(f"\nvolumetric light, far part of the view: gained {gain['fog']:.4f} with the shipped reach, {gain['short']:.4f} at 100 %")
        self.assertGreater(gain["fog"], gain["short"] + 0.02, f"shipped reach {gain['fog']:.4f}, 100 % {gain['short']:.4f}")
        self.assertRegex(self.log["short"], r"the fog's end (\d+) m, the weather 2 \(research 96\); the lamps' glows followed to \1 m")
        m = re.search(r"the fog's end (\d+) m, the weather 2 \(research 96\); the lamps' glows followed to (\d+) m", self.log["fog"])
        self.assertTrue(m and int(m[2]) == 4 * int(m[1]), m and m[0])

    def test_in_clear_weather_nothing(self):
        d = self.dir["clear"]
        noise = pixels_apart(d / "off1.png", d / "off2.png")
        apart = pixels_apart(d / "off1.png", d / "on1.png")
        self.assertLess(apart, 2 * noise + 0.001 * 1280 * 960, f"clear night: {apart} pixels changed with the option on; the paused scene by itself {noise}")

    def test_off_again_as_before(self):
        d = self.dir["fog"]
        noise = max(pixels_apart(d / "off1.png", d / "off2.png"), pixels_apart(d / "back1.png", d / "back2.png"))
        apart = pixels_apart(d / "off2.png", d / "back1.png")
        self.assertLess(apart, 2 * noise + 0.001 * 1280 * 960, f"off before and after: {apart} pixels apart; the paused scene by itself {noise}")

    def test_it_ran(self):
        self.assertRegex(self.log["fog"], r"vkr: volumetric light on in the last frame: the sun's factor [\d.]+, the lights' 0\.0\d+ per metre, the fog's end \d+ m, the weather 2")   # (at night in fog the game's light is white and straight down: the sun's part runs, on the black fog it does nothing)
        self.assertIn("vkr: volumetric light off (only in fog and rain) in the last frame", self.log["clear"])
        for when in self.log:
            self.assertIn("vkr: volumetric light on (modern mode only)", self.log[when])
            self.assertNotIn("EXCEPTION #", self.log[when])


class Flare(unittest.TestCase):
    """The lens flare ([vkr] Flare, an enhanced option, research 97): at the Golden Gate mark
    in the evening, facing the sun (not paused: the pause panel is part of the scene), switched
    on in the same scene: a ghost on the car's roof gets lighter, the sky beside the sun does not
    (the ring round the sun was dropped, the owner: "way too much"); at night the same view does
    not change (no sun)."""

    GHOST = "40x40+620+600"   # the car's roof, inside the ghost 1.6 of the way from the sun through the centre
    BESIDE = 0.32 * 960       # pixels left of the sun: where the dropped ring ran

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ctl = lambda run, *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), run, *a], capture_output=True)
        def script(run):
            ctl(run, "warp", *GGB_EVENING_SUN); time.sleep(10)
            ctl(run, "shot", "off1"); time.sleep(1); ctl(run, "shot", "off2")
            ctl(run, "flare"); time.sleep(3); ctl(run, "shot", "on1")
            wait_stats(run, 2)
        cls.dir, cls.log = {}, {}
        for when, env in (("evening", {"MM2_TIME": "1"}), ("night", {"MM2_TIME": "2"})):
            name = f"test-flare-{when}"
            drive(name, fast_stats(shipped_ini()) + "\n[warp]\nEnabled=1\n", 1, enter_env=env, script=script)
            cls.dir[when], cls.log[when] = run_dir(name), fixlog(name)

    def test_a_ghost_shows_and_no_ring(self):
        d = self.dir["evening"]
        u, v = (float(x) for x in re.findall(r"vkr: lens flare on in the last frame: strength [\d.]+, the sun on the picture at ([\d.]+) ([\d.]+)", self.log["evening"])[-1])
        beside = f"40x60+{int(u * 1280 - self.BESIDE) - 20}+{max(int(v * 960) - 110, 0)}"   # (the sky only: people walk past at the sun's height)
        lit, still = brightest_change(d / "on1.png", d / "off1.png", self.GHOST), brightest_change(d / "off2.png", d / "off1.png", self.GHOST)
        print(f"\nlens flare: the ghost's brightest tenth {lit:.1f} grey levels lighter with it, {still:.1f} a second later without")
        self.assertGreater(lit, max(3.0, 2 * still), f"the ghost: {lit:.1f} levels with the flare; the scene by itself {still:.1f}")
        lit, still = brightest_change(d / "on1.png", d / "off1.png", beside), brightest_change(d / "off2.png", d / "off1.png", beside)
        self.assertLess(lit, max(3.0, 2 * still), f"beside the sun: {lit:.1f} levels lighter with the flare (a ring?); the scene by itself {still:.1f}")

    def test_at_night_nothing(self):
        d = self.dir["night"]
        noise = pixels_apart(d / "off1.png", d / "off2.png")
        apart = pixels_apart(d / "off1.png", d / "on1.png")
        self.assertLess(apart, 2 * noise + 0.002 * 1280 * 960, f"at night: {apart} pixels changed with the flare on; the scene by itself {noise}")

    def test_it_ran(self):
        self.assertRegex(self.log["evening"], r"vkr: lens flare on in the last frame: strength [\d.]+, the sun on the picture at 0\.[45]\d 0\.[23]\d")
        self.assertIn("vkr: lens flare off (no sun in view, night, fog or rain) in the last frame", self.log["night"])
        for when in self.log:
            self.assertIn("vkr: lens flare on (modern mode only)", self.log[when])
            self.assertNotIn("EXCEPTION #", self.log[when])


class Freeze(unittest.TestCase):
    """Module freeze (research 98; the owner, 2026-11-27: "a hotkey so I can freeze the game like
    when pulling up the esc menu. Just without the menu"): at the Golden Gate mark, not paused,
    F7's switch file freezes the game: two pictures 2 s apart are the same, the camera stands
    while frames keep coming, the modern look switched off shows on the frozen frame; the switch
    again lets the game run (the picture moves)."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ctl = lambda run, *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), run, *a], capture_output=True)
        status = lambda run: (run_dir(run) / "game/mm2fix.status").read_text().split()
        cls.st = {}
        def script(run):
            ctl(run, "warp", *GGB_WARP); time.sleep(8)
            ctl(run, "freeze"); time.sleep(2)
            cls.st["a"] = status(run); ctl(run, "shot", "frozen1"); time.sleep(2)
            cls.st["b"] = status(run); ctl(run, "shot", "frozen2"); ctl(run, "shot", "frozen3")
            ctl(run, "modern"); time.sleep(2); ctl(run, "shot", "frozen-original"); ctl(run, "modern"); time.sleep(1)
            ctl(run, "freeze"); time.sleep(3); ctl(run, "shot", "running")
        drive("test-freeze", shipped_ini() + "\n[warp]\nEnabled=1\n", 1, script=script)
        cls.dir, cls.log = run_dir("test-freeze"), fixlog("test-freeze")

    def test_frozen_pictures_the_same(self):
        apart = pixels_apart(self.dir / "frozen1.png", self.dir / "frozen2.png")
        # (research 98: 188 with the view held; the capture alone 100 to 260; with the game's camera
        # easing on, 1659 to 5442, the grass blades shimmering)
        self.assertLess(apart, 800, f"two frozen pictures 2 s apart: {apart} pixels differ")

    def test_frames_keep_coming_the_camera_stands(self):
        a, b = self.st["a"], self.st["b"]
        self.assertGreater(int(b[1]), int(a[1]) + 30, f"frames {a[1]} then {b[1]}: the game must go on drawing")
        self.assertEqual(a[2:5], b[2:5], "the camera moved while frozen")

    def test_an_effect_shows_on_the_frozen_frame(self):
        still = pixels_apart(self.dir / "frozen1.png", self.dir / "frozen2.png")
        shown = pixels_apart(self.dir / "frozen1.png", self.dir / "frozen-original.png")
        self.assertGreater(shown, 10 * still + 2000, f"switching the modern look off changed {shown} pixels of the frozen picture; frozen by itself {still}")

    def test_it_runs_again(self):
        still = pixels_apart(self.dir / "frozen1.png", self.dir / "frozen2.png")
        moved = pixels_apart(self.dir / "frozen1.png", self.dir / "running.png")
        self.assertGreater(moved, 3 * still, f"after the freeze {moved} pixels moved; frozen by itself {still}")   # (research 98: 6381 against 188)
        self.assertIn("freeze: the game frozen (its pause flag set, no menu)", self.log)
        self.assertIn("freeze: the game runs again", self.log)
        self.assertNotIn("EXCEPTION #", self.log)


class TextureSlots(unittest.TestCase):
    """Textures the game lets go of give their slot back (the owner's live session, 2026-11-27:
    after six races in one session every new texture in Chinatown at night was white; "all 4096
    texture slots taken", nothing given back at the game's Release; research 99). The city is
    loaded three times in one game (race, Quit to Race Menu, race again, twice): the slots in
    use after the third load are not more than after the first, by much less than a city's
    worth, and the game's Release gave textures back."""

    SLOTS = re.compile(r"texture slots in use (\d+) of \d+, given back at the game's Release (\d+)")

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        cls.after = []
        def ctl(run, *a, scale=None):
            subprocess.run([str(ROOT / "scripts/ctl.sh"), run, *a], capture_output=True, env=dict(os.environ, **({"MM2_SCALE": scale} if scale else {})))
        def loops(run):
            return fixlog(run).count("Just before GameLoop")
        def wait_loops(run, n, timeout=120):
            t = time.time()
            while loops(run) < n and time.time() - t < timeout:
                time.sleep(1)
            if loops(run) < n:
                raise AssertionError(f"the game did not reach its loop {n} times (only {loops(run)})")
        def slots(run):
            wait_stats(run, 2)
            return [int(x) for x in cls.SLOTS.findall(fixlog(run))[-1]]
        def script(run):
            time.sleep(6); cls.after.append(slots(run))
            for _ in range(2):
                n = loops(run)
                ctl(run, "key", "Escape"); time.sleep(2)
                ctl(run, "click", "640", "422")              # the pause menu (window coordinates): Quit to Race Menu
                wait_loops(run, n + 1); time.sleep(4)
                ctl(run, "click", "525", "447", scale="2")   # Select Vehicle
                time.sleep(6)
                ctl(run, "click", "525", "447", scale="2")   # Go Drive
                wait_loops(run, n + 2); time.sleep(8)
                cls.after.append(slots(run))
        drive("test-texslots", fast_stats(shipped_ini()), 5, script=script)
        cls.log = fixlog("test-texslots")

    def test_slots_do_not_grow_with_each_load(self):
        (first, _), (second, _), (third, back) = self.after
        print(f"\ntexture slots in use after each load: {first}, {second}, {third}; given back {back}")
        self.assertGreater(first, 500, "too few textures to tell anything")
        self.assertLess(third, first + first // 4, f"slots in use grew from {first} to {second} and {third} over three loads of the city")
        self.assertGreater(back, first // 2, "the game's Release gave back too few textures")

    def test_no_slot_shortage(self):
        self.assertNotIn("texture slots taken", self.log)
        self.assertNotIn("EXCEPTION #", self.log)


class CableLights(unittest.TestCase):
    """The lights on the Golden Gate bridge's cables shine all round (research 100; the owner,
    2026-11-28: "The lights on the cables of the golden gate bridge do not point down. These
    are point lights"): at night in the rain on the bridge's deck, no traffic, facing the
    south tower: the lamps of the cable lights' model (sp_light_white_f) are made round by
    their model, the night lights' line counts them; the glow report names the model."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ctl = lambda run, *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), run, *a], capture_output=True)
        def script(run):
            ctl(run, "warp", *GGB_WARP); time.sleep(8)                           # (straight from the start the car missed the deck)
            ctl(run, "warp", "-1787.5", "33.3", "-2111", "0"); time.sleep(12)
            ctl(run, "shot", "deck")
            wait_stats(run, 2)
        ini = fast_stats(shipped_ini()).replace("[vkr]\n", "[vkr]\nReportGlows=6\n", 1) + "\n[warp]\nEnabled=1\n"
        drive("test-cablelights", ini, 1, enter_env={"MM2_TIME": "2", "MM2_WEATHER": "3", "MM2_TRAFFIC": "0"}, script=script)
        cls.log = fixlog("test-cablelights")

    def test_cable_lights_shine_all_round(self):
        n = [int(x) for x in re.findall(r"vkr: night lights: (\d+) of the lamps known shine all round by their model", self.log)]
        print(f"\nlamps round by their model: {n[-1] if n else None}")
        self.assertTrue(n and n[-1] >= 6, f"lamps made round by their model: {n}")   # (research 100: 10 met at this spot; 0 without the rule)

    def test_the_model_is_named(self):
        self.assertIn("object is a sp_light_white_f", self.log)
        self.assertIn("object is a sp_lightstreet_rt_f", self.log)   # the deck's street lamps: not round by name
        self.assertNotIn("EXCEPTION #", self.log)


class LiftingBridges(unittest.TestCase):
    """The lifting bridges (research 104; the owner, London at night in rain: the bridge "is
    lighter than the road around it ... not affected by fog", and "the bridge does not draw
    anymore when the game is paused"): the game draws the bridges' pieces after the city's frame
    with fog left off and not while paused. On the grass by a Thames bridge, module scene follows
    their draw, the modern look gives them fog, and frozen (F7) they are still drawn."""
    BRIDGE = "220x110+420+280"   # the bridge's halves from the grass

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ctl = lambda run, *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), run, *a], capture_output=True)
        def script(run):
            ctl(run, "warp", "627.1", "0.8", "591.1", "104"); time.sleep(10)
            ctl(run, "shot", "running")
            ctl(run, "freeze"); time.sleep(3); ctl(run, "shot", "frozen")
            wait_stats(run, 1)
            ctl(run, "freeze"); time.sleep(2)
            ctl(run, "warp", "40", "2", "0", "0"); time.sleep(6)          # away and back, then frozen again (the owner: after the
            ctl(run, "warp", "627.1", "0.8", "591.1", "0"); time.sleep(8)  # first pause the bridges vanished again)
            ctl(run, "freeze"); time.sleep(3); ctl(run, "freeze"); time.sleep(1)
            wait_stats(run, 1)
        drive("test-bridges", fast_stats(shipped_ini()) + "\n[warp]\nEnabled=1\n", 1,
              enter_env={"MM2_CITY": "1", "MM2_TIME": "2", "MM2_WEATHER": "3", "MM2_TRAFFIC": "0"}, script=script)
        cls.dir = ROOT / "work/run/test-bridges"
        cls.log = fixlog("test-bridges")

    def test_the_bridges_are_followed_and_fogged(self):
        self.assertIn("scene: the lifting bridges followed", self.log)
        self.assertIn("scene: the ships followed", self.log)
        fogged = [int(x) for x in re.findall(r"draws given the fog the game leaves off (\d+)", self.log)]
        print(f"\nbridge draws given fog, per statistics line: {fogged}")
        self.assertTrue(fogged and max(fogged) > 0, "no bridge draw was given fog")
        self.assertNotIn("EXCEPTION #", self.log)

    def test_frozen_the_bridges_stay(self):
        paused = [int(x) for x in re.findall(r"frames the game was paused and module scene drew them (\d+)", self.log)]
        self.assertTrue(paused and max(paused) > 0, f"the bridges were not drawn while frozen: {paused}")
        self.assertGreaterEqual(len({p for p in paused if p > 0}), 2, f"the second freeze drew no bridges: {paused}")
        running, frozen = crop_mean(self.dir / "running.png", self.BRIDGE), crop_mean(self.dir / "frozen.png", self.BRIDGE)
        print(f"the bridges' part of the picture: running {running:.4f}, frozen {frozen:.4f}")
        self.assertLess(abs(running - frozen), 0.02, f"running {running:.4f}, frozen {frozen:.4f}")


class KnockedLamp(unittest.TestCase):
    """A street lamp run over gives no light any more (research 101; the owner, 2026-11-28: "If
    I run over a street light the cone and lamp still is there although the mesh lies broken
    on the road. those lamps need to vanish"): at night without traffic, on the Embarcadero,
    the car is put onto a lamp's post (the game knocks it over) and driven off; the lamp is
    known to the night lights, and the line counts it as knocked over and dark. Its light is
    taken out at once, not faded (research 103)."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ctl = lambda run, *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), run, *a], capture_output=True)
        def script(run):
            ctl(run, "warp", "-57", "4.5", "-5.3", "270"); time.sleep(8)   # facing the lamp from the road: it is met and lit
            ctl(run, "shot", "before")
            ctl(run, "warp", "-67.0", "5.5", "-5.5", "270"); time.sleep(1)  # onto its post
            ctl(run, "down", "Up"); time.sleep(2); ctl(run, "up", "Up")
            ctl(run, "down", "Down"); time.sleep(1.5); ctl(run, "up", "Down")
            time.sleep(3)
            ctl(run, "warp", "-57", "4.5", "-5.3", "270"); time.sleep(8)   # back where it was met: the lamp lies there
            ctl(run, "shot", "after")
            wait_stats(run, 2)
        drive("test-knockedlamp", fast_stats(shipped_ini()) + "\n[warp]\nEnabled=1\n", 1,
              enter_env={"MM2_TIME": "2", "MM2_TRAFFIC": "0"}, script=script)
        cls.log = fixlog("test-knockedlamp")

    def test_the_lamp_goes_dark(self):
        n = [int(x) for x in re.findall(r"vkr: night lights: lamps knocked over and dark, at most (\d+) in a frame", self.log)]
        print(f"\nknocked over and dark, per statistics line: {n}")
        self.assertTrue(n and max(n) >= 1, "no lamp counted as knocked over")
        out = [int(x) for x in re.findall(r"lights of lamps knocked over taken out (\d+) \(research 103\)", self.log)]
        self.assertTrue(out and sum(out) >= 1, f"the knocked lamp's light was not taken out at once: {out}")
        self.assertIn("warp: the car moved", self.log)
        self.assertNotIn("EXCEPTION #", self.log)


class PondMud(unittest.TestCase):
    """The mud between the grass and the pond by the Golden Gate stays mud (the owner,
    2026-11-29: "it does look more like sand"; research 109): its brown was taken for yellow
    road paint, brightened to fresh yellow, chipped, and given paint's sheen by the materials.
    Frozen at the owner's place; the mud's pixels are found in the picture with all ground
    detail off (brown: red over green over blue, dark), then the same pixels with ground detail
    on, and with the materials on too: neither makes them much lighter or bluer. Before:
    104 86 47 against 84 64 24 (ground detail), and the materials' sheen on top."""

    NAME = "test-mud"
    WARP = ("-1509.3", "9.2", "-673.7", "29.5")   # the car where the owner's camera stood, facing the pond and the bridge
    MUD = "(u.r>u.g && u.g>u.b && u.r-u.b>0.12 && u.r<0.45 && (u.r+u.g+u.b)/3<0.35) ? 1 : 0"

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ctl = lambda *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), cls.NAME, *a], capture_output=True)

        def script(run):
            time.sleep(6)
            ctl("warp", *cls.WARP); time.sleep(8)
            ctl("freeze"); time.sleep(2)
            ctl("shot", "on")
            ctl("ground"); time.sleep(1.5); ctl("shot", "off"); ctl("ground"); time.sleep(1.5)
            ctl("materials"); time.sleep(1.5); ctl("shot", "mat"); ctl("materials")
            ctl("fog"); time.sleep(1.5); ctl("shot", "fog"); ctl("fog")
            ctl("freeze")

        drive(cls.NAME, shipped_ini() + "\n[warp]\nEnabled=1\n", 1, script=script, enter_env={"MM2_TRAFFIC": "0"})
        cls.dir = run_dir(cls.NAME)

    def mean(self, shot, channel):
        """The mean of a channel ('r', 'g', 'b' or 'lum') of `shot` over the mud's pixels (as the picture "off" shows them), 0..255."""
        expr = {"r": "u.r", "g": "u.g", "b": "u.b", "lum": "(u.r+u.g+u.b)/3"}[channel]
        mask = ["(", str(self.dir / "off.png"), "-fx", self.MUD, ")"]
        q = lambda args: float(subprocess.run(["magick"] + args + ["-format", "%[fx:mean]", "info:"], capture_output=True, text=True).stdout or "nan")
        both = q([str(self.dir / f"{shot}.png"), "-fx", expr] + mask + ["-compose", "multiply", "-composite"])
        return 255 * both / q(mask[1:-1])

    def test_the_mud_stays_mud(self):
        share = float(subprocess.run(["magick", str(self.dir / "off.png"), "-fx", self.MUD,
                                      "-format", "%[fx:mean]", "info:"], capture_output=True, text=True).stdout)
        self.assertGreater(share, 0.03, "no mud in the picture: not at the pond")
        off = {c: self.mean("off", c) for c in ("r", "g", "b", "lum")}
        for shot in ("on", "mat"):
            got = {c: self.mean(shot, c) for c in ("r", "g", "b", "lum")}
            print(f"\nthe mud ({share:.0%} of the picture), {shot}: {[round(got[c], 1) for c in 'rgb']} against ground detail off {[round(off[c], 1) for c in 'rgb']}")
            with self.subTest(shot=shot):
                self.assertLess(got["lum"], off["lum"] * 1.12, "the mud is lighter: sand")
                self.assertLess(got["b"] - off["b"], 8.0, "the mud is bluer: a sheen")

    def test_the_bridges_end_stays_in_the_fog(self):
        """The Golden Gate's deck ends where the game stops drawing it, about 900 m off, three
        quarters into the game's fog (600 to 1000 m by day). The reshaped fog (the enhanced option
        Fog) left it twice as clear as the game's fog does and the cut showed (the owner,
        2026-11-29; research 109); from half the fog's range it now hands back to the game's
        fog. The deck's last metres (in this view x 810 to 830, its tip at about 830): nearly as
        faded as in the game's fog (before: about 45 against 0 in the stills, research 109)."""
        red = lambda shot: 255 * float(subprocess.run(["magick", str(self.dir / f"{shot}.png"), "-crop", "20x60+810+280", "+repage", "-fx", "r-b",
                                                        "-format", "%[fx:maxima]", "info:"], capture_output=True, text=True).stdout)
        game_fog, reshaped = red("on"), red("fog")
        print(f"\nthe bridge's end, red over blue: the game's fog {game_fog:.0f}, reshaped {reshaped:.0f}")
        self.assertGreater(red("off"), 8, "no bridge's end in the picture: the view has moved")
        self.assertLess(reshaped, game_fog + 25, "the reshaped fog shows the end of the bridge")


def flat_tiles(png, top=640):
    """How many 160x160 tiles of the picture's upper part are one flat colour (a sheet across the
    picture: research 111; the city, the sky and the road all have some texture)."""
    out = subprocess.run(["magick", str(png), "-crop", f"1280x{top}+0+0", "+repage", "-crop", "160x160",
                          "-format", "%[fx:standard_deviation*255 < 2.5 ? 1 : 0]\n", "info:"], capture_output=True, text=True).stdout
    return sum(int(x) for x in out.split())


class ParkedPolice(unittest.TestCase):
    """A police car parked in San Francisco (at -415.5 58.9 -525.5) keeps four wheels whose
    matrices the game has not written, random memory, until it comes to life (research 111).
    The game draws it only in its lowest version, without wheels, from that far; with module
    lod's longer distances it was drawn with wheels, and each wheel became a sheet across the
    picture: the owner's flickering in police chases. With police on, the car about 293 m from
    it and facing it (the owner's place), standing 15 s: no broken world matrix reaches the
    device (module worldguard counts them) and lod says it drew such a car without wheels.
    Before the fix the same stand gave 1052 draws of broken wheels in 12 s (run lod-300)."""

    NAME = "test-parkedpolice"
    WARP = ("-128.1", "1.4", "-476.4")
    COP = (-415.5, -525.5)

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ctl = lambda *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), cls.NAME, *a], capture_output=True)
        game = run_dir(cls.NAME) / "game"

        def script(run):
            time.sleep(5)
            h = lambda dx, dz: 180 - math.degrees(math.atan2(dx, -dz))
            for attempt in range(4):   # (the warp test aid sometimes misses a copy of the car's place and the game puts it back)
                st = (game / "mm2fix.status").read_text().split()
                turn = (h(cls.COP[0] - float(cls.WARP[0]), cls.COP[1] - float(cls.WARP[2])) - h(float(st[7]), float(st[8]))) % 360
                ctl("warp", *cls.WARP, f"{turn:.1f}"); time.sleep(4)
                st = (game / "mm2fix.status").read_text().split()
                if math.hypot(float(st[2]) - float(cls.WARP[0]), float(st[4]) - float(cls.WARP[2])) < 15:
                    break
            time.sleep(11)
            cls.status = (game / "mm2fix.status").read_text().split()
            for i in range(6):
                ctl("shot", f"s{i}")

        drive(cls.NAME, shipped_ini() + "\n[warp]\nEnabled=1\n", 1, script=script, enter_env={"MM2_COPS": "1"})
        cls.dir, cls.log = run_dir(cls.NAME), fixlog(cls.NAME)

    def test_no_wheel_drawn_broken(self):
        x, z = float(self.status[2]), float(self.status[4])
        dist = math.hypot(x - self.COP[0], z - self.COP[1])
        self.assertLess(abs(dist - 293), 15, f"not at the owner's place: {x} {z}, {dist:.0f} m from the parked police car")
        broken = re.findall(r"worldguard: broken world matrices from the game so far (\d+)", self.log)
        print(f"\n{dist:.0f} m from the parked police car; broken world matrices: {broken[-1] if broken else 0}; flat tiles {[flat_tiles(self.dir / f's{i}.png') for i in range(6)]}")
        self.assertIn("lod: a car whose wheels the game has not placed is drawn in its lowest version", self.log, "the parked police car was not met")
        self.assertFalse(broken, "broken world matrices still reached the device")
        for i in range(6):
            self.assertLess(flat_tiles(self.dir / f"s{i}.png"), 4, f"a sheet across picture s{i}")


class WorldGuard(unittest.TestCase):
    """Module worldguard (research 111) with its test switch: every 50th world matrix the game
    sets is broken the way the parked police car's wheels were. With the guard off sheets cross
    the picture (in our renderer and in the game's own, F10); with it on there are none, and the
    log counts the draws it left out. (The switch breaks any matrix, a city block's or the
    player's car's too, so with the guard on those are missing for a frame: holes, not sheets.)"""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        cls.dir, cls.log = {}, {}
        for guard in (0, 1):
            name = f"test-worldguard{guard}"
            ctl = lambda *a, n=name: subprocess.run([str(ROOT / "scripts/ctl.sh"), n, *a], capture_output=True)

            def script(run, ctl=ctl):
                time.sleep(8)
                for i in range(6): ctl("shot", f"ours{i}")
                ctl("vkr"); time.sleep(2)
                for i in range(6): ctl("shot", f"game{i}")
                ctl("vkr"); time.sleep(11)

            ini = shipped_ini().replace("[worldguard]\n", f"[worldguard]\nGuard={guard}\nTestBreak=50\n")
            drive(name, ini, 1, script=script, enter_env={"MM2_TRAFFIC": "0"})
            cls.dir[guard], cls.log[guard] = run_dir(name), fixlog(name)

    def sheets(self, guard, kind):
        """Pictures with a sheet: half or more of the upper part one flat colour (without the guard
        32 of 32 tiles; with it the test switch's broken city blocks and props are left out, and
        what shows through those holes is the plain background: up to 8 tiles were measured)."""
        return sum(flat_tiles(self.dir[guard] / f"{kind}{i}.png") >= 16 for i in range(6))

    def test_without_the_guard_sheets(self):
        self.assertIn("worldguard: TEST SWITCH ON", self.log[0])
        ours, game = self.sheets(0, "ours"), self.sheets(0, "game")
        print(f"\nwithout the guard, pictures with a sheet: ours {ours} of 6, the game's {game} of 6")
        self.assertGreater(ours + game, 0, "the broken matrices drew no sheet: the test does not show the fault")

    def test_with_the_guard_none(self):
        ours, game = self.sheets(1, "ours"), self.sheets(1, "game")
        left = re.findall(r"worldguard: broken world matrices from the game so far (\d+), draws left out (\d+)", self.log[1])
        print(f"\nwith the guard, pictures with a sheet: ours {ours}, the game's {game}; {left[-1] if left else None}")
        self.assertEqual(ours + game, 0)
        self.assertTrue(left and int(left[-1][1]) > 0, "the guard left nothing out")


class TunnelCeiling(unittest.TestCase):
    """A tunnel's ceiling takes no mirror of the surroundings (the owner, 2026-11-29: "weird
    triangles" on the ceilings, changing while driving; research 108). In the Golden Gate
    turnaround tunnel, frozen, with the physical materials switched on in the same frame: the
    ceiling stays as it was (before: 5.4 grey levels lighter, with the seams of the probe's
    views across it as diagonal triangles), while the materials are at work (their log line)."""

    NAME = "test-tunnel"
    WARP = ("-1765.3", "31.3", "-2400.6", "348")   # the owner's place: the camera at -1766.6 33.3 -2394.8, heading 168
    CEILING = "700x200+290+80"

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ctl = lambda *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), cls.NAME, *a], capture_output=True)
        game = run_dir(cls.NAME) / "game"

        def script(run):
            time.sleep(6)
            ctl("warp", *cls.WARP); time.sleep(8)
            ctl("freeze"); time.sleep(2)
            cls.status = (game / "mm2fix.status").read_text().split()
            ctl("shot", "off"); ctl("materials"); time.sleep(2); ctl("shot", "on")
            wait_stats(cls.NAME, 2)
            ctl("materials"); ctl("freeze")

        drive(cls.NAME, fast_stats(shipped_ini()) + "\n[warp]\nEnabled=1\n", 1, script=script, enter_env={"MM2_TRAFFIC": "0"})
        cls.dir, cls.log = run_dir(cls.NAME), fixlog(cls.NAME)

    def grey(self, shot):
        out = subprocess.run(["magick", str(self.dir / f"{shot}.png"), "-crop", self.CEILING, "+repage", "-colorspace", "gray",
                              "-format", "%[fx:mean*255]", "info:"], capture_output=True, text=True).stdout
        return float(out)

    def test_the_ceiling_mirrors_nothing(self):
        x, y, z = (float(v) for v in self.status[2:5])
        self.assertLess(abs(x + 1766.6) + abs(z + 2394.8), 4.0, f"not at the owner's place in the tunnel: {x} {y} {z}")
        self.assertIn("vkr: materials on in the last frame", self.log, "the materials never came on")
        off, on = self.grey("off"), self.grey("on")
        print(f"\nthe tunnel's ceiling: materials off {off:.1f}, on {on:.1f}")
        self.assertLess(abs(on - off), 1.5, "the ceiling mirrors the surroundings with the materials on")


class Materials(unittest.TestCase):
    """The physical materials ([vkr] Materials, an enhanced option, research 89). At the Golden
    Gate mark by day, paused, switched on in the same scene: the asphalt left of the pause panel
    (the view faces 18 degrees from the noon sun) gets a sheen, the metal lamp post above the
    panel mirrors the sky (bluer), and nothing burns out to white; switched off again the
    picture is the one before. Facing the evening sun the road and pavement ahead (under the
    panel) shine. At night nothing burns out either (at full strength the lamps' highlights
    turned the metal poles white, research 89). How much brighter the whole picture gets is
    printed as a measurement, not held to a limit (the owner, 2026-11-27: the effects are
    meant to change the picture)."""

    ROAD = "250x140+0+380"      # the asphalt left of the panel
    POLE = "6x20+324+5"         # the metal lamp post above the panel, its top against the sky
    EVENING_ROAD = "1280x30+0+405"   # facing the evening sun: the road and pavement ahead (under the panel, dimmed)

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        cls.dir, cls.log = {}, {}

        def back_off(run, ctl):
            ctl(run, "materials"); time.sleep(3); ctl(run, "shot", "back1")
            time.sleep(10); ctl(run, "shot", "back2")   # (about as long after back1 as back1 is after off2)

        cls.dir["day"], cls.log["day"] = paused_at_ggb("test-materials-day", shipped_ini(), "materials", extra=back_off)
        cls.dir["night"], cls.log["night"] = paused_at_ggb("test-materials-night", shipped_ini(), "materials", enter_env={"MM2_TIME": "2"})
        ctl = lambda run, *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), run, *a], capture_output=True)

        def evening(run):
            ctl(run, "warp", *GGB_EVENING_SUN); time.sleep(8)
            ctl(run, "key", "Escape"); time.sleep(3)
            ctl(run, "shot", "off1"); time.sleep(1); ctl(run, "shot", "off2")
            ctl(run, "materials"); time.sleep(3); ctl(run, "shot", "on1")
            wait_stats(run, 2)                               # a whole statistics line with it on (the game ends when this returns)

        drive("test-materials-evening", fast_stats(shipped_ini()) + "\n[warp]\nEnabled=1\n", 1, enter_env={"MM2_TIME": "1"}, script=evening)
        cls.dir["evening"], cls.log["evening"] = run_dir("test-materials-evening"), fixlog("test-materials-evening")

    def test_the_road_shines(self):
        d = self.dir["day"]
        on, off, again = (crop_mean(d / f"{s}.png", self.ROAD) for s in ("on1", "off1", "off2"))
        self.assertGreater(on / off, 1.08, f"the asphalt {on:.4f} with the materials, {off:.4f} without")
        self.assertGreater(on / off - 1, 10 * abs(again / off - 1), f"the paused scene by itself: {again / off:.4f}")

    def test_the_metal_pole_mirrors_the_sky(self):
        d = self.dir["day"]
        on, off, again = (colour_mean(d / f"{s}.png", self.POLE) for s in ("on1", "off1", "off2"))
        self.assertGreater(blueness(on), blueness(off) + 0.01, f"the pole {on} with the materials, {off} without")
        self.assertLess(abs(blueness(again) - blueness(off)), 0.003, f"the paused scene by itself: {again}")

    @staticmethod
    def burnt(png):
        """The share of the picture's pixels at (nearly) white in display values."""
        r = subprocess.run(["magick", str(png), "-colorspace", "gray", "-threshold", "97%", "-format", "%[fx:mean]", "info:"], capture_output=True, text=True)
        return float(r.stdout or "nan")

    def test_nothing_burns_out(self):
        """By day and at night no more than 0.3 % of the picture turns white that was not; the
        whole picture's brightness is printed (a measurement, research 89)."""
        for when in ("day", "night"):
            d = self.dir[when]
            on, off = self.burnt(d / "on1.png"), self.burnt(d / "off1.png")
            whole = crop_mean(d / "on1.png", "1280x960+0+0") / crop_mean(d / "off1.png", "1280x960+0+0")
            print(f"\n{when}: the whole picture {whole:.4f} times as bright; white pixels {on:.5f} with the materials, {off:.5f} without", file=sys.stderr)
            with self.subTest(when=when):
                self.assertLess(on - off, 0.003, f"{when}: white pixels {on:.5f} with the materials, {off:.5f} without")

    def test_off_again_as_before(self):
        d = self.dir["day"]
        noise = max(pixels_apart(d / "off1.png", d / "off2.png"), pixels_apart(d / "back1.png", d / "back2.png"))
        apart = pixels_apart(d / "off2.png", d / "back1.png")
        self.assertLess(apart, 2 * noise + 0.001 * 1280 * 960, f"off before and after: {apart} pixels apart; the paused scene by itself {noise}")

    def test_the_evening_sun_on_the_road(self):
        d = self.dir["evening"]
        on, off, again = (crop_mean(d / f"{s}.png", self.EVENING_ROAD) for s in ("on1", "off1", "off2"))
        self.assertGreater(on / off, 1.06, f"the road towards the evening sun {on:.4f} with the materials, {off:.4f} without")
        self.assertGreater(on / off - 1, 10 * abs(again / off - 1), f"the paused scene by itself: {again / off:.4f}")

    def test_it_ran(self):
        # (by day the option is on for only about 8 s, less than the statistics lines' 10 s: their
        # numbers are checked where it stays on; the same place at night, the evening facing the sun)
        self.assertRegex(self.log["night"], r"vkr: materials on in the last frame: shine 1\.00, the sun's share 0\.00, .*textures named metal [1-9]\d*, painted [1-9]")
        self.assertRegex(self.log["evening"], r"vkr: materials on in the last frame: shine 1\.00, the sun's share 1\.00")
        self.assertIn("vkr: materials off (modern mode only)", self.log["day"])
        for when in self.log:
            self.assertIn("vkr: materials on (modern mode only)", self.log[when])
            self.assertNotIn("EXCEPTION #", self.log[when])

class LightFade(unittest.TestCase):
    """Lights of cars fade in and out instead of popping (research 91; [vkr] LightFade, on):
    at night at the start in free roam, where traffic comes and goes, the strongest light in
    the frame it came on is a small part of what it is without fading (switched off in the
    same run), and lights are seen fading. Brake lights are not faded: they switch at once
    (research 103), and traffic braking at night shows some."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ini = (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0")
        ctl = lambda name, *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), name, *a], capture_output=True)

        def script(name):
            time.sleep(24)                     # two statistics lines with fading
            ctl(name, "lightfade"); time.sleep(24)

        drive("test-lightfade", ini, 1, script=script, enter_env={"MM2_TIME": "2"})
        cls.log = fixlog("test-lightfade")

    def test_lights_come_on_softly(self):
        lines = re.findall(r"lights fading in or out (on|off): at most (\d+) at once; the strongest light in the frame it came on ([\d.]+)", self.log)
        on = [float(x) for state, _, x in lines if state == "on"]
        off = [float(x) for state, _, x in lines if state == "off"]
        # at night the frame's 64 places are always taken; lights going out have places of
        # their own (the owner, 2026-11-27: an overtaken car's light still cut off at once)
        left = [float(x) for x in re.findall(r"lights fading in or out on: [^\n]*the strongest going out without a place ([\d.]+)", self.log)]
        self.assertTrue(left, "no count of lights going out without a place")
        self.assertLess(max(left), 2.0, f"a light going out got no place and was cut off: {left} (a beam is about 45, a lamp 35: under 2 is not seen)")
        self.assertTrue(on and off, f"statistics lines: {lines}")
        self.assertGreater(max(off), 5.0, f"without fading no light came on hard: the test saw no traffic light come ({lines})")
        self.assertLess(max(on), 0.15 * max(off), f"with fading: {on}; without: {off}")
        self.assertTrue(any(int(n) > 0 for state, n, _ in lines if state == "on"), "no light was seen fading")
        brakes = [int(x) for x in re.findall(r"not faded: brake lights, at most (\d+) in a frame", self.log)]
        self.assertTrue(brakes and max(brakes) >= 1, f"no brake light switched at once: {brakes}")
        self.assertNotIn("EXCEPTION #", self.log)


class WallShade(unittest.TestCase):
    """Research 93, the owner's choice: a wall of the city in the sun shadows' shade also takes
    the light the sunlit ground throws at it, so it is lighter and less blue than the ground's
    shade. On the boulevard (from the cruise start, paused), sun shadows on against off: the
    building on the left (its light baked by the game) kept 0.603 of its red and 0.786 of its
    blue without it, 0.729 and 0.826 with it."""

    STREET = ("22", "2", "146", "0")   # the boulevard among traffic (a turn of 0 from the cruise start)
    WALL = "90x250+0+60"                # the building on the left, in the shade

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        cls.dir, cls.log = paused_at_ggb("test-wallshade", shipped_ini(), "shadows", warp=cls.STREET)

    def mean(self, name, box, channel):
        return float(subprocess.run(["magick", str(self.dir / f"{name}.png"), "-crop", box, "+repage", "-format", f"%[fx:mean.{channel}]", "info:"],
                                    capture_output=True, text=True).stdout or "nan")

    def test_the_wall_keeps_more_of_its_light(self):
        # (off1: the shadows as shipped, on; on1: after the switch, off)
        red, blue = (self.mean("off1", self.WALL, c) / self.mean("on1", self.WALL, c) for c in ("r", "b"))
        self.assertTrue(0.67 < red < 0.97, f"the wall in the shade keeps {red:.3f} of its red")   # (without the term 0.603, with it 0.729)
        self.assertLess(blue - red, 0.14, f"the wall's shade too blue: red {red:.3f}, blue {blue:.3f}")   # (without 0.18, with 0.10)

    def test_no_fault(self):
        self.assertNotIn("EXCEPTION #", self.log)
        self.assertNotIn("STATE NOT REPRODUCED", self.log)



class KeptCasters(unittest.TestCase):
    """The kept shadow casters (research 49) must not cast a street's other version onto it
    (research 94; the owner, 2026-11-27: "street parts just completely shaded although they
    are in the broad daylight", right at the Golden Gate mark and in the Marina). The game
    draws each block of the city in a version by distance; seen from the mark, the cross
    street ahead of the spot below was kept in a coarser one, and standing there, that kept
    version cast a blue shade over the street: red 0.80 of its light with the shadows off.
    Paused at the spot after the mark, shadows on against off."""

    SPOT = ("-1533.3", "21.5", "-405.6", "27")   # the Marina, a turn from the mark's heading 42 to 69 (the owner's view)
    CROSS = "200x50+40+540"                       # the cross street ahead, left of the pause panel

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ctl = lambda run, *a: subprocess.run([str(ROOT / "scripts/ctl.sh"), run, *a], capture_output=True)

        def script(run):
            ctl(run, "warp", *GGB_WARP); time.sleep(12)
            ctl(run, "warp", *cls.SPOT); time.sleep(8)
            ctl(run, "key", "Escape"); time.sleep(3)
            ctl(run, "shot", "shaded"); ctl(run, "shadows"); time.sleep(3); ctl(run, "shot", "unshaded"); ctl(run, "shadows")
            wait_stats(run, 2)   # (two statistics lines)

        drive("test-keptcasters", fast_stats(shipped_ini()) + "\n[warp]\nEnabled=1\n", 1, script=script)
        cls.dir, cls.log = run_dir("test-keptcasters"), fixlog("test-keptcasters")

    def red(self, name):
        return float(subprocess.run(["magick", str(self.dir / f"{name}.png"), "-crop", self.CROSS, "+repage", "-format", "%[fx:mean.r]", "info:"],
                                    capture_output=True, text=True).stdout or "nan")

    def test_the_street_is_not_shaded(self):
        ratio = self.red("shaded") / self.red("unshaded")
        self.assertGreater(ratio, 0.95, f"the cross street keeps {ratio:.3f} of its red with the shadows on")

    def test_kept_pieces_still_cast(self):
        kept = re.findall(r"shadow casters kept: (\d+) pieces of the city \(\d+ vertices\), (\d+) of them drawn in place", self.log)
        self.assertTrue(kept and int(kept[-1][0]) > 1000 and max(int(d) for _, d in kept) > 100, f"kept, drawn in place: {kept}")

    def test_other_versions_left_out(self):
        left = [int(n) for n in re.findall(r"(\d+) left out: their block drawn in another version", self.log)]
        self.assertTrue(left and max(left) > 0, f"pieces of another version left out: {left}")

    def test_no_fault(self):
        self.assertNotIn("EXCEPTION #", self.log)



if __name__ == "__main__":
    unittest.main()
