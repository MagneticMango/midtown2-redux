"""Drive unattended in a running race until the game dies, stops drawing, or time is up.

    scripts/soak.py <name> [minutes] [menu_every_seconds]   (inside `nix develop`, after enter-race.sh)

Reads work/run/<name>/game/mm2fix.status (written by mm2fix's telemetry module: tick,
frame count, camera position) for feedback:
  - holds accelerate and steers gently at random;
  - when the car stops moving it backs out with the wheel turned, then drives on;
  - when backing out does not help for a while (sunk, wrecked, race over: a menu is up),
    it clicks the menu's first entry, Restart Race;
  - optionally opens and closes the in-race menu (Escape) at a fixed interval;
  - a frame counter that stops while the process lives is a hang; a vanished process is
    a crash. Either ends the run.
Writes a line a minute to work/run/<name>/soak.log and keeps a screenshot per minute.
"""
import math
import os
import random
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
name = sys.argv[1]
minutes = float(sys.argv[2]) if len(sys.argv) > 2 else 30
menu_every = float(sys.argv[3]) if len(sys.argv) > 3 else 0  # seconds between opening the in-race menu; 0 = never
run = ROOT / "work/run" / name
status_path = run / "game/mm2fix.status"
fixlog = run / "game/mm2fix.log"
os.environ["DISPLAY"] = (run / "display").read_text().strip()


def xdo(*args):
    subprocess.run(["xdotool", *args], check=False)


def ctl(*args):
    subprocess.run([str(ROOT / "scripts/ctl.sh"), name, *args], check=False, stdout=subprocess.DEVNULL)


def game_pid():
    out = subprocess.run(["ps", "-eo", "pid,comm"], capture_output=True, text=True).stdout
    return next((int(l.split()[0]) for l in out.splitlines() if l.split()[1:2] and l.split()[1].startswith("midtown2")), None)


def read_status():
    try:
        f = status_path.read_text().split()
        heap = (int(f[5]), int(f[6])) if len(f) >= 7 else (0, 0)
        return int(f[0]), int(f[1]), (float(f[2]), float(f[3]), float(f[4])), heap
    except (OSError, ValueError):
        return None


def exceptions():
    try:
        return fixlog.read_bytes().count(b"EXCEPTION #")
    except OSError:
        return 0


def log(msg):
    line = f"{time.strftime('%H:%M:%S')} {msg}"
    print(line, flush=True)
    with open(run / "soak.log", "a") as f:
        f.write(line + "\n")


def release_all():
    xdo("keyup", "Up", "keyup", "Down", "keyup", "Left", "keyup", "Right")


def main():
    start = time.time()
    last = read_status()
    last_frames_change = start
    last_moved = start          # last time the car covered real ground
    anchor = last[2] if last else (0, 0, 0)
    slow_since = None
    distance = 0.0
    restarts = unsticks = shots = menus = 0
    next_menu = start + menu_every if menu_every else float('inf')
    next_report = start + 60
    result = None
    log(f"soak start, {minutes:g} min")
    xdo("keydown", "Up")
    try:
        while True:
            time.sleep(0.25)
            now = time.time()
            if game_pid() is None:
                result = "died"
                break
            if now - start >= minutes * 60:
                result = "survived"
                break
            cur = read_status()
            if cur and last and cur[1] != last[1]:
                last_frames_change = now
            if now - last_frames_change > 15:
                result = "hang (no frames drawn for 15 s)"
                break
            speed = 0.0
            if cur and last and cur[0] != last[0]:
                step = math.dist(cur[2], last[2])
                if step < 50:  # a jump is a camera cut or a restart, not driving
                    distance += step
                    speed = step / ((cur[0] - last[0]) / 1000)
            if cur:
                if math.dist(cur[2], anchor) > 25:
                    anchor, last_moved = cur[2], now
                last = cur

            if speed < 1.0:
                slow_since = slow_since or now
            else:
                slow_since = None

            if now >= next_menu:
                next_menu = now + menu_every
                menus += 1
                release_all()
                xdo("key", "Escape")
                time.sleep(2.5)
                if menus <= 2:
                    ctl("shot", f"soak-menu-{menus}")
                xdo("key", "Escape")
                time.sleep(1.0)
                xdo("keydown", "Up")
                slow_since = None
                last_moved = max(last_moved, time.time() - 10)
                continue
            if now - last_moved > 25:
                # Not getting anywhere: assume a menu is up and restart the race.
                restarts += 1
                release_all()
                ctl("shot", f"soak-restart-{restarts}")
                ctl("click", "319", "116")
                time.sleep(8)
                xdo("keydown", "Up")
                last_moved, slow_since = time.time(), None
            elif slow_since and now - slow_since > 1.5:
                # Stuck against something: back out with the wheel turned.
                unsticks += 1
                side = random.choice(["Left", "Right"])
                xdo("keyup", "Up")
                xdo("keydown", "Down", "keydown", side)
                time.sleep(2.2)
                xdo("keyup", "Down", "keyup", side)
                xdo("keydown", "Up")
                time.sleep(1.0)
                slow_since = None
            elif random.random() < 0.08:
                side = random.choice(["Left", "Right"])
                xdo("keydown", side)
                time.sleep(random.uniform(0.15, 0.5))
                xdo("keyup", side)

            if now >= next_report:
                next_report += 60
                shots += 1
                ctl("shot", f"soak-{shots:03d}")
                pid = game_pid()
                rss = subprocess.run(["ps", "-o", "rss=", "-p", str(pid)], capture_output=True, text=True).stdout.strip()
                log(f"t={now - start:.0f}s frames={cur[1] if cur else '?'} driven={distance:.0f}m "
                    f"unsticks={unsticks} restarts={restarts} menus={menus} exceptions={exceptions()} rss={rss}kB "
                    f"heap={cur[3][0] / 1048576:.1f}/{cur[3][1] / 1048576:.0f}MB" if cur else "")
    finally:
        release_all()
    log(f"RESULT {result} after {time.time() - start:.0f}s: driven={distance:.0f}m unsticks={unsticks} "
        f"restarts={restarts} menus={menus} exceptions={exceptions()}")


main()
