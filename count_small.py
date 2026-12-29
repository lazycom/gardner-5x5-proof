#!/usr/bin/env python3
"""Compares the rules in verify.py with the numbers of unique positions, mates and stalemates published by K. Kryukov
(kirill-kryukov.com/chess/3x4-chess, 4x4-chess; for 3x3 discussion-board/viewtopic.php?t=344)."""
import itertools as I
import verify as V
KNOWN = {(3, 3, 3): (325, None, None), (3, 3, 4): (9309, None, None),
         (3, 4, 3): (1746, 29, 65), (3, 4, 4): (69556, 3376, 2666),
         (4, 4, 3): (3378, 19, 49), (4, 4, 4): (227362, 4568, 4356)}

def count(W, H, n):
    N = W * H
    maps = []
    for g in range(8 if W == H else 4):
        m = []
        for s in range(N):
            x, y = s % W, s // W
            if g & 1: x = W - 1 - x
            if g & 2: y = H - 1 - y
            if g & 4: x, y = y, x
            m.append(y * W + x)
        maps.append(m)
    total = mates = stale = 0
    for k, e in I.permutations(range(N), 2):
        rest = [s for s in range(N) if s not in (k, e)]
        for cells in I.combinations(rest, n - 2):
            for ps in I.product("PNBRQpnbrq", repeat=n - 2):
                if any(p == "P" and s >= N - W or p == "p" and s < W for p, s in zip(ps, cells)): continue
                b = ["."] * N
                b[k], b[e] = "K", "k"
                for p, s in zip(ps, cells): b[s] = p
                pawn = "P" in ps or "p" in ps
                if any([b[s] for s in m] < b for m in maps[1:2 if pawn else None]): continue
                b = tuple(b)
                if V.in_check(b, False, W, H): continue
                total += 1
                if not V.legal(b, True, W, H):
                    if V.in_check(b, True, W, H): mates += 1
                    else: stale += 1
    return total, mates, stale

bad = 0
for (W, H, n), want in KNOWN.items():
    got = count(W, H, n)
    ok = all(w is None or w == g for g, w in zip(got, want))
    bad += not ok
    print(f"{W}x{H}, {n} pieces: positions, mates, stalemates {got}; published {want}: {'MATCH' if ok else 'DIFFERENT'}", flush=True)
raise SystemExit(bad > 0)
