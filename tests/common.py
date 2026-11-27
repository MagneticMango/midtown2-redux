"""Shared helpers for the test suite (see scripts/test.sh for the levels)."""
import hashlib
import os
import re
import struct
import subprocess
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GAME_EXE = ROOT / "work/game/midtown2.exe"
SUPPORTED_EXE_SHA256 = "4f24cf2d1ee4f883fc005f875ca0226653a74a8cbef00a871cd1acf7d5174eb0"  # docs/research.md


def need_game():
    """Tests that read the game's files skip on a checkout without them."""
    if not GAME_EXE.exists():
        raise unittest.SkipTest("work/game missing: run scripts/unpack.sh")


def sha256(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


class Exe:
    """Just enough of the PE format to read bytes at a virtual address."""

    def __init__(self, path=GAME_EXE):
        self.data = Path(path).read_bytes()
        pe = struct.unpack_from("<I", self.data, 0x3C)[0]
        nsections, = struct.unpack_from("<H", self.data, pe + 6)
        opt_size, = struct.unpack_from("<H", self.data, pe + 20)
        self.base, = struct.unpack_from("<I", self.data, pe + 24 + 28)
        self.sections = []
        for i in range(nsections):
            off = pe + 24 + opt_size + 40 * i
            name = self.data[off:off + 8].rstrip(b"\0").decode()
            vsize, vaddr, rsize, raw = struct.unpack_from("<4I", self.data, off + 8)
            self.sections.append((name, self.base + vaddr, vsize, rsize, raw))

    def section_of(self, va):
        for name, start, vsize, rsize, raw in self.sections:
            if start <= va < start + max(vsize, rsize):
                return name
        return None

    def read(self, va, n):
        """Bytes as the loaded image holds them; None where the file has none (bss)."""
        for name, start, vsize, rsize, raw in self.sections:
            if start <= va and va + n <= start + rsize:
                return self.data[raw + va - start:raw + va - start + n]
        return None


def game_defines():
    """GAME_* macros with a plain number from src/core/game.h."""
    text = (ROOT / "src/core/game.h").read_text()
    return {m[1]: int(m[2], 0) for m in re.finditer(r"^#define\s+(GAME_\w+)\s+(0x[0-9A-Fa-f]+|\d+)\b", text, re.M)}


def module_sources():
    """Every source file of the modules: the .c files and the parts (.inc) some include."""
    d = ROOT / "src/modules"
    return sorted(list(d.glob("*.c")) + list(d.glob("*.inc")))


def modules_in_source():
    """{module name: (file, on by default)} from the mod_ definitions in src/modules."""
    out = {}
    for f in module_sources():
        for m in re.finditer(r"const mm2_module (mod_\w+)\s*=\s*\{\s*\"(\w+)\",\s*(\d)", f.read_text()):
            out[m[2]] = (f.name, m[1], int(m[3]))
    return out


# ---- running the game (levels smoke, race, soak) ----

def game_running():
    out = subprocess.run(["ps", "-eo", "comm"], capture_output=True, text=True).stdout
    return any(line.startswith("midtown2") for line in out.splitlines())


def need_free_machine():
    """One game instance at a time: a second one disturbs a running session and its results.
    A game test that cannot run FAILS: a skip would read as a pass (review, research 63)."""
    if game_running():
        raise AssertionError("NOT RUN: a game instance is already running; game tests run one at a time")
    if not (ROOT / "build/mm2fix.dll").exists():
        raise AssertionError("NOT RUN: build/ missing: run scripts/build.sh")
    if not GAME_EXE.exists():
        raise AssertionError("NOT RUN: work/game missing: run scripts/unpack.sh")


class TestIni:
    """Puts a test mm2fix.ini at work/mm2fix.ini and restores the owner's afterwards."""

    def __init__(self, text):
        self.text, self.path, self.saved = text, ROOT / "work/mm2fix.ini", None

    def __enter__(self):
        self.saved = self.path.read_bytes() if self.path.exists() else None
        self.path.write_text(self.text)
        return self

    def __exit__(self, *exc):
        if self.saved is None:
            self.path.unlink(missing_ok=True)
        else:
            self.path.write_bytes(self.saved)


def run_dir(name):
    return ROOT / "work/run" / name


def fixlog(name):
    p = run_dir(name) / "game/mm2fix.log"
    return p.read_text(errors="replace") if p.exists() else ""


def wait_game_gone(timeout=120):
    end = time.time() + timeout
    while game_running() and time.time() < end:
        time.sleep(2)
    return not game_running()


def start_game(name, seconds, display="xvfb", profile=None, shots="", game_env=None):
    """Start scripts/run-wine.sh in the background; the game is killed after `seconds`."""
    old = run_dir(name) / "game/mm2fix.log"
    old.unlink(missing_ok=True)   # the tests read this run's log, not the last one's
    env = dict(os.environ, MM2_DISPLAY=display, MM2_RUN_FOR=str(seconds), MM2_SHOTS=shots, MM2_EULA="0")
    if display == "gamescope":
        env["MM2_DESKTOP"] = "off"
    if profile:
        env["MM2_PROFILE"] = profile
    env.update(game_env or {})
    return subprocess.Popen([str(ROOT / "scripts/run-wine.sh"), name, "-nomovie"], env=env,
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def racesetup_section(enter_env):
    """[racesetup] for the race enter-race.sh's MM2_TIME and MM2_WEATHER describe (clicks from
    noon and clear: -1 morning, 1 evening, 2 night; 1 cloudy, 2 foggy, 3 raining), no police;
    MM2_TRAFFIC: percent of the traffic (left out: as the game has it)."""
    time = 1 + int(enter_env.get("MM2_TIME", 0))      # the game: 0 morning, 1 noon, 2 evening, 3 night
    weather = int(enter_env.get("MM2_WEATHER", 0))
    traffic = int(enter_env.get("MM2_TRAFFIC", -1))
    return f"[racesetup]\nEnabled=1\nTime={time}\nWeather={weather}\nCops=0\nTraffic={traffic}"


def drive(name, ini, minutes, stay=False, soak_args=(), enter_env=None, game_env=None, script=None, profile="cruise-max"):
    """Free roam in San Francisco (profile cruise-max, no police) on the real GPU in a
    frame-capped gamescope window: enter the race, then drive along the lanes (or stay
    parked) for `minutes`. Returns the last line of the driver's output. `enter_env`: options
    of scripts/enter-race.sh, such as MM2_TIME and MM2_WEATHER. `script`: a function called
    with the run's name once the race is on, in place of the driver; what it returns is returned.
    `profile`: the saved game settings under work/profiles to start with."""
    secs = int(minutes * 60)
    # The race's time, weather and police set in the game's memory by module racesetup (a test
    # aid, research 90) instead of on the Races page: Quick Race then starts it (about 17 s
    # less). Race kind, race name and city still need the page.
    env = dict(enter_env or {})
    if not any(k in env for k in ("MM2_RACE", "MM2_RACENAME", "MM2_CITY", "MM2_COPS")):
        ini = ini.rstrip("\n") + "\n" + racesetup_section(env) + "\n"
        env["MM2_FAST"] = "1"
    enter_env = env
    (run_dir(name) / "soak.log").unlink(missing_ok=True)   # the driver appends: an earlier run's lines must not be read as this one's
    # Switch files a broken-off run may have left (every one scripts/ctl.sh writes, and module
    # hitch's): removed before the game starts, which reads them at its first look (a shadows
    # file left over started a run with the sun shadows off, research 93).
    for stale in (set(re.findall(r"mm2fix\.([a-z]+)\"", (ROOT / "scripts/ctl.sh").read_text())) | {"hitch"}) - {"log", "frame"}:   # (those two are outputs)
        (run_dir(name) / f"game/mm2fix.{stale}").unlink(missing_ok=True)
    with TestIni(ini):
        proc = start_game(name, secs + 90, display="gamescope", profile=profile, game_env=game_env)
        try:
            time.sleep(5)
            entered = subprocess.run([str(ROOT / "scripts/enter-race.sh"), name], env=dict(os.environ, MM2_SCALE="2", **(enter_env or {})),
                                     capture_output=True, text=True)
            if entered.returncode != 0:
                raise AssertionError(f"race not reached: {entered.stderr.strip()}")
            (run_dir(name) / "game/mm2fix.hitch").touch()   # module hitch, if switched on, stutters from here
            if script:
                return script(name)
            if stay:
                time.sleep(secs)
                return ""
            out = subprocess.run(["uv", "run", "--no-project", str(ROOT / "scripts/soak.py"), name, str(minutes), *soak_args,
                                  "--roads", str(ROOT / "work/assets/roads/sf.json"), "--scale", "2"],
                                 capture_output=True, text=True).stdout
            return out.strip().splitlines()[-1] if out.strip() else ""
        finally:
            # Done: end the game now instead of waiting for its run timer (secs + 90 s; until
            # 2026-11-27 every race class sat out that timer, about 80 s of nothing per class).
            subprocess.run(["pkill", "-x", "midtown2.exe"], capture_output=True)
            proc.wait(timeout=secs + 300)
            wait_game_gone()


# The settings the owner plays with (display and HUD scaling on), plus: no automatic
# switch to the Joystick controller type, which would make the game ignore the driver's keys
# while a real pad is plugged in.
OWNER_INI = "[display]\nEnabled=1\n[hud]\nEnabled=1\n[pad]\nAutoSetup=0\n"


def key_colour_share(png):
    """How much of a screenshot is the key colour (magenta) that our renderer has the game
    fill its own surface with: 0 to 1. A picture of ours covers it; where it shows, our
    picture is missing (the owner's Nvidia machine, 2026-11-23: nothing but that colour)."""
    r = subprocess.run(["magick", str(png), "-fuzz", "12%", "-fill", "black", "+opaque", "#FF00FF", "-fill", "white", "-opaque", "#FF00FF",
                        "-format", "%[fx:mean]", "info:"], capture_output=True, text=True)
    return float(r.stdout or 1.0)


def original_look_ini():
    """The kit's mm2fix-original.ini: the shipped settings with the modern look and every part
    of it off (scripts/original-ini.sh), and without the pad's automatic set-up, which would
    take the keys from the driver."""
    r = subprocess.run(["sh", str(ROOT / "scripts/original-ini.sh"), str(ROOT / "packaging/mm2fix.ini")], capture_output=True, text=True, check=True)
    return r.stdout.replace("AutoSetup=1", "AutoSetup=0")
