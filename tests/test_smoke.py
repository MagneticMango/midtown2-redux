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
            want = "on" if default_on or name in ("display", "hud", "vkr", "scene", "lod") else "off"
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

    def test_without_a_saved_file_the_shipped_settings_hold(self):
        """(Class SavedSettings is the other half: a saved file wins.)"""
        self.assertIn("vkr: starts in the modern look; parts switched on: shadows 1, ambient occlusion 1, reflections 1, night lights 1, window glass 1, ground detail 1", self.log)
        self.assertNotIn("saved settings read", self.log)

    def test_per_draw_timing_by_the_cycle_counter(self):
        """Research 76: the capture times its draws with the processor's cycle counter, not the
        system clock (a crossing into the system under Wine: 114 ns a read, three per draw). The
        line also says where our DLL is, which scripts/cpu-funcs.sh needs."""
        m = re.search(r"vkr: one clock read costs (\d+) ns \(check \d\); per-draw timing by the cycle counter at (\d+) MHz; our DLL is at ([0-9A-Fa-f]+)", self.log)
        self.assertIsNotNone(m, "no clock line")
        self.assertGreater(int(m.group(2)), 100, "the cycle counter's rate was not measured")
        self.assertNotEqual(int(m.group(3), 16), 0)

    def test_screenshot_shows_something(self):
        shot = run_dir(NAME) / "menu.png"
        self.assertTrue(shot.exists(), "no screenshot")
        r = subprocess.run(["magick", str(shot), "-format", "%[fx:standard_deviation]", "info:"], capture_output=True, text=True)
        self.assertGreater(float(r.stdout or 0), 0.02, "the picture is one flat colour")


if __name__ == "__main__":
    unittest.main()


class SavedSettings(unittest.TestCase):
    """What the player saved in the menu (mm2fix-graphics.ini beside the game) wins over
    mm2fix.ini at the next start. Here: the shipped settings (the modern look and its parts
    on) with a saved file that has the modern look and sun shadows off."""

    @classmethod
    def setUpClass(cls):
        need_free_machine()
        name = "test-smoke-saved"
        saved = ROOT / "work/test-saved-graphics.ini"
        saved.write_text("[vkr]\nModern=0\nShadows=0\nReflections=1\nShadowStrength=70\n")
        try:
            with TestIni((ROOT / "packaging/mm2fix.ini").read_text()):
                proc = start_game(name, 45, display="xvfb", game_env={"MM2_GRAPHICS_INI": str(saved)})
                proc.wait(timeout=180)
                wait_game_gone()
        finally:
            saved.unlink(missing_ok=True)
        cls.log = fixlog(name)

    def test_the_saved_settings_win(self):
        self.assertIn("vkr: menu: 4 saved settings read", self.log)
        self.assertIn("vkr: starts in the original look; parts switched on: shadows 0, ambient occlusion 1, reflections 1, night lights 1, window glass 1, ground detail 1", self.log)
