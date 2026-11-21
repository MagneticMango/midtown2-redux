"""Read the roads from a city's AI map (city/<name>.bai inside mm2core.ar).

    uv run --no-project tools/bai.py <file.bai> <out.json>

The record layout follows the game's own reader (the function at 0x544770, called once
per road from the "Parse BAI" step of the AI map set-up). Only what a driver needs is
kept: for each road its two end intersections and, per direction, the lane centre lines.
The supplemental file (<name>_sup.bai, extra roads) is not read. Checked against the
game: road ends that share an intersection meet within about 15 m, lane points run in
driving direction, and live car positions fall on the lanes. Output is derived from game
data: keep it under work/.
"""
import json
import struct
import sys


class Reader:
    def __init__(self, data):
        self.d, self.o = data, 0

    def take(self, fmt):
        vals = struct.unpack_from("<" + fmt, self.d, self.o)
        self.o += struct.calcsize("<" + fmt)
        return vals

    def vec3s(self, n):
        vals = self.take(f"{3 * n}f")
        return [vals[i:i + 3] for i in range(0, 3 * n, 3)]

    def skip(self, n):
        self.o += n


def read_side(r, nverts):
    """One direction of travel: lane counts, then per-lane arrays."""
    lanes, has_a, has_b, extra, flags = r.take("5h")
    total = lanes + extra
    r.skip(total * nverts * 4)      # per-lane distances along the road
    r.skip(total * 4)
    r.skip(0x28)
    lane_verts = r.vec3s(total * nverts)
    if has_a:
        r.skip(nverts * 12)
    if has_b:
        r.skip(nverts * 12)
    r.skip(nverts * 0x18)
    return lanes, [lane_verts[i * nverts:(i + 1) * nverts] for i in range(lanes)], flags


def read_end(r):
    (intersection,) = r.take("i")
    r.skip(6 + 4 + 12 + 12)
    return intersection


def main():
    data = open(sys.argv[1], "rb").read()
    r = Reader(data)
    magic, n_intersections, n_roads = r.take("4shh")
    assert magic == b"CAI1", magic
    roads = []
    for index in range(n_roads):
        road_id, nverts, _, nrooms = r.take("4h")
        assert road_id == index, f"road {index}: read id {road_id} at offset {r.o}: layout mismatch"
        r.skip(nrooms * 2)
        r.skip(8)
        lanes_a, verts_a, flags_a = read_side(r, nverts)
        lanes_b, verts_b, flags_b = read_side(r, nverts)
        r.skip(nverts * 4)
        centre = r.vec3s(nverts)
        r.skip(4 * nverts * 12)
        end_a = read_end(r)
        end_b = read_end(r)
        roads.append({"id": road_id, "from": end_a, "to": end_b, "centre": centre,
                      "lanes_a": verts_a, "lanes_b": verts_b,
                      "flags_a": flags_a, "flags_b": flags_b})
    json.dump({"intersections": n_intersections, "roads": roads}, open(sys.argv[2], "w"))
    total = sum(len(x["centre"]) for x in roads)
    print(f"{n_roads} roads, {n_intersections} intersections, {total} centre-line points, "
          f"parsed {r.o} of {len(data)} bytes")
    for x in roads[:3]:
        print(x["id"], x["from"], "->", x["to"], "lanes", len(x["lanes_a"]), len(x["lanes_b"]),
              "first", [round(v, 1) for v in x["centre"][0]], "last", [round(v, 1) for v in x["centre"][-1]])
        if x["lanes_a"]:
            print("   lane a0 first", [round(v, 1) for v in x["lanes_a"][0][0]], "last", [round(v, 1) for v in x["lanes_a"][0][-1]])
        if x["lanes_b"]:
            print("   lane b0 first", [round(v, 1) for v in x["lanes_b"][0][0]], "last", [round(v, 1) for v in x["lanes_b"][0][-1]])


if __name__ == "__main__":
    main()
