#!/usr/bin/env python3
"""Tests bin/check_tables: 40 entries are damaged in a copy of the tables, and each one must be named."""
import os
import random
import shutil
import subprocess
import tempfile

random.seed(5)
here = os.path.dirname(os.path.abspath(__file__))
with tempfile.TemporaryDirectory() as tmp:
    shutil.copytree(os.path.join(here, "tables"), os.path.join(tmp, "tables"))
    folder = os.path.join(tmp, "tables")
    files = sorted(os.listdir(folder))
    damaged = {}
    while len(damaged) < 40:
        name = random.choice(files)
        path = os.path.join(folder, name)
        i = random.randrange(os.path.getsize(path) * 4)
        if (name, i) in damaged:
            continue
        with open(path, "r+b") as f:
            f.seek(i // 4)
            byte, shift = f.read(1)[0], i % 4 * 2
            old = byte >> shift & 3
            if old == 3 and len(damaged) >= 4:  # the first four are arbitrary, after that only real positions
                continue
            new = random.choice([v for v in range(3) if v != old])
            f.seek(i // 4)
            f.write(bytes([byte & ~(3 << shift) | new << shift]))
        damaged[name, i] = "DWLX"[old]
    run = subprocess.run([os.path.join(here, "bin/check_tables")], cwd=tmp, text=True, capture_output=True,
                         env={**os.environ, "SHOW": "1000000"})
found = {}
for line in run.stdout.splitlines():
    if line.startswith("ERROR "):
        parts = line.split()
        found[parts[1].split("/")[1], int(parts[3].rstrip(":"))] = parts[-1]
caught = sum(key in found for key in damaged)
restored = sum(found.get(key) == old for key, old in damaged.items())
print(f"damaged {len(damaged)}, caught {caught}, correct value restored for {restored}; messages in total {len(found)}")
assert run.returncode == 1 and caught == len(damaged)
