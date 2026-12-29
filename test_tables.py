#!/usr/bin/env python3
"""Tests the tables: a full comparison with make.py on small sets and a random one on all sets, including tables6/."""
import os
import random
import subprocess

import verify
from make import explore, fen_of, mate_depths

random.seed(3)


def probe(nodes):
    text = "".join(f"{fen_of(b, 5, 5)} {'w' if w else 'b'}\n" for b, w in nodes)
    out = subprocess.run(["bin/probe"], input=text, text=True, capture_output=True, check=True)
    return out.stdout.split()


for fen in ("2k2/5/5/5/K3R", "2k2/5/5/P4/K4", "2k2/5/5/5/K2BN", "k1n2/5/5/5/K3R"):
    graph = explore((verify.parse(fen, 5, 5), True), 5, 5)
    depth = {s: mate_depths(graph, s, 5, 5) for s in (True, False)}
    nodes = list(graph)
    expected = ["W" if n in depth[n[1]] else "L" if n in depth[not n[1]] else "D" for n in nodes]
    got = probe(nodes)
    bad = sum(a != b for a, b in zip(expected, got))
    print(f"{fen}: positions {len(nodes)}, differences {bad} "
          f"(W {got.count('W')}, L {got.count('L')}, D {got.count('D')})", flush=True)
    assert len(got) == len(nodes) and not bad

nodes, children, six = [], [], 0
sets6 = sorted(n for n in os.listdir("tables6") if not n.endswith(".tmp"))
while len(nodes) < 30000 + 2000 * len(sets6):
    if len(nodes) < 30000:
        pieces = "Kk" + "".join(random.choices("QRBNPqrbnp", k=random.choice((1, 2, 3, 3, 3))))
    else:
        pieces = random.choice(sets6)
        if random.random() < 0.5:  # the same table, but with colours swapped
            pieces = pieces.swapcase()
    cells = ["."] * 25
    for piece, sq in zip(pieces, random.sample(range(25), len(pieces))):
        if piece not in "Pp" or 5 <= sq < 20:
            cells[sq] = piece
    board, white = tuple(cells), random.random() < 0.5
    if verify.in_check(board, not white, 5, 5):
        continue
    nodes.append((board, white))
    six += len(pieces) == 6
    children.append([(b, not white) for b in verify.legal(board, white, 5, 5).values()])
values = probe(nodes)
flat = iter(probe([c for cs in children for c in cs]))
for node, cs, value in zip(nodes, children, values):
    after = [next(flat) for _ in cs]
    if not cs:
        right = "L" if verify.in_check(*node, 5, 5) else "D"
    else:
        right = "W" if "L" in after else "D" if "D" in after else "L"
    assert value == right, (node, value, right)
print(f"random comparison: {len(nodes)} positions, {six} of them with 6 pieces ({len(sets6)} sets), differences 0")
