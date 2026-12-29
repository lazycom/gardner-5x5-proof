#!/usr/bin/env python3
"""Compares three implementations of the rules: verify.py, chess5.hpp (search) and verify5_english.cpp (checker)."""
import random
import subprocess

import verify
from make import fen_of

START = "rnbqk/ppppp/5/PPPPP/RNBQK"
random.seed(2)


def perft(board, white, depth):
    if depth == 0:
        return 1
    return sum(perft(b, not white, depth - 1) for b in verify.legal(board, white, 5, 5).values())


def random_position():
    while True:
        cells = ["."] * 25
        pieces = "Kk" + "".join(random.choices("QRBNPPqrbnpp", k=random.randint(1, 9)))
        for piece, sq in zip(pieces, random.sample(range(25), len(pieces))):
            if piece not in "Pp" or 5 <= sq < 20:
                cells[sq] = piece
        board, white = tuple(cells), random.random() < 0.5
        if not verify.in_check(board, not white, 5, 5):
            return board, white


cases = [(verify.parse(START, 5, 5), True, d) for d in range(1, 5)]
cases += [(*random_position(), 2) for _ in range(1500)]


def fast(program, cases):
    text = "".join(f"{fen_of(b, 5, 5)} {'w' if w else 'b'} {d}\n" for b, w, d in cases)
    out = subprocess.run([program], input=text, text=True, capture_output=True, check=True).stdout
    result = list(map(int, out.split()))
    assert len(result) == len(cases)
    return result


# 1. Both C++ programs against Python
slow = [perft(*c) for c in cases]
for program in ("bin/perft", "bin/perft_verify5"):
    got = fast(program, cases)
    bad = [(c, f, s) for c, f, s in zip(cases, got, slow) if f != s]
    print(f"{program} and verify.py: cases {len(cases)}, positions {sum(slow)}, differences {len(bad)}")
    assert not bad, bad[:3]
# 2. The C++ programs against each other: more cases, and deeper
START_BOARD = verify.parse(START, 5, 5)
many = [(START_BOARD, True, 7)] + [(*random_position(), 3) for _ in range(40000)]
a, b = fast("bin/perft", many), fast("bin/perft_verify5", many)
bad = [c for c, x, y in zip(many, a, b) if x != y]
print(f"search and checker: cases {len(many)}, positions {sum(a)}, differences {len(bad)}")
assert not bad, bad[:3]
