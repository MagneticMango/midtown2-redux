"""Level 2, smoke: one headless start of the game with our DLL (about 1.5 minutes).

Xvfb with software rendering, nothing on the desktop. Shows that the launcher gets the DLL
into the game, every module installs against the real exe, and the game reaches its main
menu and keeps drawing. Says nothing about races, frame rates or the real GPU."""
import re
import subprocess
import time
import unittest

from common import ROOT, TestIni, fixlog, modules_in_source, need_free_machine, run_dir, start_game, wait_game_gone

NAME = "test-smoke"
RUN_SECONDS = 75


class Smoke(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        need_free_machine()
        # the settings a player gets (packaging/mm2fix.ini: full window, HUD, our renderer), plus the crash record's self-test
        with TestIni((ROOT / "packaging/mm2fix.ini").read_text() + "\n[crashlog]\nSelfTest=1\n"):
            proc = start_game(NAME, RUN_SECONDS, display="xvfb")
            deadline = time.time() + RUN_SECONDS - 12
            while time.time() < deadline and "Just before GameLoop" not in fixlog(NAME):
                time.sleep(2)
            cls.menu_after = RUN_SECONDS - 12 - (deadline - time.time())
            time.sleep(8)   # let it draw the menu for a while
            cls.frames_mid = cls.frames()
            subprocess.run([str(ROOT / "scripts/ctl.sh"), NAME, "shot", "menu"], capture_output=True)
            time.sleep(3)
            cls.frames_late = cls.frames()
            proc.wait(timeout=RUN_SECONDS + 120)
            wait_game_gone()
        cls.log = fixlog(NAME)

    @staticmethod
    def frames():
        p = run_dir(NAME) / "game/mm2fix.status"
        try:
            return int(p.read_text().split()[1])
        except (OSError, IndexError, ValueError):
            return -1

    def test_build_recognised(self):
        self.assertIn("game build 3393 recognised", self.log)

    def test_modules_switch_as_configured(self):
        for name, (_, _, default_on) in modules_in_source().items():
            # the shipped settings switch these on over the code's default (test aids stay off)
            want = "on" if default_on or name in ("display", "hud", "vkr", "scene") else "off"
            with self.subTest(module=name):
                self.assertRegex(self.log, rf"module {name}: {want}\b")

    def test_no_patch_refused(self):
        bad = [line for line in self.log.splitlines() if re.search(r"unexpected (code|bytes)|not patch|not installed", line)]
        self.assertEqual(bad, [])

    def test_patches_report_in(self):
        for line in ("cpuspeed: measurement at", "traffic: leaving the map at a road's end checks", "heap: game heap set to 256 MB"):
            with self.subTest(line=line):
                self.assertIn(line, self.log)

    def test_menu_reached(self):
        self.assertIn("Just before GameLoop", self.log, f"no menu within {RUN_SECONDS - 12} s")

    def test_keeps_drawing(self):
        self.assertGreater(self.frames_mid, 0, "no frames counted (mm2fix.status)")
        self.assertGreater(self.frames_late, self.frames_mid, "frame counter stopped")

    def test_exceptions_are_recorded_and_there_was_none(self):
        """One exception is raised on purpose at start ([crashlog] SelfTest=1): its record shows
        that the crash record works, which every "no EXCEPTION record" of the other tests rests on."""
        self.assertIn("crashlog: self-test: the record above was raised on purpose", self.log)
        self.assertRegex(self.log, r"EXCEPTION #1 code=c0000005[^\n]*\n[^\n]*read of address 00000024")
        self.assertIn("walk over unreadable memory ended, 2 reads refused, 1 exception so far", self.log)
        self.assertEqual(self.log.count("EXCEPTION #"), 1, "an exception besides the test's own")

    def test_screenshot_shows_something(self):
        shot = run_dir(NAME) / "menu.png"
        self.assertTrue(shot.exists(), "no screenshot")
        r = subprocess.run(["magick", str(shot), "-format", "%[fx:standard_deviation]", "info:"], capture_output=True, text=True)
        self.assertGreater(float(r.stdout or 0), 0.02, "the picture is one flat colour")


if __name__ == "__main__":
    unittest.main()


class NoVulkan(unittest.TestCase):
    """The shipped settings switch our renderer on for every player. On a machine without
    Vulkan the game's own picture must stay (the kit's readme says so). Here: the same
    start with no Vulkan driver to be found."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        name = "test-smoke-novk"
        with TestIni((ROOT / "packaging/mm2fix.ini").read_text()):
            proc = start_game(name, 60, display="xvfb", game_env={"VK_DRIVER_FILES": "/nonexistent", "VK_ICD_FILENAMES": "/nonexistent", "VK_ADD_DRIVER_FILES": ""})
            deadline = time.time() + 48
            while time.time() < deadline and "Just before GameLoop" not in fixlog(name):
                time.sleep(2)
            time.sleep(8)
            cls.frames_mid = cls.frames(name)
            time.sleep(3)
            cls.frames_late = cls.frames(name)
            proc.wait(timeout=180)
            wait_game_gone()
        cls.log = fixlog(name)

    @staticmethod
    def frames(name):
        try:
            return int((run_dir(name) / "game/mm2fix.status").read_text().split()[1])
        except (OSError, IndexError, ValueError):
            return -1

    def test_the_game_draws_by_itself(self):
        self.assertIn("module vkr: on", self.log)
        self.assertNotIn("vkr: Vulkan on", self.log, "a Vulkan driver was found after all: the test shows nothing")
        self.assertIn("vkr: renderer not available, the game draws by itself", self.log)
        self.assertNotIn("EXCEPTION #", self.log)
        self.assertGreater(self.frames_mid, 0, "no frames counted")
        self.assertGreater(self.frames_late, self.frames_mid, "the frame counter stopped")
