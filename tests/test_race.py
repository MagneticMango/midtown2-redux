"""Level 3, race: drives in free roam on the real GPU (about 10 minutes, on demand).

A frame-capped gamescope window on the desktop, the owner's settings (maximum detail and
densities, display and HUD scaling), no police. Each class is one game start."""
import os
import shutil
import re
import subprocess
import threading
import time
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
    """The settings a player gets (packaging/mm2fix.ini, unchanged but for the pad's
    automatic set-up, which would take the keys from the driver): until research 63 no
    test ran them. Our renderer draws the original look; nothing of the modern look runs
    and module scene does not have blocks out of sight drawn. Then, as a player would in
    the menu, the modern look and every part of it are switched on one after another,
    from "off at the start": each must come on. (The first version of this test switched
    on shadows alone and missed that window glass and pavement joints never came on.)"""

    PARTS = ("shadows", "ao", "reflections", "lights", "detail", "ground")   # the switch files of scripts/ctl.sh

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        ini = (ROOT / "packaging/mm2fix.ini").read_text().replace("AutoSetup=1", "AutoSetup=0")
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

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        if not os.environ.get("MM2_VK_LAYERS"):
            raise AssertionError("NOT RUN: MM2_VK_LAYERS is not set (run inside `nix develop`)")
        cls.out = run_dir("test-validation") / "validation.log"
        cls.out.parent.mkdir(parents=True, exist_ok=True)
        cls.out.unlink(missing_ok=True)
        cls.line = drive("test-validation", OWNER_INI + "[vkr]\nEnabled=1\nModern=1\nTestInvalid=1\n[scene]\nEnabled=1\n", 1,
                         enter_env={"MM2_TIME": "2", "MM2_WEATHER": "3"}, game_env={"MM2_VALIDATE": str(cls.out)})
        cls.log = fixlog("test-validation")
        cls.text = cls.out.read_text(errors="replace") if cls.out.exists() else None

    def test_the_layer_was_loaded(self):
        """One invalid call is made on purpose ([vkr] TestInvalid=1): the layer must report it.
        An empty file would otherwise read as "clean" when the layer was never loaded."""
        self.assertIsNotNone(self.text, "the validation layer wrote no file: it was not loaded")
        self.assertIn("one invalid call made on purpose", self.log)
        self.assertIn(self.ON_PURPOSE, self.text, "the layer did not report the invalid call made on purpose: it does not listen to the game")
        self.assertGreaterEqual(self.log.count("reflections drawn"), 2, "the modern mode did not run")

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


if __name__ == "__main__":
    unittest.main()
