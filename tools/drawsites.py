"""Which game code draws what: reads the .sites file written next to a frame dump
(scripts/ctl.sh <run> dump, module d3dtrace) and prints the frame's draws as a tree of the
game functions they came from.

  uv run --no-project tools/drawsites.py work/run/<run>/game/mm2fix.frame.sites [--depth N] [--min DRAWS]

Each line of the .sites file lists the stack values that point into the game's code,
nearest first. A value is taken as a return address when a call instruction ends right
before it and, for a direct call, the call's target is the function the previous return
address lies in. Calls through a pointer (virtual functions) cannot be checked that way
and are marked with '?': most are real, a few are left-overs on the stack.

The output is derived from the game and stays under work/."""
import argparse
import bisect
import struct
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


class Exe:
    def __init__(self, path):
        self.data = Path(path).read_bytes()
        pe = struct.unpack_from("<I", self.data, 0x3C)[0]
        n, = struct.unpack_from("<H", self.data, pe + 6)
        opt, = struct.unpack_from("<H", self.data, pe + 20)
        self.base, = struct.unpack_from("<I", self.data, pe + 24 + 28)
        self.sections = []
        for i in range(n):
            off = pe + 24 + opt + 40 * i
            vsize, vaddr, rsize, raw = struct.unpack_from("<4I", self.data, off + 8)
            self.sections.append((self.base + vaddr, rsize, raw))

    def read(self, va, n):
        for start, rsize, raw in self.sections:
            if start <= va and va + n <= start + rsize:
                return self.data[raw + va - start:raw + va - start + n]
        return None


def load_functions():
    starts, names = [], {}
    for line in (ROOT / "map/functions.tsv").read_text().splitlines()[1:]:
        f = line.split("\t")
        if len(f) < 3 or not f[1].isdigit() or int(f[1]) == 0:
            continue
        a = int(f[0], 16)
        starts.append(a)
        names[a] = f[2]
    starts.sort()
    return starts, names


def call_before(exe, ret):
    """('direct', target) or ('indirect', None) when a call instruction ends at `ret`."""
    b = exe.read(ret - 7, 7)
    if not b:
        return None
    if b[2] == 0xE8:
        return "direct", (ret + struct.unpack_from("<i", b, 3)[0]) & 0xFFFFFFFF
    if b[5] == 0xFF and (b[6] & 0x38) == 0x10 and (b[6] & 0xC0) in (0xC0, 0x00) and (b[6] & 7) not in (4, 5):
        return "indirect", None      # call reg / call [reg]
    if b[4] == 0xFF and (b[5] & 0xF8) == 0x50 and (b[5] & 7) != 4:
        return "indirect", None      # call [reg+disp8]
    if b[1] == 0xFF and ((b[2] & 0xF8) == 0x90 and (b[2] & 7) != 4 or b[2] == 0x15):
        return "indirect", None      # call [reg+disp32] / call [abs]
    if b[3] == 0xFF and b[4] == 0x54:
        return "indirect", None      # call [esp+disp8]
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("sites")
    ap.add_argument("--depth", type=int, default=7, help="callers shown per draw, counted from the draw outwards")
    ap.add_argument("--min", type=int, default=1, help="hide branches with fewer draws")
    ap.add_argument("--leaf", action="store_true", help="group by the innermost function first, callers below it")
    ap.add_argument("--exe", default=str(ROOT / "work/game/midtown2.exe"))
    args = ap.parse_args()
    exe = Exe(args.exe)
    starts, names = load_functions()

    def func_of(addr):
        i = bisect.bisect_right(starts, addr) - 1
        return starts[i] if i >= 0 else 0

    def resolve(target):  # a jump thunk counts as the function it jumps to
        b = exe.read(target, 5)
        if b and b[0] == 0xE9:
            return (target + 5 + struct.unpack_from("<i", b, 1)[0]) & 0xFFFFFFFF
        return target

    tree = {}
    stats = defaultdict(lambda: [0, 0, None])
    ndraws = 0
    for line in Path(args.sites).read_text().splitlines():
        head, _, tail = line.partition(":")
        h = head.split()
        cands = [int(x, 16) for x in tail.split()]
        chain, prev = [], None
        for r in cands:
            c = call_before(exe, r)
            if not c:
                continue
            f = func_of(r)
            if prev is None:
                chain.append((f, ""))
            elif c[0] == "direct":
                if resolve(c[1]) != prev and c[1] != prev:
                    continue
                chain.append((f, ""))
            else:
                chain.append((f, "?"))
            prev = f
            if len(chain) >= args.depth:
                break
        ndraws += 1
        key = tuple(chain) if args.leaf else tuple(reversed(chain))
        node = tree
        for i in range(len(key)):
            node = node.setdefault(key[i], {})
            s = stats[key[:i + 1]]
            s[0] += 1
            s[1] += int(h[1])
            if s[2] is None:
                s[2] = f"draw {h[0]} at {h[3]} {h[4]} {h[5]}" + (" blended" if h[6] != "0" else "") + (" lit" if h[8] != "0" else "")

    def show(node, path, indent):
        for k in sorted(node, key=lambda k: -stats[path + (k,)][0]):
            s = stats[path + (k,)]
            if s[0] < args.min:
                continue
            print(f"{'  ' * indent}{k[0]:08x}{k[1]} {names.get(k[0], '')[:40]:40s} {s[0]:5d} draws {s[1]:7d} vertices  first: {s[2]}")
            show(node[k], path + (k,), indent + 1)

    print(f"{ndraws} draws")
    show(tree, (), 0)


if __name__ == "__main__":
    sys.exit(main())
