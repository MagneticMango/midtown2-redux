"""Build map/functions.tsv, our map of midtown2.exe build 3393.

Inputs:
  work/ghidra/out/functions.tsv, function_strings.tsv   (scripts/analyze.sh)
  map/manual.tsv                                        (names we established by hand)

Every name carries its provenance:
  manual      from map/manual.tsv, with the note given there
  ghidra-fid  Ghidra recognised a known library function (compiler runtime)
  string      the function is the only one that refers to a message naming Class::Method
  string-hint several functions refer to messages naming the same Class::Method, or one
              function names several: the name is a hint about the class, not an identity

Run: uv run tools/buildmap.py
"""
import csv
import re
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "work/ghidra/out"
# A method name only counts when the message punctuates it like one ("X::Load()", "X::Load:",
# "X::Load - ..."). "mmGameMulti::Got Quit2Lobby message" names the class but no method.
METHOD = re.compile(r"\b([A-Za-z_][A-Za-z0-9_]*)::(~?[A-Za-z_][A-Za-z0-9_]*)(?=\(|:(?!:)|\)|,| ?->| -|\s*$| failed)")
CLASS_ONLY = re.compile(r"\b([a-z]{2,4}[A-Z][A-Za-z0-9_]*)::")


def read_tsv(path):
    with open(path, newline="", encoding="utf-8", errors="replace") as f:
        return list(csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE))


def main():
    funcs = read_tsv(OUT / "functions.tsv")
    mentions = defaultdict(Counter)  # function -> Counter of Class::Method it mentions
    class_hints = defaultdict(Counter)  # function -> classes named without a method
    for row in read_tsv(OUT / "function_strings.tsv"):
        text = row["string"] or ""
        found = METHOD.findall(text)
        for cls, meth in found:
            mentions[row["func_addr"]][f"{cls}::{meth}"] += 1
        if not found:
            for cls in CLASS_ONLY.findall(text):
                class_hints[row["func_addr"]][cls] += 1
    users = defaultdict(set)  # Class::Method -> functions mentioning it
    for addr, names in mentions.items():
        for name in names:
            users[name].add(addr)

    manual = {}
    manual_path = ROOT / "map/manual.tsv"
    if manual_path.exists():
        for row in read_tsv(manual_path):
            manual[row["addr"].lower().removeprefix("0x").zfill(8)] = (row["name"], row["note"])

    rows = []
    stats = Counter()
    for f in funcs:
        addr = f["addr"].lower().zfill(8)
        name, prov, note = "", "", ""
        if addr in manual:
            name, note = manual[addr]
            prov = "manual"
        elif f["source"] == "ANALYSIS" and not f["ghidra_name"].startswith(("FUN_", "thunk_FUN_")):
            name, prov = f["ghidra_name"], "ghidra-fid"
        elif addr in mentions:
            names = mentions[addr]
            best, _ = names.most_common(1)[0]
            if len(names) == 1 and len(users[best]) == 1:
                name, prov = best, "string"
            else:
                name, prov = best, "string-hint"
                note = "also: " + ", ".join(sorted(n for n in names if n != best)) if len(names) > 1 else \
                       f"{len(users[best])} functions mention this"
        elif addr in class_hints:
            name, prov = class_hints[addr].most_common(1)[0][0] + "::?", "string-hint"
            note = "message names the class only"
        stats[prov or "unnamed"] += 1
        rows.append((addr, f["size"], name, prov, note))

    missing = sorted(set(manual) - {r[0] for r in rows})
    for addr in missing:  # hand-named places Ghidra did not make a function of (data, call sites)
        rows.append((addr, "", manual[addr][0], "manual", manual[addr][1]))
        stats["manual"] += 1
    rows.sort()

    out = ROOT / "map/functions.tsv"
    with open(out, "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f, delimiter="\t", quoting=csv.QUOTE_NONE, escapechar="\\", lineterminator="\n")
        w.writerow(("addr", "size", "name", "provenance", "note"))
        w.writerows(rows)
    total = len(rows)
    print(f"{out.relative_to(ROOT)}: {total} entries")
    for k, v in stats.most_common():
        print(f"  {k:12} {v:5}  {100 * v / total:4.1f}%")


if __name__ == "__main__":
    main()
