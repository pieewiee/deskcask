#!/usr/bin/env python3
"""Filter a local Click-to-Run CLSID export for missing classes with installed servers.

Usage: c2r-classes.py clsid.reg <prefix>/pfx office-classes.reg
The expected source key is defined in SRC below. Keep both registry files private.
"""
import os, re, sys

src, pfx, dst = sys.argv[1:4]
SRC = "HKLM\\SOFTWARE\\Microsoft\\Office\\ClickToRun\\REGISTRY\\MACHINE\\Software\\Classes\\CLSID"
DST = "HKEY_LOCAL_MACHINE\\Software\\Classes\\CLSID"


def exists_nocase(winpath):
    """Look up a Windows path case-insensitively."""
    cur = os.path.join(pfx, "drive_c")
    for part in winpath[3:].split("\\"):
        try:
            hit = next((e for e in os.listdir(cur) if e.lower() == part.lower()), None)
        except OSError:
            return False
        if hit is None:
            return False
        cur = os.path.join(cur, hit)
    return True


have = set(m.lower() for m in re.findall(r"Classes\\\\CLSID\\\\(\{[0-9A-Fa-f-]{36}\})\]", open(os.path.join(pfx, "system.reg"), errors="replace").read()))
blocks = re.split(r"\r?\n(?=\[)", open(src, errors="replace").read())
classes = {}  # {guid}: [blocks]
for b in blocks[1:]:
    m = re.match(r"\[" + re.escape(SRC) + r"\\(\{[0-9A-Fa-f-]{36}\})", b)
    if m:
        classes.setdefault(m.group(1), []).append(b)

out, skipped_have, skipped_file = [], 0, 0
for guid, bl in sorted(classes.items()):
    if guid.lower() in have:
        skipped_have += 1
        continue
    servers = re.findall(r'\\(?:InprocServer32|LocalServer32)\]\r?\n@="((?:[^"\\]|\\.)*)"', "\n".join(bl))
    paths = [re.sub(r"\\\\", r"\\", re.match(r'\\?"?([A-Za-z]:(?:\\\\[^"\\/]+)+?\.(?:dll|exe|ocx|olb|tlb))', s, re.I).group(1))
             for s in servers if re.match(r'\\?"?[A-Za-z]:', s)]
    if not paths or not all(exists_nocase(p) for p in paths):
        skipped_file += 1
        continue
    out += [b.replace("[" + SRC, "[" + DST, 1).rstrip() for b in bl]

with open(dst, "w") as f:
    f.write("Windows Registry Editor Version 5.00\n\n; Generated locally by tools/c2r-classes.py.\n"
            "; Missing Office COM classes for this prefix.\n\n")
    f.write("\n\n".join(out) + "\n")
print(f"{len(classes)} exported classes, {len(set(re.findall(r'CLSID.(.{38})', ' '.join(out))))} included, "
      f"{skipped_have} already registered, {skipped_file} without a local server")
