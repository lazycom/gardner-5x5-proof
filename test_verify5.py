#!/usr/bin/env python3
"""Damage tests for bin/verify5_english. Usage: python3 test_verify5.py runs/task1.strategy

If the file names sets of 6 pieces, their tables (from tables6/) are damaged too.
"""
import os
import random
import shutil
import subprocess
import sys
import tempfile

import verify
from make import covered, fen_of

random.seed(7)
HEAD = 4
with open(sys.argv[1], encoding="utf-8") as f:
    good = f.read().splitlines()
tmp = tempfile.mkdtemp()
path = os.path.join(tmp, "x.strategy")
named = good[2].split()[2:]


def run(lines, tables="tables", raw=None, tables6="tables6"):
    with open(path, "w", encoding="utf-8") as f:
        f.write(raw if raw is not None else "\n".join(lines) + "\n")
    p = subprocess.run(["bin/verify5_english", path, tables] + ([tables6] if named else []), text=True, capture_output=True)
    assert p.returncode in (0, 1), (p.returncode, p.stderr)
    assert (p.returncode == 0) == ("PROVEN" in p.stdout)
    return p.returncode == 0, p.stdout.strip().splitlines()[-1]


def mirror(line):  # the same proof with colours swapped
    fen, move, zero = line.split()
    turn = lambda s: "/".join(reversed(s.swapcase().split("/")))
    rank = lambda c: str(6 - int(c))
    if move != "-":
        move = move[0] + rank(move[1]) + move[2] + rank(move[3]) + move[4:]
    return f"{turn(fen)} {move} {zero}"


failures = 0


def rejected(kind, variants, tables="tables"):
    global failures
    results = [run(v, tables) for v in variants]
    caught = sum(not ok for ok, _ in results)
    failures += caught != len(results)
    print(f"  {kind}: rejected {caught} of {len(results)}   [{results[0][1][:90]}]", flush=True)


def with_line(i, line):
    return good[:i] + [line] + good[i + 1:]


rows = random.sample(range(HEAD, len(good)), 40)
split = {i: good[i].split() for i in rows}
print("damage to the file:")
rejected("line removed", [good[:i] + good[i + 1:] for i in rows])
rejected("line repeated", [good + [good[i]] for i in rows[:10]])
rejected("move reversed", [with_line(i, f"{p} {m[2:4]}{m[:2]} 0") for i, (p, m, _) in split.items()])
rejected("stalemate instead of a move", [with_line(i, f"{p} - 0") for i, (p, m, _) in split.items()])
rejected("third field is not 0", [with_line(i, f"{p} {m} 1") for i, (p, m, _) in list(split.items())[:5]])
rejected("extra space", [with_line(i, f"{p}  {m} 0") for i, (p, m, _) in list(split.items())[:5]])
rejected("malformed position", [with_line(rows[0], f"{p} a1a2 0") for p in
                           ("5/5/5/5/K4", "6/5/5/5/Kk3", "k4/5/5/5/K3P", "k4/5/5/K4", "k4/5/5/5/K3x", "kK3/5/5/5/KQ3")])
rejected("wrong header", [["board 8 8"] + good[1:], good[:1] + ["claim white wins"] + good[2:],
                             good[:1] + ["claim black holds"] + good[2:], good[:2] + ["tables 6"] + good[3:],
                             good[:2] + good[3:], good[:3] + ["start 1rk2/ppp2/5/PPP2/1RK2 b"] + good[4:],
                             good[:3] + ["start rnbqk/ppppp/5/PPPPP/RNBQK w"] + good[4:], good[:3]])
text = "\n".join(good) + "\n"
cut = [run(None, raw=text[:random.randrange(200, len(text) - 1)])[0] for _ in range(20)] + [run(None, raw="")[0]]
failures += any(cut)
print(f"  file truncated or empty: rejected {cut.count(False)} of {len(cut)}")


# Another legal move is sometimes correct too: Python decides, by the rules of verify.py
def probe(boards):
    text = "".join(f"{fen_of(b, 5, 5)} w\n" for b in boards)
    return subprocess.run(["bin/probe"], input=text, text=True, capture_output=True, check=True).stdout.split()


known = {verify.parse(line.split()[0], 5, 5) for line in good[HEAD:]}
bad, fine = [], {}
for i in random.sample(range(HEAD, len(good)), 400):
    fen, move, _ = good[i].split()
    moves = {verify.move_name(m, 5): b for m, b in verify.legal(verify.parse(fen, 5, 5), True, 5, 5).items()}
    others = [m for m in moves if m != move]
    if not others:
        continue
    other = random.choice(others)
    replies = list(verify.legal(moves[other], False, 5, 5).values())
    small = [b for b in replies if covered(b, named)]
    ok = all(b in known for b in replies if b not in small) and set(probe(small)) <= {"D", "W"}
    if ok:
        fine[i] = f"{fen} {other} 0"
    else:
        bad.append(with_line(i, f"{fen} {other} 0"))
rejected("another move, wrong according to Python", bad[:80])

print("damage to the tables:")
copy = os.path.join(tmp, "tables")


# CHANGED_TABLE: the table whose check must find the damage. The real checker does not know this variable,
# it is read only by the broken copies made by test_mutants.py, so that not all tables are checked every time
def damaged(kind, change, table=None):
    global failures
    shutil.rmtree(copy, ignore_errors=True)
    shutil.copytree("tables", copy)
    changed = change()
    os.environ["CHANGED_TABLE"] = table or changed
    ok, message = run(good, copy)
    del os.environ["CHANGED_TABLE"]
    failures += ok
    print(f"  {kind}: {'ACCEPTED!' if ok else 'rejected'}   [{message[:90]}]", flush=True)


def board_at(name, i):
    """Board and side to move for entry i of table name, None if there is no such position."""
    squares = []
    for _ in name:
        squares.append(i % 25)
        i //= 25
    squares.reverse()
    if len(set(squares)) < len(name) or any(p in "Pp" and not 5 <= s < 20 for p, s in zip(name, squares)):
        return None
    cells = ["."] * 25
    for p, s in zip(name, squares):
        cells[s] = p
    return tuple(cells), bool(i)


def mated(name, i):
    node = board_at(name, i)
    return node and verify.in_check(*node, 5, 5) and not verify.legal(*node, 5, 5)


def flip(name, old, new, only=lambda name, i: True):
    p = os.path.join(copy, name)  # a full path stays as it is
    with open(p, "r+b") as f:
        data = f.read()
        while True:
            i = random.randrange(len(data) * 4)
            if data[i // 4] >> i % 4 * 2 & 3 == old and only(os.path.basename(name), i):
                break
        f.seek(i // 4)
        f.write(bytes([data[i // 4] & ~(3 << i % 4 * 2) | new << i % 4 * 2]))
    return os.path.basename(name)


damaged("loss passed off as a draw", lambda: flip("KkPRp", 2, 0))
damaged("draw passed off as a loss", lambda: flip("KkPRp", 0, 2))
damaged("draw passed off as a win", lambda: flip("KkNQq", 0, 1))
damaged("position declared impossible", lambda: flip("KkPPp", 1, 3))
damaged("impossible position declared a draw", lambda: flip("KkP", 3, 0))
damaged("loss passed off as a win", lambda: flip("KkPRp", 2, 1))
damaged("checkmate passed off as a draw", lambda: flip("KkRQ", 2, 0, mated))
damaged("extra byte at the end", lambda: open(os.path.join(copy, "KkPRp"), "ab").write(b"\0"), "KkPRp")
damaged("table removed", lambda: os.remove(os.path.join(copy, "KkRr")), "KkRRr")
damaged("table truncated", lambda: os.truncate(os.path.join(copy, "KkPRp"), 1000), "KkPRp")
damaged("tables exchanged", lambda: shutil.copy(os.path.join(copy, "KkQ"), os.path.join(copy, "KkR")), "KkR")

if named:
    print("damage to the 6-piece tables:")
    copy6 = os.path.join(tmp, "tables6")

    def damaged6(kind, change, lines=good):
        global failures
        shutil.rmtree(copy6, ignore_errors=True)
        os.mkdir(copy6)
        for name in named:
            shutil.copy(os.path.join("tables6", name), copy6)
        os.environ["CHANGED_TABLE"] = change() or named[0]
        ok, message = run(lines, tables6=copy6)
        del os.environ["CHANGED_TABLE"]
        failures += ok
        print(f"  {kind}: {'ACCEPTED!' if ok else 'rejected'}   [{message[:90]}]", flush=True)

    flip6 = lambda old, new: flip(os.path.join(copy6, random.choice(named)), old, new)
    head = lambda names: good[:2] + [" ".join(["tables", "5"] + names)] + good[3:]
    nothing = lambda: None
    damaged6("loss passed off as a draw", lambda: flip6(2, 0))
    damaged6("loss passed off as a win", lambda: flip6(2, 1))
    damaged6("checkmate passed off as a draw", lambda: flip(os.path.join(copy6, named[-1]), 2, 0, mated))
    damaged6("draw passed off as a loss", lambda: flip6(0, 2))
    damaged6("draw passed off as a win", lambda: flip6(0, 1))
    damaged6("win declared impossible", lambda: flip6(1, 3))
    damaged6("table removed", lambda: os.remove(os.path.join(copy6, named[0])))
    damaged6("table truncated", lambda: os.truncate(os.path.join(copy6, named[0]), 1000))
    damaged6("set named twice", nothing, head(named + named[:1]))
    damaged6("foreign set name", nothing, head(named + ["Kk/../"]))
    damaged6("sets not named, and the positions are not in the file", nothing, head([]))
    if len(named) > 1:
        damaged6("tables exchanged", lambda: os.path.basename(shutil.copy(os.path.join(copy6, named[0]), os.path.join(copy6, named[1]))))

# Four equal pieces must not pass for another set (with 2 bits per kind, 4 pawns would look like a knight)
trap = [good[0], good[1], "tables 5"]
for fen in ("k4/5/PP3/PP3/K4", "k4/pp3/pp3/5/K4", "k4/5/NN3/NN3/K4", "kqq2/qq3/5/5/4K"):
    ok, message = run(trap + [f"start {fen} w"])
    failures += ok
    print(f"  neither table nor line for {fen}: {'ACCEPTED!' if ok else 'rejected'}   [{message[:90]}]", flush=True)

print("false claims:")


def false_claims(kind, cases, reason=""):
    """cases: (side, start, turn, lines). Every case is repeated with colours swapped."""
    global failures
    results = []
    for side, fen, turn, lines in cases:
        turned = [mirror(x) for x in lines]
        for s, f, t, rows in ((side, fen, turn, lines),
                              ({"white": "black", "black": "white"}[side], mirror(f"{fen} - 0").split()[0], "wb"[turn == "w"], turned)):
            results.append(run([good[0], f"claim {s} holds", "tables 5", f"start {f} {t}"] + rows))
    caught = sum(not ok and reason in message for ok, message in results)
    failures += caught != len(results)
    print(f"  {kind}: rejected {caught} of {len(results)}   [{results[0][1][:90]}]", flush=True)


MATE = "1r2k/5/pp3/1q3/K4"  # White is already checkmated, 6 pieces
false_claims("checkmate listed as stalemate", [("white", MATE, "w", [f"{MATE} - 0"])], "this is not stalemate")
false_claims("start with the side not to move in check", [("white", "k3Q/5/5/5/K4", "w", [])], "side not to move is in check")
false_claims("line with the side not to move in check", [("white", "k4/5/5/5/K4", "w", ["k3Q/5/5/5/K4 a1a2 0"])], "side not to move is in check")
# Only the promotion of the black pawn defeats White, all other replies are safe
false_claims("a promotion reply forgotten", [("white", f, "b", []) for f in
                                         ("2KN1/5/5/Bk1p1/5", "1K3/5/B2kB/1p3/5", "2K1k/5/3b1/3p1/2B2")], "no safe answer")
false_claims("a knight promotion forgotten", [("white", f, "b", []) for f in
                                           ("2k2/5/2r2/K1p1Q/5", "5/5/2k2/Kbp1R/5", "2k2/1p3/1K3/2p1Q/5")], "no safe answer")
lost = []
while len(lost) < 20:  # lost according to the table: both the set itself and its mirror
    name = random.choice([n for n in os.listdir("tables") if len(n) == 5])
    node = board_at(name, random.randrange(25 ** 5, 2 * 25 ** 5))
    if node and not verify.in_check(node[0], False, 5, 5) and probe([node[0]]) == ["L"]:
        lost.append(("white", fen_of(node[0], 5, 5), "w", []))
false_claims("start lost according to the table", lost, "is not safe")

# A file of several 1 MB chunks: the error is in the last line. Lines with K, Q, R against a king are correct with any move
pads = set()
while len(pads) < 60000:
    a, b, c, d = random.sample(range(25), 4)
    cells = ["."] * 25
    cells[a], cells[b], cells[c], cells[d] = "KQRk"
    if tuple(cells) not in pads and not verify.in_check(tuple(cells), False, 5, 5):
        pads.add(tuple(cells))
wide = lambda b: "/".join("".join(b[y * 5:y * 5 + 5]).replace(".", "1") for y in range(4, -1, -1))
pads = [f"{wide(b)} {verify.move_name(next(iter(verify.legal(b, True, 5, 5))), 5)} 0" for b in sorted(pads)]
fen = pads[-1].split()[0]
ok, message = run(good + pads[:-1] + [f"{fen} - 0"])
size = os.path.getsize(path) / 2 ** 20
failures += ok or fen not in message or size < 2
print(f"  error in the last line of a file of {size:.1f} MB: {'ACCEPTED!' if ok else 'rejected'}   [{message[:90]}]", flush=True)

# The file is replaced during the check: the verdict must still name the position that was checked
few = os.path.join(tmp, "few")
os.mkdir(few)
for name in ("Kk", "KkQ", "KkQQ", "KkQQQ"):
    shutil.copy(os.path.join("tables", name), few)
old, new = "k1111/11111/5/11111/1Q11K", "rnbqk/ppppp/5/PPPPP/RNBQK"
with open(path, "w", encoding="utf-8") as f:
    f.write(f"board 5 5\nclaim white holds\ntables 5\nstart {old} w\n")
p = subprocess.Popen(["bin/verify5_english", path, few], stdout=subprocess.PIPE, text=True)
p.stdout.readline()
with open(path, "r+", encoding="utf-8") as f:
    f.seek(f.read().index(old))
    f.write(new)
verdict = p.communicate()[0].strip().splitlines()[-1]
failures += old not in verdict or new in verdict
print(f"  file replaced during the check: {verdict[:90]}")

print("must be accepted:")

start = good[3].split()
flipped = [good[0], "claim black holds", good[2],
           f"start {mirror(start[1] + ' - 0').split()[0]} {'b' if start[2] == 'w' else 'w'}"] + [mirror(x) for x in good[HEAD:]]
swapped = list(good)
for i, line in fine.items():
    swapped[i] = line
for kind, lines in (("original file", good), (f"{len(fine)} moves replaced by other correct ones", swapped), ("colours swapped: Black does not lose", flipped)):
    ok, message = run(lines)
    failures += not ok
    print(f"  {kind}: {message[:120]}", flush=True)
shutil.rmtree(tmp)
print("ALL TESTS PASSED" if not failures else f"FAILURES: {failures}")
sys.exit(failures != 0)
