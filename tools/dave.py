"""Read the game's .ar archives (Angel Studios "DAVE" format).

    uv run --no-project tools/dave.py list <archive> [substring]
    uv run --no-project tools/dave.py extract <archive> <outdir> [substring]

Layout, as found by inspection: a 2048-byte header ("DAVE", file count, directory size,
name table size), then the directory (16 bytes per file: name offset, data offset, size,
stored size), then the name table (zero-terminated paths). Data is stored raw when size
equals stored size, otherwise deflated. Extracted files are game data: keep them under
work/.
"""
import struct
import sys
import zlib
from pathlib import Path


class Dave:
    def __init__(self, path):
        self.f = open(path, "rb")
        magic, count, dirsize, namesize = struct.unpack("<4sIII", self.f.read(16))
        if magic != b"DAVE":
            raise ValueError(f"{path}: not a DAVE archive with plain names (magic {magic!r})")
        self.f.seek(2048)
        directory = self.f.read(dirsize)
        names = self.f.read(namesize)
        self.entries = {}
        for i in range(count):
            name_off, data_off, size, stored = struct.unpack_from("<IIII", directory, i * 16)
            end = names.index(b"\0", name_off)
            self.entries[names[name_off:end].decode("latin1")] = (data_off, size, stored)

    def read(self, name):
        data_off, size, stored = self.entries[name]
        self.f.seek(data_off)
        data = self.f.read(stored)
        return data if stored == size else zlib.decompress(data, -15)


def safe_target(out, name):
    """Where an archive entry goes below `out`, or None when its name would lead outside
    (an absolute path, a drive letter, "..": the archives are untrusted downloads)."""
    parts = name.replace("\\", "/").split("/")
    if not name or name.startswith("/") or ":" in parts[0] or any(p in ("..", "") for p in parts):
        return None
    target = out.joinpath(*parts)
    return target if out.resolve() in target.resolve().parents else None


def main():
    cmd, archive = sys.argv[1], sys.argv[2]
    ar = Dave(archive)
    if cmd == "list":
        want = sys.argv[3].lower() if len(sys.argv) > 3 else ""
        for name, (_, size, stored) in sorted(ar.entries.items()):
            if want in name.lower():
                print(f"{size:10d} {stored:10d} {name}")
    elif cmd == "extract":
        out = Path(sys.argv[3])
        want = sys.argv[4].lower() if len(sys.argv) > 4 else ""
        n = 0
        for name in ar.entries:
            if want in name.lower() and not name.endswith("/"):
                target = safe_target(out, name)
                if target is None:
                    print(f"skipped (a name that leads out of the folder): {name!r}", file=sys.stderr)
                    continue
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(ar.read(name))
                n += 1
        print(f"extracted {n} files to {out}")


if __name__ == "__main__":
    main()
