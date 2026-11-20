"""Drive unattended until the game dies, stops drawing, or time is up.

    scripts/soak.py <name> [minutes] [menu_every_seconds] [--roads work/assets/roads/sf.json]
    (inside `nix develop`, after the game is in a race or in cruise)

Reads work/run/<name>/game/mm2fix.status (written by mm2fix's telemetry module: tick,
frame count, camera position and direction, heap use) for feedback:
  - with --roads (made by tools/bai.py from the city's AI map) it follows the lanes the
    game's own traffic uses: it aims at a point a little ahead on its lane, picks a
    random road at each intersection and slows down for turns. Steering is ordinary key
    presses, the same input path a player uses;
  - without --roads it holds accelerate and steers gently at random;
  - when the car stops moving it backs out with the wheel turned, then drives on;
  - when backing out does not help for a while (sunk, wrecked, race over: a menu is up),
    it clicks the menu's first entry, Restart Race;
  - optionally opens the in-race menu (Escape) at a fixed interval and closes it again
    with its Resume Driving button;
  - a frame counter that stops while the process lives is a hang; a vanished process is
    a crash. Either ends the run.
Writes a line a minute to work/run/<name>/soak.log and keeps a screenshot per minute.
"""
import argparse
import json
import math
import os
import random
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ap = argparse.ArgumentParser()
ap.add_argument("name")
ap.add_argument("minutes", type=float, nargs="?", default=30)
ap.add_argument("menu_every", type=float, nargs="?", default=0,
                help="seconds between opening the in-race menu; 0 = never")
ap.add_argument("--roads", help="road map json from tools/bai.py: follow lanes instead of steering at random")
ap.add_argument("--scale", type=float, default=1,
                help="window width / 640: the in-race menu grows with the resolution (2 for 1280x960)")
ap.add_argument("--pad", help="fifo of a running scripts/vpad.py: drive with the pad's stick and triggers instead of keys")
ap.add_argument("--speed", type=float, default=16, help="cruising speed on straights, m/s")
args = ap.parse_args()
name, minutes, menu_every = args.name, args.minutes, args.menu_every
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
        look = tuple(float(v) for v in f[7:11]) if len(f) >= 11 else None  # forward x,z, right x,z
        return int(f[0]), int(f[1]), (float(f[2]), float(f[3]), float(f[4])), heap, look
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


held = set()


def hold(key, down):
    """Press or release a key, only when its state changes."""
    if down and key not in held:
        held.add(key)
        xdo("keydown", key)
    elif not down and key in held:
        held.discard(key)
        xdo("keyup", key)


pad_last = {}


def pad(kind, name, value):
    """Send one value to the virtual pad, only when it changes."""
    if pad_last.get(name) != value:
        pad_last[name] = value
        with open(args.pad, "w") as f:
            f.write(f"{kind} {name} {value}\n")


def release_all():
    if args.pad:
        pad("abs", "X", 0)
        pad("abs", "RZ", 0)
        pad("abs", "Z", 0)
    held.clear()
    xdo("keyup", "Up", "keyup", "Down", "keyup", "Left", "keyup", "Right")


def go():
    """Accelerate: hold the Up key. With a pad the follower sets the trigger itself."""
    if not args.pad:
        hold("Up", True)


class Lane:
    """One traffic lane: points in driving direction, between two intersections."""

    def __init__(self, road, pts, start, end):
        self.road, self.pts, self.start, self.end = road, pts, start, end
        self.cum = [0.0]
        for a, b in zip(pts, pts[1:]):
            self.cum.append(self.cum[-1] + math.dist(a, b))
        self.length = self.cum[-1]

    def project(self, p):
        """Nearest point on the lane: (distance along it, distance from it)."""
        best = (0.0, float("inf"))
        for i, (a, b) in enumerate(zip(self.pts, self.pts[1:])):
            dx, dz = b[0] - a[0], b[1] - a[1]
            seg = dx * dx + dz * dz or 1e-9
            t = max(0.0, min(1.0, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dz) / seg))
            d = math.dist(p, (a[0] + t * dx, a[1] + t * dz))
            if d < best[1]:
                best = (self.cum[i] + t * math.sqrt(seg), d)
        return best

    def at(self, s):
        s = max(0.0, min(self.length, s))
        for i in range(len(self.pts) - 1):
            if s <= self.cum[i + 1] or i == len(self.pts) - 2:
                a, b = self.pts[i], self.pts[i + 1]
                t = (s - self.cum[i]) / ((self.cum[i + 1] - self.cum[i]) or 1e-9)
                return (a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]))

    def heading(self, s):
        a, b = self.at(s), self.at(s + 2.0)
        if a == b:
            a = self.at(s - 2.0)
        n = math.dist(a, b) or 1e-9
        return ((b[0] - a[0]) / n, (b[1] - a[1]) / n)


class Roads:
    """The city's lanes, and a follower that stays on them."""
    LOOKAHEAD = 16.0

    def __init__(self, path):
        self.lanes = []
        for r in json.load(open(path))["roads"]:
            c = [(p[0], p[2]) for p in r["centre"]]
            for side in ("lanes_a", "lanes_b"):
                for lane in r[side]:
                    pts = [(p[0], p[2]) for p in lane]
                    if len(pts) < 2:
                        continue
                    # The road's first centre point lies at its "to" intersection, the last
                    # at "from" (checked: ends of roads sharing an intersection meet there).
                    first_at_to = math.dist(pts[0], c[0]) < math.dist(pts[0], c[-1])
                    start, end = (r["to"], r["from"]) if first_at_to else (r["from"], r["to"])
                    self.lanes.append(Lane(r["id"], pts, start, end))
        self.by_start = {}
        for lane in self.lanes:
            self.by_start.setdefault(lane.start, []).append(lane)
        self.cur = self.nxt = None

    def nearest(self, pos, fwd):
        def cost(lane):
            s, d = lane.project(pos)
            h = lane.heading(s)
            return d + (0 if h[0] * fwd[0] + h[1] * fwd[1] > 0.2 else 40)
        return min(self.lanes, key=cost)

    def step(self, pos, fwd):
        """Returns (target point, distance from the route, turn ahead in radians)."""
        if self.cur is None:
            self.cur, self.nxt = self.nearest(pos, fwd), None
        s, d = self.cur.project(pos)
        if self.nxt is None:
            options = [l for l in self.by_start.get(self.cur.end, []) if l.road != self.cur.road] \
                or self.by_start.get(self.cur.end, [])
            self.nxt = random.choice(options) if options else None
        if self.nxt is not None and s >= self.cur.length - 1.0:
            # Past the end of the lane: crossing the intersection towards the next one.
            n_d = self.nxt.project(pos)[1]
            gap = math.dist(pos, self.nxt.pts[0])
            d = min(d, n_d, gap)
            if n_d < 10 or gap < 10:
                self.cur, self.nxt = self.nxt, None
                return self.step(pos, fwd)
        if d > 35:  # thrown off, reset or restarted somewhere else
            self.cur, self.nxt = self.nearest(pos, fwd), None
            s, d = self.cur.project(pos)
        ahead = s + self.LOOKAHEAD
        if ahead <= self.cur.length or self.nxt is None:
            target = self.cur.at(ahead)
        else:
            target = self.nxt.at(ahead - self.cur.length)
        # How sharply the route bends within the next 45 m, to slow down in time.
        far = s + 45
        h0 = self.cur.heading(s)
        h1 = self.cur.heading(far) if far <= self.cur.length or self.nxt is None \
            else self.nxt.heading(far - self.cur.length)
        turn = math.acos(max(-1.0, min(1.0, h0[0] * h1[0] + h0[1] * h1[1])))
        return target, d, turn


def main():
    roads = Roads(args.roads) if args.roads else None
    period = 0.1 if roads else 0.25
    start = time.time()
    last = read_status()
    last_frames_change = start
    last_moved = start          # last time the car covered real ground
    anchor = last[2] if last else (0, 0, 0)
    slow_since = None
    distance = speed = 0.0
    off = []                    # distance from the lane, one sample per step, for the report
    target_side = 0.0
    restarts = unsticks = shots = menus = 0
    next_menu = start + menu_every if menu_every else float('inf')
    next_report = start + 60
    next_pid_check = 0
    result = None
    log(f"soak start, {minutes:g} min" + (f", following {len(roads.lanes)} lanes" if roads else ""))
    go()
    try:
        while True:
            time.sleep(period)
            now = time.time()
            if now >= next_pid_check:
                next_pid_check = now + 1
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
            if cur and last and cur[0] != last[0]:
                step = math.dist(cur[2], last[2])
                if step < 50:  # a jump is a camera cut or a restart, not driving
                    distance += step
                    speed += 0.4 * (step / ((cur[0] - last[0]) / 1000) - speed)
                elif roads:
                    roads.cur = None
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
                # A second Escape does not close the menu; its Resume Driving button does.
                ctl("click", str(round(415 * args.scale)), str(round(413 * args.scale)))
                time.sleep(1.0)
                go()
                slow_since = None
                last_moved = max(last_moved, time.time() - 10)
                continue
            if now - last_moved > 25:
                # Not getting anywhere: assume a menu is up and restart the race.
                restarts += 1
                release_all()
                ctl("shot", f"soak-restart-{restarts}")
                ctl("click", str(round(319 * args.scale)), str(round(116 * args.scale)))
                time.sleep(8)
                go()
                last_moved, slow_since = time.time(), None
                if roads:
                    roads.cur = None
            elif slow_since and now - slow_since > 1.5:
                # Stuck against something: back out, wheel turned so the nose swings
                # towards where we want to go (or a random way without a road map).
                unsticks += 1
                side = ("Left" if target_side > 0 else "Right") if roads else random.choice(["Left", "Right"])
                release_all()
                if args.pad:
                    pad("abs", "X", -20000 if side == "Left" else 20000)
                    pad("abs", "Z", 255)
                else:
                    hold("Down", True)
                    hold(side, True)
                time.sleep(2.2)
                release_all()
                go()
                time.sleep(1.0)
                slow_since = None
            elif roads and cur and cur[4]:
                fx, fz, rx, rz = cur[4]
                n = math.hypot(fx, fz) or 1e-9
                fx, fz = fx / n, fz / n
                # The camera trails the car; the car is a few metres ahead of it.
                pos = (cur[2][0] + fx * 6.0, cur[2][2] + fz * 6.0)
                target, d, turn = roads.step(pos, (fx, fz))
                off.append(d)
                tx, tz = target[0] - pos[0], target[1] - pos[1]
                target_side = tx * rx + tz * rz           # > 0: target is to the right
                err = math.atan2(target_side, tx * fx + tz * fz)
                want = args.speed
                if turn > math.radians(25) or abs(err) > math.radians(30):
                    want = 7.0
                if args.pad:
                    # Analog: stick in proportion to the error, trigger in proportion to
                    # the speed still missing, left trigger when well over.
                    pad("abs", "X", int(max(-1.0, min(1.0, err / math.radians(30))) * 32767) // 512 * 512)
                    pad("abs", "RZ", int(max(0.0, min(1.0, (want - speed) / 6.0)) * 255) // 8 * 8)
                    pad("abs", "Z", 200 if speed > want + 4 and speed > 6 else 0)
                    continue_keys = False
                else:
                    continue_keys = True
                # Keys are all or nothing: full lock for a big error, short taps for a small one.
                if continue_keys:
                    key = "Right" if err > 0 else "Left"
                    hold("Left" if key == "Right" else "Right", False)
                    duty = min(1.0, abs(err) / math.radians(14))
                    if abs(err) < math.radians(2):
                        hold(key, False)
                    elif duty >= 1.0:
                        hold(key, True)
                    else:
                        hold(key, True)
                        time.sleep(duty * period)
                        hold(key, False)
                    hold("Up", speed < want)
                    hold("Down", speed > want + 4 and speed > 6)
            elif not roads and random.random() < 0.08:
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
                lane = ""
                if off:
                    off.sort()
                    lane = (f" lane: median {off[len(off) // 2]:.1f}m p90 {off[int(len(off) * 0.9)]:.1f}m "
                            f"within6m {100 * sum(1 for v in off if v <= 6) // len(off)}%")
                    off.clear()
                if cur:
                    log(f"t={now - start:.0f}s frames={cur[1]} driven={distance:.0f}m "
                        f"unsticks={unsticks} restarts={restarts} menus={menus} exceptions={exceptions()} rss={rss}kB "
                        f"heap={cur[3][0] / 1048576:.1f}/{cur[3][1] / 1048576:.0f}MB{lane}")
    finally:
        release_all()
    log(f"RESULT {result} after {time.time() - start:.0f}s: driven={distance:.0f}m unsticks={unsticks} "
        f"restarts={restarts} menus={menus} exceptions={exceptions()}")


main()
