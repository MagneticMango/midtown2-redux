"""Level 1, static: seconds, no game run. Run after every change (scripts/test.sh).

What it guards: the build, that every code patch still matches the bytes of the supported
exe, that the module table, settings file, map and scripts hang together, and that no
game file can slip into the repository."""
import os
import random
import configparser
import json
import py_compile
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from common import ROOT, Exe, GAME_EXE, SUPPORTED_EXE_SHA256, game_defines, module_sources, modules_in_source, need_game, sha256


def git_files():
    return subprocess.run(["git", "-C", str(ROOT), "ls-files"], capture_output=True, text=True, check=True).stdout.split("\n")


class Build(unittest.TestCase):
    def test_builds_without_warnings(self):
        if not shutil.which("i686-w64-mingw32-gcc"):
            self.skipTest("cross compiler not on PATH: run inside `nix develop`")
        r = subprocess.run([str(ROOT / "scripts/build.sh")], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr[-3000:])
        warnings = [line for line in r.stderr.splitlines() if "warning:" in line]
        self.assertEqual(warnings, [], "compiler warnings")
        for name in ("mm2fix.dll", "mm2launch.exe", "dinput.dll"):
            self.assertTrue((ROOT / "build" / name).exists(), name)


class SupportedInput(unittest.TestCase):
    def test_exe_is_the_supported_build(self):
        need_game()
        self.assertEqual(sha256(GAME_EXE), SUPPORTED_EXE_SHA256)

    def test_hash_matches_the_docs_and_installers(self):
        self.assertIn(SUPPORTED_EXE_SHA256, (ROOT / "docs/research.md").read_text())
        for name in ("install.sh", "install.bat"):
            self.assertIn(SUPPORTED_EXE_SHA256, (ROOT / "packaging" / name).read_text().lower(), name)

    def test_build_string_where_the_dll_checks_it(self):
        need_game()
        want = re.search(r'#define GAME_BUILD_STRING\s+"([^"]+)"', (ROOT / "src/core/game.h").read_text())[1].encode()
        self.assertEqual(Exe().read(game_defines()["GAME_BUILD_STRING_ADDR"], len(want)), want)


class PatchSites(unittest.TestCase):
    """Every `expect[]` array in a module is the original code at the address it patches.
    A mismatch here would make the module refuse to install in the game."""

    def sites(self):
        defines = game_defines()
        found = []
        for f in module_sources():
            lines = f.read_text().splitlines()
            for i, line in enumerate(lines):
                m = re.search(r"expect\w*\[[^\]]*\]\s*=\s*\{([^}]*)\}", line)
                if not m:
                    continue
                want = bytes(int(x, 0) for x in m[1].replace(" ", "").split(",") if x)
                # the address: a GAME_ macro (not the array's size) in the lines around it
                near = " ".join(lines[max(0, i - 2):i + 4]).replace(line, re.sub(r"expect\w*\[[^\]]*\]", "", line))
                same_line = re.sub(r"expect\w*\[[^\]]*\]", "", line)
                names = [n for n in re.findall(r"GAME_\w+", same_line) + re.findall(r"GAME_\w+", near) if n in defines and defines[n] >= 0x400000]
                self.assertTrue(names, f"{f.name}:{i + 1}: no address macro next to expect[]")
                found.append((f.name, names[0], defines[names[0]], want))
        return found

    def unchecked(self):
        """How many lines declare an array of expected bytes, however it is named or laid out."""
        n = 0
        for f in module_sources():
            n += sum(1 for line in f.read_text().splitlines() if re.search(r"\bBYTE\s+\w*expect\w*\s*\[[^=]*=\s*\{", line))
        return n

    def test_expected_bytes_are_in_the_exe(self):
        need_game()
        exe = Exe()
        sites = self.sites()
        self.assertGreaterEqual(len(sites), 6)
        self.assertEqual(self.unchecked(), len(sites), "an expect...[] array the pattern above does not read: its bytes are not compared")
        for fname, macro, va, want in sites:
            with self.subTest(module=fname, site=macro):
                self.assertEqual(exe.section_of(va), ".text", f"{macro} = {va:#x} is not in the code section")
                self.assertEqual(exe.read(va, len(want)).hex(), want.hex())

    def test_addresses_lie_in_the_image(self):
        need_game()
        exe = Exe()
        for name, va in game_defines().items():
            if va < 0x400000:
                continue   # offsets, sizes, flags
            with self.subTest(name=name):
                section = exe.section_of(va)
                self.assertIsNotNone(section, f"{name} = {va:#x} is outside the exe")
                if name.endswith(("_FN", "_CALL", "_CALL_ADDR", "_PUSH")):
                    self.assertEqual(section, ".text", f"{name} = {va:#x}")

    def test_traffic_call_targets(self):
        """The two calls the traffic module replaces go to the functions it calls itself."""
        need_game()
        exe, d = Exe(), game_defines()
        site = d["GAME_AICAR_DESPAWN_LEAVE_CALL"]
        code = exe.read(site, 12)
        rel1 = int.from_bytes(code[1:5], "little", signed=True)
        rel2 = int.from_bytes(code[8:12], "little", signed=True)
        self.assertEqual(site + 5 + rel1, d["GAME_AIMAP_INTERSECTION_FN"])
        self.assertEqual(site + 12 + rel2, d["GAME_INTERSECTION_REMOVE_CAR_FN"])


class Modules(unittest.TestCase):
    def test_every_module_is_in_the_table(self):
        main = (ROOT / "src/core/main.c").read_text()
        header = (ROOT / "src/core/mm2fix.h").read_text()
        table = main[main.index("modules[] = {"):main.index("#define NMODULES")]
        mods = modules_in_source()
        self.assertGreaterEqual(len(mods), 15)
        for name, (fname, symbol, _) in mods.items():
            with self.subTest(module=name):
                self.assertIn(f"&{symbol}", table, f"{fname}: not in the table in core/main.c")
                self.assertRegex(header, rf"\b{symbol}\b", f"{fname}: not declared in mm2fix.h")
        self.assertEqual(len(re.findall(r"&mod_\w+", table)), len(set(re.findall(r"&mod_\w+", table))), "module listed twice")

    def test_test_aids_are_off_by_default(self):
        mods = modules_in_source()
        for name in ("hitch", "where", "vkr", "scene", "warp", "d3dtrace"):
            self.assertEqual(mods[name][2], 0, f"{name} must be off by default")

    def test_shipped_settings_name_real_modules(self):
        ini = configparser.ConfigParser(strict=True)
        ini.read_string((ROOT / "packaging/mm2fix.ini").read_text())
        known = set(modules_in_source()) | {"wine"}
        self.assertEqual(set(ini.sections()) - known, set(), "sections for modules that do not exist")
        for name in ("hitch", "warp"):   # test aids have no place in a player's settings file
            self.assertNotIn(name, ini.sections())
        self.assertEqual(ini.get("wine", "NoMusic", fallback="1"), "1", "music off under Wine: Wine plays none of the game's music (research 81)")
        for key in ("Guard", "TestOnRoad", "LogAll", "LaneGuard", "TestBreakLane", "CheckLanes"):
            self.assertFalse(ini.has_option("traffic", key), f"[traffic] {key} is a test switch")
        self.assertFalse(ini.has_option("vkr", "TestRename"), "[vkr] TestRename is a test switch")
        self.assertFalse(ini.has_option("vkr", "TestKeyAlways"), "[vkr] TestKeyAlways is a test switch")
        self.assertFalse(ini.has_option("vkr", "TestStatsEvery"), "[vkr] TestStatsEvery is a test switch")
        self.assertFalse(ini.has_option("vkr", "DumpTextures"), "[vkr] DumpTextures is a diagnostic")
        self.assertFalse(ini.has_option("scene", "TestGuard"), "[scene] TestGuard is a test switch")
        for key in ("Guard", "TestBandFails", "TestNoPerformance", "TestClone"):
            self.assertFalse(ini.has_option("music", key), f"[music] {key} is a test switch")


class Map(unittest.TestCase):
    def rows(self):
        lines = (ROOT / "map/manual.tsv").read_text().splitlines()
        self.assertEqual(lines[0].split("\t"), ["addr", "name", "note"])
        return [line.split("\t") for line in lines[1:] if line.strip()]

    def test_manual_entries_are_well_formed(self):
        seen = {}
        for row in self.rows():
            with self.subTest(row=row[0]):
                self.assertEqual(len(row), 3, "addr, name, note separated by tabs")
                self.assertRegex(row[0], r"^[0-9a-f]{8}$")
                self.assertTrue(row[1] and row[2].strip(), "name and a note on how it is known")
                self.assertNotIn(row[0], seen, f"address listed twice ({seen.get(row[0])})")
                seen[row[0]] = row[1]

    def test_manual_addresses_lie_in_the_image(self):
        need_game()
        exe = Exe()
        for row in self.rows():
            with self.subTest(row=row[0]):
                self.assertIsNotNone(exe.section_of(int(row[0], 16)), row[1])

    def test_generated_map_has_every_manual_name(self):
        text = (ROOT / "map/functions.tsv").read_text()
        missing = [r[1] for r in self.rows() if not r[2].startswith("data:") and f"{r[0]}\t" not in text]
        self.assertEqual(missing, [], "run tools/buildmap.py")


class ShippedSettings(unittest.TestCase):
    """packaging/mm2fix.ini, as a player gets it (the owner, 2026-11-24): full window, enlarged
    HUD, our renderer and the modern look with every part on; the player switches off in
    the menu what they do not want. mm2fix-original.ini: the look and all its parts off."""

    PARTS = ("Shadows", "AmbientOcclusion", "Reflections", "Lights", "Headlights", "Detail", "Ground", "Plants")

    @staticmethod
    def read(text):
        ini = configparser.ConfigParser(strict=True)
        ini.optionxform = str
        ini.read_string(text)
        return ini

    def test_defaults(self):
        ini = self.read((ROOT / "packaging/mm2fix.ini").read_text())
        for section in ("display", "hud", "vkr", "scene", "lod"):
            self.assertEqual(ini[section]["Enabled"], "1", f"[{section}]")
        self.assertEqual(ini["vkr"]["Modern"], "1")
        for part in self.PARTS:
            self.assertEqual(ini["vkr"][part], "1", part)
        self.assertEqual(ini["vkr"]["ReflectionStrength"], "70")
        for strength in ("ShadowStrength", "AoStrength", "ReflectionStrength", "LightStrength", "HeadlightStrength", "GroundDetail", "Joints", "Wind", "Relief"):
            self.assertGreater(int(ini["vkr"][strength]), 0, f"{strength}: a part switched on in the menu must show something")

    def test_every_menu_line_is_a_documented_setting(self):
        """The menu's keys (vkr_settings.inc) are the keys of [vkr] in the shipped file: each has a default and a comment there."""
        text = (ROOT / "src/modules/vkr_settings.inc").read_text()
        found = re.findall(r'\{ "[^"]+", MENU_(?:SWITCH|PERCENT|CM|CHOICE), &[\w.]+, "(\w+)"(?:, -?\d+, -?\d+, "(\w+)")?', text)
        keys = [k for k, _ in found]
        self.assertGreaterEqual(len(keys), 20)
        ini = self.read((ROOT / "packaging/mm2fix.ini").read_text())
        self.assertEqual([f"[{s or 'vkr'}] {k}" for k, s in found if k not in ini[s or "vkr"]], [])
        self.assertIn(("MaxFps", "display"), found, "the frame limit's line is saved as [display] MaxFps")
        # the race's size (research 106): saved as [display] Width and Height, the keys of mm2fix.ini
        sizes = re.findall(r'\{ "[^"]+", MENU_SIZE, \w+, "(\w+)", 0, 0, "(\w+)", "(\w+)"', text)
        self.assertEqual(sizes, [("Width", "display", "Height")])
        self.assertIn("Width", ini["display"]); self.assertIn("Height", ini["display"])
        self.assertEqual([p for p in self.PARTS if p not in keys], [], "a part of the look without a line in the menu")

    def test_menu_texts_can_be_drawn(self):
        """Every text of the F9 menu (labels, choice names, notes, the notice in vkr.c) uses only
        the letters the menu's font has (vkr_menu.c g_chars) and fits the panel's two columns
        (46 + 46 letters wide, less the margins: 90)."""
        chars = set(re.search(r'g_chars\[\] = "([^"]*)"', (ROOT / "src/modules/vkr_menu.c").read_text()).group(1))
        settings = (ROOT / "src/modules/vkr_settings.inc").read_text()
        texts = re.findall(r'\{ "([^"]+)", MENU_', settings)
        texts += [t for names in re.findall(r'static const char \*const \w+\[\] = \{([^}]*)\}', settings) for t in re.findall(r'"([^"]*)"', names)]
        texts += re.findall(r'"([A-Z][A-Z0-9 :.%+/()<>,-]{8,})", \d\s*\}', settings)   # the lines' notes
        vkr = (ROOT / "src/modules/vkr.c").read_text()
        texts += [t for t in re.findall(r'"([A-Z][A-Z0-9 :.%+/()<>,-]{20,})"', vkr)]
        self.assertTrue(any("MM2FIX.INI" in t for t in texts), "the resolution line's note was not found")
        self.assertTrue(any("RESTART THE GAME" in t for t in texts), "the notice was not found")
        for t in texts:
            with self.subTest(text=t):
                self.assertEqual(set(t) - chars, set(), "letters the menu's font has not")
                self.assertLessEqual(len(t), 90)

    def test_picture_defaults(self):
        """Edge smoothing 2 samples as shipped and in the code (the owner, 2026-11-29; 4 before),
        texture filtering 16; the race at the screen's size."""
        ini = self.read((ROOT / "packaging/mm2fix.ini").read_text())
        self.assertEqual((ini["vkr"]["Msaa"], ini["vkr"]["Anisotropy"]), ("2", "16"))
        self.assertEqual((ini["display"]["Width"], ini["display"]["Height"]), ("0", "0"))
        text = (ROOT / "src/modules/vkr_settings.inc").read_text()
        self.assertIn('cfg_int("vkr", "Msaa", 2)', text)
        self.assertIn('cfg_int("vkr", "Anisotropy", 16)', text)

    def enhanced_switches(self):
        text = (ROOT / "src/modules/vkr_settings.inc").read_text()
        after = text[text.index(", MENU_COLUMN,"):]
        return [key for kind, key in re.findall(r'\{ "[^"]+", MENU_(SWITCH|PERCENT|CM), &\w+, "(\w+)"', after[:after.index("};")]) if kind == "SWITCH"]

    def test_enhanced_options_ship_on(self):
        """The F9 menu's Enhanced options column (the lines after its MENU_COLUMN in vkr_settings.inc): each
        switch is on in the shipped file (the owner, 2026-11-30, for 0.9.1; until then off), and
        each line is a documented setting there. In the code they stay off: a setting missing
        from an older mm2fix.ini keeps the effect off."""
        text = (ROOT / "src/modules/vkr_settings.inc").read_text()
        after = text[text.index(", MENU_COLUMN,"):]
        lines = re.findall(r'\{ "[^"]+", MENU_(SWITCH|PERCENT|CM), &\w+, "(\w+)"', after[:after.index("};")])
        self.assertTrue(lines, "no Enhanced options column")
        ini = self.read((ROOT / "packaging/mm2fix.ini").read_text())
        for kind, key in lines:
            self.assertIn(key, ini["vkr"], key)
            if kind == "SWITCH":
                self.assertEqual(ini["vkr"][key], "1", f"{key}: an enhanced option ships on")
                self.assertRegex(text, r'cfg_int\("vkr", "' + key + r'", 0\)', f"{key}: off in the code")

    def test_original_preset(self):
        r = subprocess.run(["sh", str(ROOT / "scripts/original-ini.sh"), str(ROOT / "packaging/mm2fix.ini")], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        ini = self.read(r.stdout)
        self.assertEqual(ini["vkr"]["Enabled"], "1")
        enhanced = tuple(self.enhanced_switches())
        for key in ("Modern",) + self.PARTS + enhanced:
            self.assertEqual(ini["vkr"][key], "0", key)
        base = self.read((ROOT / "packaging/mm2fix.ini").read_text())
        differ = {k for k in base["vkr"] if base["vkr"][k] != ini["vkr"][k]}
        self.assertEqual(differ, {"Modern"} | set(self.PARTS) | set(enhanced), "the preset differs from the shipped file in more than the switches")


class Shaders(unittest.TestCase):
    """The rules for shaders (CLAUDE.md, how we work, 5), as far as reading can check them.
    They exist because of two faults the owner found on a second graphics card (research
    61, 62) and one found far from the world's origin (the first grass blades)."""

    def sources(self):
        return {f.name: re.sub(r"//[^\n]*", "", f.read_text()) for f in sorted((ROOT / "src/vkr/shaders").glob("*.*"))}

    def test_water_keeps_its_colour_depth_and_chop(self):
        """The water of the modern look (research 107, the owner's choices A and D2): the game's own
        colour (no fixed blue-green mixed in), the depth and the finer chop switched on. The chop
        has no picture test (a still of moving water measured it unreliably), so this reads it."""
        frag = self.sources()["modern.frag"]
        for name in ("WATER_CHOP", "WATER_GLOW", "WATER_DEPTH"):
            with self.subTest(name=name):
                self.assertRegex(frag, rf"#define {name} 1\.0\b")
        self.assertIn("vec3 hue = lit;", frag)
        self.assertIn("t * sqrt(9.81 * cfreq)", frag, "the chop's trains no longer run at the speed of deep-water waves")
        self.assertNotIn("vec3(0.10, 0.42, 0.48)", frag, "the fixed blue-green is back in the water's colour")

    def test_no_sine_hash(self):
        """fract(sin(x) * large) runs out of digits for large x and differs between graphics cards."""
        for name, text in self.sources().items():
            with self.subTest(shader=name):
                self.assertNotRegex(text, r"fract\s*\(\s*sin\s*\(", "a sine-based hash: use a whole-number hash")

    def test_calls_the_validation_test_leaves_out_are_not_ours(self):
        """race -k Validation ignores messages about two Vulkan functions on the ground that our
        renderer never calls them. That must stay true."""
        files = sorted((ROOT / "src/vkr").glob("*.c")) + sorted((ROOT / "src/vkr").glob("*.inc"))
        self.assertTrue(any(f.name == "vkr_vk.c" for f in files))
        for f in files:
            for name in ("MapMemory2", "FlushMappedMemoryRanges"):
                self.assertNotIn(name, f.read_text(), f.name)

    def test_renderer_files_stay_readable(self):
        """How we work, rule 11: files of our renderer stay under about 800 lines."""
        for f in sorted((ROOT / "src/vkr").glob("*.[ch]")) + sorted((ROOT / "src/vkr").glob("*.inc")):
            with self.subTest(file=f.name):
                self.assertLess(f.read_text().count("\n"), 850, f.name)

    def test_nothing_hidden_in_the_world_matrix(self):
        """The seam (vkr.h) has a field for what it carries: the module does not write values
        of its own into a draw's world matrix (it did for the plants' foot and height)."""
        for f in module_sources():
            if f.name.startswith("vkr"):
                self.assertNotRegex(f.read_text(), r"->world\[\d+\]\s*=[^=]", f.name)

    def test_the_lights_block_has_the_seams_size(self):
        """modern.frag's block of lights at places holds as many as the seam sends
        (VKR_MAX_LOCAL_LIGHTS: the frame's own lights and room for those going out, research 91)."""
        n = re.search(r"#define VKR_MAX_LOCAL_LIGHTS (\d+)", (ROOT / "src/vkr/vkr.h").read_text())[1]
        block = re.search(r"uniform Local \{(.*?)\} lc;", (ROOT / "src/vkr/shaders/modern.frag").read_text(), re.S)[1]
        self.assertEqual(re.findall(r"vec4 (\w+)\[(\d+)\];", block), [(f, n) for f in ("pos", "col", "dir", "ext")])

    def test_the_sky_mirrors_its_tested_logic(self):
        """modern.frag works out the sky as src/vkr/sky.h does (research 88), which the host
        test checks: the constants written out in both must be the same."""
        head, frag = (ROOT / "src/vkr/sky.h").read_text(), (ROOT / "src/vkr/shaders/modern.frag").read_text()
        sat = re.search(r"#define SKY_SATURATION ([\d.]+)f", head)[1]
        self.assertIn(f"(rgb - Y) * {sat}, vec3(0.0)); // SKY_SATURATION", frag)
        self.assertIn("if (ct < 0.02f) ct = 0.02f;", head)
        self.assertIn("exp(k.y / max(ct, 0.02))", frag)
        for m in ("3.2406, -0.9689, 0.0557, -1.5372, 1.8758, -0.2040, -0.4986, 0.0415, 1.0570",):
            self.assertIn(m, frag)
        for c in ("3.2406f * X - 1.5372f * Y - 0.4986f * Z", "-0.9689f * X + 1.8758f * Y + 0.0415f * Z", "0.0557f * X - 0.2040f * Y + 1.0570f * Z"):
            self.assertIn(c, head)
        self.assertIn("1.0 - smoothstep(0.0, 0.3, max(v.y, 0.0))", frag)
        self.assertIn("1.0f - sky_smooth(0.0f, 0.3f,", head)
        # research 92: the sky's shape around the game's colour
        low, high = (re.search(rf"#define {n} ([\d.]+)f", head)[1] for n in ("SKY_SHAPE_LOW", "SKY_SHAPE_HIGH"))
        up, side = (re.search(rf"#define {n} ([\d.]+)f", head)[1] for n in ("SKY_REF_UP", "SKY_REF_SIDE"))
        self.assertIn(f"clamp(dot(sky_clear(v), vec3(0.2126, 0.7152, 0.0722)) / b, {low}, {high}) : 1.0; // SKY_SHAPE_LOW, SKY_SHAPE_HIGH", frag)
        self.assertIn(f"vec3(side.x * {side}, {up}, side.y * {side}); // SKY_REF_SIDE, SKY_REF_UP", frag)
        self.assertNotIn("haze_path", frag, "the haze was dropped (research 95)")

    def test_the_fog_mirrors_its_tested_logic(self):
        """modern.frag reshapes the game's fog as src/vkr/fog.h's fog_seen does (research 95),
        which the host test checks: the constants written out in both must be the same."""
        head, frag = (ROOT / "src/vkr/fog.h").read_text(), (ROOT / "src/vkr/shaders/modern.frag").read_text()
        late, ground, thin, end = (re.search(rf"#define {n} ([\d.]+)f", head)[1] for n in ("FOG_LATE", "FOG_GROUND", "FOG_THIN", "FOG_END_FROM"))
        self.assertIn(f"float late = pow(f, 1.0 + {late} * fr.enh[3].x); // FOG_LATE", frag)
        self.assertIn(f"float low = exp(-max(y - {ground}, 0.0) / {thin}); // FOG_GROUND, FOG_THIN", frag)
        self.assertIn(f"return 1.0 - clamp(max(h, smoothstep({end}, 1.0, f)), 0.0, 1.0); // FOG_END_FROM", frag)
        back, to = (re.search(rf"#define {n} ([\d.]+)f", head)[1] for n in ("FOG_GAME_FROM", "FOG_GAME_TO"))
        self.assertIn(f"h = mix(h, f, smoothstep({back}, {to}, f)); // FOG_GAME_FROM, FOG_GAME_TO", frag)
        self.assertIn("h += (f - h) * fog_smooth(FOG_GAME_FROM, FOG_GAME_TO, f);", head)
        self.assertIn("h = late * (1.0f - e[1] + e[1] * low);", head)
        self.assertIn("float h = late * (1.0 - fr.enh[3].y + fr.enh[3].y * low);", frag)
        self.assertIn("vec3 shown = mix(fogc, c.rgb, vis);", frag)

    def test_the_volumetric_light_mirrors_its_tested_logic(self):
        """post.frag's compose pass scatters the lights into fog and rain as src/vkr/volume.h does
        (research 96), which the host test checks: the fall-off's integral and the cone cut must
        be the same, and the light list the same as modern.frag's."""
        head, frag = (ROOT / "src/vkr/volume.h").read_text(), (ROOT / "src/vkr/shaders/post.frag").read_text()
        self.assertIn("return s * s / b * (atanf((t1 - tc) / b) - atanf((t0 - tc) / b));", head)
        self.assertIn("return s * s / b * (atan((t1 - tc) / b) - atan((t0 - tc) / b));", frag)
        for line in ("float qa = da * da - c * c, qb = 2.0 * (da * wa - c * c * dw), qc = wa * wa - c * c * ww;",
                     "float disc = qb * qb - 4.0 * qa * qc;", "if (qa < 0.0) { lo = max(lo, r1); hi = min(hi, r2); }",
                     "else if (da > 0.0) lo = max(lo, r2);", "else hi = min(hi, r1);"):
            self.assertIn(line, frag)
        for line in ("float qa = da * da - c * c, qb = 2.0f * (da * wa - c * c * dw), qc = wa * wa - c * c * ww;",
                     "disc = qb * qb - 4.0f * qa * qc;", "if (qa < 0.0f) { if (r1 > lo) lo = r1; if (r2 < hi) hi = r2; }",
                     "else if (da > 0.0f) { if (r2 > lo) lo = r2; }", "else { if (r1 < hi) hi = r1; }"):
            self.assertIn(line, head)
        self.assertIn("mix(lc.dir[i].w, 1.0, lc.ext[i].y > 0.0 ? lc.ext[i].y : 0.4)", frag)   # the soft side, as modern.frag's cone
        air, least, beam = (re.search(rf"#define {n} ([\d.]+)f", head)[1] for n in ("VOL_AIR_SIZE", "VOL_AIR_MIN", "VOL_BEAM_SHARE"))
        self.assertIn(f"s = max(lc.col[i].w * {air}, {least}), got; // VOL_AIR_SIZE, VOL_AIR_MIN", frag)
        self.assertIn(f"if (lc.dir[i].w > 0.0) got *= {beam}; // VOL_BEAM_SHARE", frag)
        self.assertIn("e[1] = on ? VOL_FOG_REACH / fog_end * 0.25f * VOL_LIGHT_GAIN * strength : 0.0f;", head)
        level = re.search(r"#define VOL_LEVEL ([\d.]+)f", head)[1]
        self.assertIn(f"return sum / (1.0 + much / {level}); // VOL_LEVEL", frag)
        self.assertIn("float much = 0.3f * g[0] + 0.5f * g[1] + 0.2f * g[2];", head)
        self.assertIn("float much = dot(sum, vec3(0.3, 0.5, 0.2));", frag)
        # how far the glows show (research 102): the shader's vol_seen is volume.h's, and the lights' line
        # goes on to the reach, each light weighted by it
        self.assertIn("if (t <= f[3]) return f[3] > 0.0f ? 1.0f : 0.0f;", head)
        self.assertIn("if (t <= f.w) return f.w > 0.0 ? 1.0 : 0.0;", frag)
        self.assertIn("if (!(f[1] > 0.0f) || t > f[2]) return 0.0f;", head)
        self.assertIn("if (!(f.y > 0.0) || t > f.z) return 0.0;", frag)
        self.assertIn("return expf(-(t - f[3]) / f[1]);", head)
        self.assertIn("return exp(-(t - f.w) / f.y);", frag)
        self.assertIn("got *= vol_seen(clamp(tc, t0, t1));", frag)
        self.assertIn("c += vol_lights(v, length(w) * zl);", frag)
        self.assertIn("vol_far(u->enh[4][1] > 0.0f ? f->volumetric_reach : 1.0f, p->fog_end, u->enh[13]);", (ROOT / "src/vkr/vkr_vk_post.inc").read_text())
        local = lambda src: re.search(r"uniform Local \{(.*?)\} lc;", src, re.S)[1]
        self.assertEqual(re.findall(r"vec4 (\w+)\[(\d+)\];", local(frag)), re.findall(r"vec4 (\w+)\[(\d+)\];", local((ROOT / "src/vkr/shaders/modern.frag").read_text())))

    def test_the_lens_flare_mirrors_its_tested_logic(self):
        """post.frag's final pass draws the lens flare's ghosts with src/vkr/flare.h's
        values (research 97), which the host test checks."""
        head, frag = (ROOT / "src/vkr/flare.h").read_text(), (ROOT / "src/vkr/shaders/post.frag").read_text()
        nums = lambda s: [float(x) for x in re.findall(r"-?[\d.]+", s.replace("f", ""))]
        for name in ("a", "r"):
            c = nums(re.search(rf"static const float {name}\[FLARE_GHOSTS\] = \{{([^}}]*)\}}", head)[1])
            g = nums(re.search(rf"const float {dict(a='at', r='radius')[name]}\[5\] = float\[5\]\(([^)]*)\)", frag)[1])
            self.assertEqual(c, g, name)
        tints = nums(re.search(r"static const float t\[FLARE_GHOSTS\]\[3\] = \{(.*?)\};", head, re.S)[1].replace("{", "").replace("}", ""))
        self.assertEqual(tints, nums(re.search(r"const vec3 tint\[5\] = vec3\[5\]\((.*?)\);", frag, re.S)[1].replace("vec3", "")))
        for n, line in (("FLARE_RIM", "smoothstep({} * r - px, {} * r, q)"),):
            v = re.search(rf"#define {n} ([\d.]+)f", head)[1]
            self.assertIn(line.format(v, v), frag, n)

    def test_the_material_tint_mirrors_its_tested_logic(self):
        """material.glsl tints the specular of rough dielectrics as material.h does (research 92)."""
        head, glsl = (ROOT / "src/vkr/material.h").read_text(), (ROOT / "src/vkr/shaders/material.glsl").read_text()
        lo, hi = (re.search(rf"#define {n} ([\d.]+)f", head)[1] for n in ("MAT_TINT_FROM", "MAT_TINT_TO"))
        self.assertIn(f"clamp((rough - {lo}) / ({hi} - {lo}), 0.0, 1.0); // MAT_TINT_FROM, MAT_TINT_TO", glsl)
        self.assertIn("tint * tint * (3.0 - 2.0 * tint) * (1.0 - metal)", glsl)
        self.assertIn("t * t * (3.0f - 2.0f * t) * (1.0f - metal)", head)

    def test_the_bloom_knee_mirrors_its_tested_logic(self):
        """bloom.frag spreads the light above the knee as camfx.h's camfx_bloom_part does (research 92)."""
        head, frag = (ROOT / "src/vkr/camfx.h").read_text(), (ROOT / "src/vkr/shaders/bloom.frag").read_text()
        knee, soft = (re.search(rf"#define {n} ([\d.]+)f", head)[1] for n in ("CAMFX_BLOOM_KNEE", "CAMFX_BLOOM_SOFT"))
        self.assertIn(f"clamp(lum - {knee} + {soft}, 0.0, 2.0 * {soft}); // CAMFX_BLOOM_KNEE, CAMFX_BLOOM_SOFT", frag)
        self.assertIn(f"max(s * s / (4.0 * {soft}), lum - {knee})", frag)
        self.assertIn("float lum = camfx_half(p[3])", head)

    def test_the_materials_mirror_their_tested_logic(self):
        """material.glsl works out the physical materials as src/vkr/material.h does (research 89),
        which the host test checks: the classes' values and the constants of the model must be the same."""
        head, glsl = (ROOT / "src/vkr/material.h").read_text(), (ROOT / "src/vkr/shaders/material.glsl").read_text()
        for name in ("rough", "metal", "share"):
            c = [float(x) for x in re.search(rf"mat_{name}\[MAT_CLASSES\] = \{{([^}}]*)\}}", head)[1].replace("f", "").split(",")]
            g = [float(x) for x in re.search(rf"MAT_{name.upper()}\[9\] = float\[9\]\(([^)]*)\)", glsl)[1].split(",")]
            self.assertEqual(c, g, name)
        self.assertIn("#define MAT_F0 0.04f", head)
        self.assertIn("mix(vec3(0.04),", glsl)
        for k in ("-1.0f, -0.0275f, -0.572f, 0.022f", "1.0f, 0.0425f, 1.04f, -0.04f", "-9.28f"):
            self.assertIn(k, head)
        for k in ("vec4(-1.0, -0.0275, -0.572, 0.022)", "vec4(1.0, 0.0425, 1.04, -0.04)", "-9.28 "):
            self.assertIn(k, glsl)
        self.assertIn('#include "material.glsl"', (ROOT / "src/vkr/shaders/modern.frag").read_text())

    def test_a_ceiling_mirrors_nothing_as_tested(self):
        """material.glsl lets a surface turned down mirror none of the surroundings as material.h's
        mat_env_share does (research 108: the probe's seams slid over the tunnels' ceilings)."""
        head, glsl = (ROOT / "src/vkr/material.h").read_text(), (ROOT / "src/vkr/shaders/material.glsl").read_text()
        lo, hi = (re.search(rf"#define {n} (-?[\d.]+)f", head)[1] for n in ("MAT_ENV_DOWN", "MAT_ENV_SIDE"))
        self.assertIn(f"smoothstep({lo}, {hi}, n.y); // MAT_ENV_DOWN, MAT_ENV_SIDE", glsl)
        self.assertIn("spec += mat_env(d, rough) * fa * turned;", glsl)
        self.assertIn("* turned; // (what is not mirrored", glsl)

    def test_screen_differences_only_at_the_top_of_main(self):
        """dFdx, dFdy and fwidth of a value worked out inside a branch are undefined (research 61):
        they are taken once, before the first `if` of main."""
        for name, text in self.sources().items():
            if "void main" not in text:
                continue
            with self.subTest(shader=name):
                body = text[text.index("void main"):]
                first_if = re.search(r"\bif\s*\(", body)
                late = [m.start() for m in re.finditer(r"\b(dFdx|dFdy|fwidth)\s*\(", body) if first_if and m.start() > first_if.start()]
                self.assertEqual(late, [], "a screen difference after the first branch of main")


class HostUnits(unittest.TestCase):
    """tests/host/*.c: the plain logic of our code, built for this machine with the address
    and undefined-behaviour checkers and run. Each file names the sources it needs in a
    line "sources: a.c b.c" of its first comment and prints "ok"."""

    def test_units(self):
        out = ROOT / "build/host"
        out.mkdir(parents=True, exist_ok=True)
        tests = sorted((ROOT / "tests/host").glob("test_*.c"))
        self.assertGreaterEqual(len(tests), 1)
        for t in tests:
            with self.subTest(unit=t.name):
                m = re.search(r"sources:([^\n]*)", t.read_text())
                self.assertTrue(m, "no sources: line")
                exe = out / t.stem
                r = subprocess.run(["gcc", "-O1", "-g", "-Wall", "-Wextra", "-Wno-missing-field-initializers", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined", "-DHOST_TEST",
                                    "-o", str(exe), str(t)] + [str(ROOT / x) for x in m[1].split()] + ["-lm"], capture_output=True, text=True)
                self.assertEqual((r.returncode, r.stderr.strip()), (0, ""), r.stderr[-3000:])
                r = subprocess.run([str(exe)], capture_output=True, text=True, timeout=120)
                self.assertEqual(r.returncode, 0, (r.stdout + r.stderr)[-3000:])
                self.assertIn("ok", r.stdout)
                self.assertNotIn("Sanitizer", r.stderr)


MASKS = "packaging/mm2fix-masks.bin"   # the one game-derived file that ships (the owner, 2026-11-23): glass masks, no colour
SHOTS = "docs/images/"   # comparison screenshots chosen by the owner for the README (the owner, 2026-11-30): JPEG, not in the kit


def is_shot(f):
    return f.startswith(SHOTS) and f.lower().endswith(".jpg")


def read_version():
    return (ROOT / "VERSION").read_text().strip()


class Version(unittest.TestCase):
    """One version number, in the file VERSION; the documents that name it agree with it, and
    the release workflow publishes only a tag that equals it."""

    def test_is_a_number(self):
        self.assertRegex(read_version(), r"^\d+\.\d+(\.\d+)?$")

    def test_changelog_starts_with_it(self):
        heads = re.findall(r"(?m)^## (\S+) \((\d{4}-\d\d-\d\d)\)", (ROOT / "CHANGELOG.md").read_text())
        self.assertTrue(heads, "no version headings in CHANGELOG.md")
        self.assertEqual(heads[0][0], read_version(), "the newest CHANGELOG.md section is not VERSION")
        self.assertNotIn("## Unreleased", (ROOT / "CHANGELOG.md").read_text().split(f"## {read_version()} (")[0],
                         "an Unreleased section above the version: VERSION was not raised, or the section not named")
        nums = [tuple(int(p) for p in v.split(".")) for v, _ in heads]
        self.assertEqual(nums, sorted(nums, reverse=True), "CHANGELOG.md's versions are not newest first")
        dates = [d for _, d in heads]
        self.assertEqual(dates, sorted(dates, reverse=True), "CHANGELOG.md's dates are not newest first")

    def test_readme_status_names_it(self):
        self.assertRegex((ROOT / "README.md").read_text(), r"\*\*Status: " + re.escape(read_version()) + r"\b[^*]*\*\*")

    def test_version_script(self):
        script = str(ROOT / "scripts/version.sh")
        out = subprocess.run([script], capture_output=True, text=True, check=True).stdout.strip()
        self.assertRegex(out, r"^" + re.escape(read_version()) + r"(-[0-9a-f]{7,}(-dirty)?)?$")
        env = dict(os.environ, MM2FIX_VERSION="9.8")
        self.assertEqual(subprocess.run([script], capture_output=True, text=True, env=env, check=True).stdout.strip(), "9.8")

    def test_release_workflow(self):
        """.github/workflows/kit.yml: builds in the flake's ci shell, publishes only for a tag equal
        to VERSION, with the changelog's section as notes. (Read here; it runs on GitHub only.)"""
        wf = (ROOT / ".github/workflows/kit.yml").read_text()
        self.assertIn("tags: ['v*']", wf)
        self.assertIn('"$GITHUB_REF_NAME" != "v$V"', wf)
        self.assertIn("nix develop .#ci -c scripts/test.sh static", wf)
        self.assertIn("nix develop .#ci -c scripts/package.sh", wf)
        self.assertIn("contents: write", wf)
        self.assertIn("CHANGELOG.md > notes.md", wf)
        self.assertIn("ci = pkgs.mkShell", (ROOT / "flake.nix").read_text())
        self.assertIn(".github/workflows/kit.yml", git_files())


class Kit(unittest.TestCase):
    """scripts/package.sh: what a player downloads. Built here from the repository alone,
    looked into, and the Linux installer run against a folder with the supported exe."""

    FILES = {"mm2fix.dll", "mm2launch.exe", "mm2fix.ini", "mm2fix-original.ini", "mm2fix-masks.bin",
             "README.txt", "LICENSE.txt", "install.sh", "install.bat"}

    @classmethod
    def setUpClass(cls):
        cls.r = subprocess.run([str(ROOT / "scripts/package.sh"), "testkit"], capture_output=True, text=True)
        cls.kit = ROOT / "dist/mm2fix-testkit"

    def test_builds(self):
        self.assertEqual(self.r.returncode, 0, self.r.stderr[-2000:])
        self.assertTrue((ROOT / "dist/mm2fix-testkit.zip").exists())

    def test_holds_exactly_these_files(self):
        self.assertEqual({f.name for f in self.kit.iterdir()}, self.FILES)

    def test_masks_are_the_committed_file(self):
        """The kit does not depend on what this machine has under work/."""
        self.assertIn(MASKS, git_files(), "the masks file is not tracked")
        self.assertEqual((self.kit / "mm2fix-masks.bin").read_bytes(), (ROOT / MASKS).read_bytes())
        self.assertNotIn("work/", re.sub(r"(?m)^\s*#.*$", "", (ROOT / "scripts/package.sh").read_text()), "package.sh reads from work/")

    def test_readme_names_every_file_and_what_is_from_the_game(self):
        text = (self.kit / "README.txt").read_text()
        for f in self.FILES - {"README.txt"}:
            with self.subTest(file=f):
                self.assertIn(f, text)
        self.assertNotIn("contains no game files", text)
        self.assertRegex(text, r"(?s)mm2fix-masks\.bin.{0,400}(worked out|derived)\s+from\s+the\s+game")

    def test_linux_installer(self):
        need_game()
        with tempfile.TemporaryDirectory() as tmp:
            game = Path(tmp, "game"); game.mkdir()
            shutil.copy(GAME_EXE, game / "Midtown2.exe")   # (the name's case varies between copies)
            r = subprocess.run(["sh", str(self.kit / "install.sh"), str(game)], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)
            for f in ("mm2fix.dll", "mm2launch.exe", "mm2fix.ini", "mm2fix-masks.bin"):
                self.assertEqual((game / f).read_bytes(), (self.kit / f).read_bytes(), f)
            (game / "mm2fix.ini").write_text("mine")       # a player's own settings survive an update
            subprocess.run(["sh", str(self.kit / "install.sh"), str(game)], capture_output=True, check=True)
            self.assertEqual((game / "mm2fix.ini").read_text(), "mine")
            # another exe: refused, nothing put there
            other = Path(tmp, "other"); other.mkdir()
            (other / "midtown2.exe").write_bytes(b"MZ not the game")
            r = subprocess.run(["sh", str(self.kit / "install.sh"), str(other)], capture_output=True, text=True)
            self.assertNotEqual(r.returncode, 0)
            self.assertEqual([f.name for f in other.iterdir()], ["midtown2.exe"])
            # a kit with a file missing: says so and fails
            broken = Path(tmp, "kit"); shutil.copytree(self.kit, broken); (broken / "mm2launch.exe").unlink()
            fresh = Path(tmp, "fresh"); fresh.mkdir(); shutil.copy(GAME_EXE, fresh / "midtown2.exe")
            r = subprocess.run(["sh", str(broken / "install.sh"), str(fresh)], capture_output=True, text=True)
            self.assertNotEqual(r.returncode, 0)
            self.assertNotIn("installed", r.stdout.lower())

    def test_windows_installer_checks_every_copy(self):
        """Not run (no Windows here): read. Every copy is followed by a check, and "Installed."
        cannot be reached past a failed one."""
        lines = [l.strip() for l in (ROOT / "packaging/install.bat").read_text().splitlines()]
        copies = [i for i, l in enumerate(lines) if re.search(r"\bcopy\b", l) and not l.startswith("rem")]
        self.assertGreaterEqual(len(copies), 4)
        for i in copies:
            with self.subTest(line=lines[i]):
                self.assertRegex(lines[i], r"\|\| goto failed$")
        self.assertIn(":failed", lines)
        failed = lines.index(":failed")
        self.assertLess(max(i for i, l in enumerate(lines) if l.startswith("echo Installed")), failed)
        self.assertRegex(" ".join(lines[failed:]), r"exit /b 1")

    def test_names_its_version(self):
        """README.txt's first line and the DLL's log line carry scripts/version.sh's version."""
        rel = subprocess.run([str(ROOT / "scripts/version.sh")], capture_output=True, text=True, check=True).stdout.strip()
        self.assertTrue(rel.startswith(read_version()), rel)
        first = (self.kit / "README.txt").read_text().splitlines()[0]
        self.assertEqual(first, f"mm2fix {rel} for Midtown Madness 2 (build 3393)")
        dll = (self.kit / "mm2fix.dll").read_bytes()
        self.assertIn(b"mm2fix %s loaded", dll)
        self.assertIn(b"\0" + rel.encode() + b"\0", dll)

    def test_line_ends(self):
        for f in ("install.bat", "mm2fix.ini", "mm2fix-original.ini", "README.txt", "LICENSE.txt"):
            self.assertIn(b"\r\n", (self.kit / f).read_bytes(), f)
        self.assertNotIn(b"\r", (self.kit / "install.sh").read_bytes())


class Repository(unittest.TestCase):
    def test_no_game_files_are_tracked(self):
        bad = [f for f in git_files() if f and (f.startswith(("source/", "work/", "build/", "dist/"))
               or f.lower().endswith((".exe", ".dll", ".ar", ".iso", ".nrg", ".zip", ".7z", ".dat", ".dds", ".tga", ".png", ".avif", ".frame", ".bin", ".npz", ".tex")))
               and f != MASKS]
        self.assertEqual(bad, [])

    def test_ignored_paths_stay_ignored(self):
        text = (ROOT / ".gitignore").read_text().splitlines()
        for line in ("/source/", "/work/", "/build/", "/dist/", "*.ar"):
            self.assertIn(line, text)

    def test_no_large_or_binary_tracked_file(self):
        for f in git_files():
            p = ROOT / f
            if not f or not p.is_file():
                continue
            with self.subTest(file=f):
                data = p.read_bytes()
                self.assertLess(len(data), 2_000_000, "large file: a game file?")
                if f != MASKS:   # the masks by name; the owner's screenshots by place and kind
                    if is_shot(f):
                        self.assertLess(len(data), 1_000_000, "a comparison screenshot over 1 MB")
                    else:
                        self.assertNotIn(b"\0", data[:4096], "binary file in the repository")

    def test_scripts_parse(self):
        for f in sorted(ROOT.glob("scripts/*.sh")) + [ROOT / "packaging/install.sh"]:
            with self.subTest(script=f.name):
                r = subprocess.run(["sh", "-n", str(f)], capture_output=True, text=True)
                self.assertEqual(r.returncode, 0, r.stderr)
        with tempfile.TemporaryDirectory() as tmp:
            for f in sorted(ROOT.glob("scripts/*.py")) + sorted(ROOT.glob("tools/*.py")) + sorted(ROOT.glob("tests/*.py")):
                with self.subTest(script=f.name):
                    py_compile.compile(str(f), cfile=f"{tmp}/{f.name}c", doraise=True)

    def test_no_name_taken_from_mm2hook(self):
        """The owner, 2026-11-23: functions get names of our own; mm2hook's name for the same
        address stands in the note only (as a cross-check)."""
        for line in (ROOT / "map/manual.tsv").read_text().splitlines():
            f = line.split("\t")
            if len(f) < 3:
                continue
            with self.subTest(address=f[0]):
                self.assertNotRegex(f[2], r"name follows", "a name taken from the reference project")
                m = re.search(r"mm2hook has this address as ([\w:~]+)", f[2])
                if m:
                    self.assertNotEqual(f[1].lower(), m[1].lower())

    def test_no_script_kills_gamescope(self):
        """A game is ended with `pkill -x midtown2.exe`; gamescope then exits by itself. Killing
        gamescope coincided with the owner's remote picture dropping (research 12)."""
        for f in sorted(ROOT.glob("scripts/*")) + sorted(ROOT.glob("tests/*.py")):
            if not f.is_file() or f.name == "test_static.py":
                continue
            for i, line in enumerate(f.read_text(errors="replace").splitlines()):
                code = line.split("#")[0]
                with self.subTest(file=f.name, line=i + 1):
                    self.assertNotRegex(code, r"(pkill|killall|kill)\b[^|;&]*gamescope", "kills gamescope")
                    self.assertNotRegex(code, r"pkill\s+-f\b", "pkill -f matches command lines, also this script's own: use -x")

    def test_owner_test_settings_are_safe(self):
        p = ROOT / "work/mm2fix.ini"
        if not p.exists():
            self.skipTest("no work/mm2fix.ini")
        text = p.read_text()
        self.assertNotRegex(text, r"(?m)^\s*NoMusic\s*=\s*0", "left over from a music test: the game crashes at race load")
        self.assertNotRegex(text, r"(?m)^\s*(Guard\s*=\s*0|TestOnRoad\s*=\s*1|LaneGuard\s*=\s*0|TestBreakLane\s*=\s*1)", "left over from a traffic test")
        self.assertNotRegex(text, r"(?ms)^\[hitch\].*?^\s*Enabled\s*=\s*1", "left over from a stutter test")
        self.assertNotRegex(text, r"(?m)^\s*(TestRename|TestGuard|TestKeyAlways|DumpTextures|SelfTest|TestFail|TestInvalid|TestDepth16|TestSkipCity|TestSkipCityCapture|ReportSources|MotionShow)\s*=\s*[1-9]|^\s*BatchCity\s*=\s*0", "left over from the test of guarded reads")


class Tools(unittest.TestCase):
    def test_archive_extractor_stays_in_its_folder(self):
        """tools/dave.py extract: an entry named to lead out of the target folder is skipped."""
        sys.path.insert(0, str(ROOT / "tools"))
        import dave
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp, "out"); out.mkdir()
            for good in ("city/sf.bai", "a.tex", "tune\\x.dat"):
                self.assertIsNotNone(dave.safe_target(out, good), good)
            for bad in ("../x", "a/../../x", "/etc/passwd", "C:\\x", "..\\x", "a//b", ""):
                self.assertIsNone(dave.safe_target(out, bad), bad)

    def test_road_map_reader(self):
        src = ROOT / "work/assets/core/city/sf.bai"
        if not src.exists():
            self.skipTest("work/assets/core/city/sf.bai missing (tools/dave.py extract)")
        with tempfile.TemporaryDirectory() as tmp:
            r = subprocess.run(["uv", "run", "--no-project", str(ROOT / "tools/bai.py"), str(src), f"{tmp}/sf.json"],
                               capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)
            d = json.loads(Path(tmp, "sf.json").read_text())
        self.assertEqual((d["intersections"], len(d["roads"])), (214, 379))
        self.assertTrue(all(0 <= x["from"] < 214 and 0 <= x["to"] < 214 for x in d["roads"]))
        # finding 43: road 308 ends at intersection 71, where one-way roads 64 and 69 end
        self.assertIn(71, (d["roads"][308]["from"], d["roads"][308]["to"]))
        self.assertEqual((d["roads"][64]["flags_a"] & 1, len(d["roads"][64]["lanes_a"])), (1, 0))



class MapGenerator(unittest.TestCase):
    """src/mapgen/mapgen.c (the map generator the DLL carries) built for the host with the
    address and undefined-behaviour checkers: it must get through the game's texture
    archive, and through damaged copies of it, without a fault. tools/mapcheck.py compares
    its results with the Python tools (run it after changing the generator)."""

    @classmethod
    def setUpClass(cls):
        cls.dir = ROOT / "build/host"
        cls.dir.mkdir(parents=True, exist_ok=True)
        cls.tool = cls.dir / "mapgen"
        r = subprocess.run(["gcc", "-O1", "-g", "-Wall", "-Wextra", "-Wno-missing-field-initializers", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined", "-DMAPGEN_HOST",
                            "-o", str(cls.tool), str(ROOT / "src/mapgen/mapgen.c"), "-lm"], capture_output=True, text=True)
        cls.build = r

    def run_tool(self, archive, name):
        out = self.dir / name
        shutil.rmtree(out, ignore_errors=True)
        out.mkdir()
        r = subprocess.run([str(self.tool), "maps", str(archive), str(out)], capture_output=True, text=True, timeout=120)
        self.assertNotIn("Sanitizer", r.stderr, r.stderr[-2000:])
        self.assertNotIn("runtime error", r.stderr, r.stderr[-2000:])
        self.assertIn(r.returncode, (0, 3), r.stderr[-2000:])
        return r, out

    def test_builds_without_warnings(self):
        self.assertEqual(self.build.returncode, 0, self.build.stderr[-3000:])
        self.assertEqual(self.build.stderr.strip(), "")

    def test_makes_the_maps(self):
        need_game()
        r, out = self.run_tool(GAME_EXE.parent / "mm2tex.ar", "maps")
        m = re.search(r"mapgen: (\d+) textures with a night twin, (\d+) maps made, (\d+) without glass, (\d+) skipped", r.stdout)
        self.assertTrue(m, r.stdout[-500:])
        self.assertEqual((int(m[1]), int(m[2])), (401, 355))
        self.assertEqual(len(list(out.glob("*.pam"))), 355)
        self.assertEqual(list(out.glob("*.part")), [])
        self.assertIn("fresh afterwards: 1", r.stdout)

    def test_damaged_archives_do_no_harm(self):
        need_game()
        data = (GAME_EXE.parent / "mm2tex.ar").read_bytes()
        rng = random.Random(7)
        copies = {"cut-short": data[:len(data) // 3], "header-only": data[:2048 + 16], "empty": b""}
        for k in range(3):   # bytes changed in the directory, in the names and in the data
            b = bytearray(data[:len(data) // 2] if k == 2 else data)
            for _ in range(4000):
                at = rng.randrange(0 if k else 4, [200000, len(b), len(b)][k])
                b[at] = rng.randrange(256)
            copies[f"garbled-{k}"] = bytes(b)
        for name, content in copies.items():
            with self.subTest(name):
                path = self.dir / f"{name}.ar"
                path.write_bytes(content)
                try:
                    self.run_tool(path, "damaged")
                finally:
                    path.unlink()

    def test_damaged_masks_do_no_harm(self):
        """The file of hand-made masks the kit carries is read with the same distrust."""
        need_game()
        import struct
        rng = random.Random(11)
        entry = lambda name, kind, w, h, data: bytes((len(name),)) + name + struct.pack("<BHHI", kind, w, h, len(data)) + data
        good = b"MM2MASK1" + struct.pack("<I", 3) + entry(b"el_hyattwin_f", 1, 64, 64, bytes((255, 0)) * 16 + bytes((16, 200))) \
            + entry(b"ef_office04_win_6_f", 0, 64, 64, b"") + entry(b"no_such_texture", 1, 64, 64, bytes((255, 255)) * 16 + bytes((16, 255)))
        cases = {"good": good, "cut": good[:40], "empty": b"", "wrong-size": good.replace(struct.pack("<BHHI", 1, 64, 64, 34), struct.pack("<BHHI", 1, 128, 64, 34), 1),
                 "long-run": good.replace(bytes((16, 200)), bytes((99, 200))), "huge-count": b"MM2MASK1" + struct.pack("<I", 0xFFFFFFFF) + good[12:]}
        for k in range(4):
            b = bytearray(good)
            for _ in range(6):
                b[rng.randrange(8, len(b))] = rng.randrange(256)
            cases[f"garbled-{k}"] = bytes(b)
        for name, content in cases.items():
            with self.subTest(name):
                path = self.dir / "masks-test.bin"
                path.write_bytes(content)
                out = self.dir / "masks-out"
                out.mkdir(exist_ok=True)
                r = subprocess.run([str(self.tool), "maps", str(GAME_EXE.parent / "mm2tex.ar"), str(out), str(path)], capture_output=True, text=True, timeout=120)
                self.assertNotIn("Sanitizer", r.stderr, r.stderr[-2000:])
                self.assertNotIn("runtime error", r.stderr, r.stderr[-2000:])
                self.assertEqual(r.returncode, 0, r.stderr[-2000:])
                if name == "good":
                    self.assertIn("by hand-made masks: 1 maps, 1 textures without glass, 1 not usable", r.stdout)
                    self.assertFalse((out / "ef_office04_win_6_f.pam").exists())

if __name__ == "__main__":
    unittest.main()
