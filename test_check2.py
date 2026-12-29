#!/usr/bin/env python3
"""Tests the second checker, check2_english.mjs: rules against verify.py, and damaged files. python3 test_check2.py [file.strategy]"""
import os, random, re, shutil, subprocess, sys, tempfile
import verify
from make import fen_of

random.seed(11)
SRC = sys.argv[1] if len(sys.argv) > 1 else "runs/task1.strategy"
good = open(SRC, encoding="utf-8").read().splitlines()
tmp = tempfile.mkdtemp()
path = os.path.join(tmp, "x.strategy")
# the same program with tiny chunks: tests the chunk borders
tiny = os.path.abspath("check2_tiny.mjs")
src = open("check2_english.mjs", encoding="utf-8").read()
assert src.count("CHUNK = 1 << 23") == 1
open(tiny, "w", encoding="utf-8").write(src.replace("CHUNK = 1 << 23", "CHUNK = 1 << 9"))
fails = 0

def run(lines, prog="check2_english.mjs", share="0", raw=None, cwd=None):
    open(path, "w", encoding="utf-8").write(raw if raw is not None else "\n".join(lines) + "\n")
    p = subprocess.run(["node", os.path.abspath(prog), path, share, "2"], capture_output=True, text=True, cwd=cwd)
    ok = p.returncode == 0 and "ACCEPTED" in p.stdout
    assert ok or (p.returncode == 1 and "REJECTED" in p.stdout and "TypeError" not in p.stdout), (p.returncode, p.stdout[-500:], p.stderr[-500:])
    return ok, p.stdout.strip().splitlines()[-1]

def expect(what, want, got):
    global fails
    fails += got[0] != want
    print(("ok    " if got[0] == want else "WRONG ") + f"{what}: {got[1][:110]}", flush=True)

try:
    # 1. Rules: random positions, all moves and check
    pos = []
    while len(pos) < 20000:
        b = ["."] * 25
        n = random.randint(0, 18)
        cells = random.sample(range(25), n + 2)
        b[cells[0]], b[cells[1]] = "K", "k"
        for c in cells[2:]:
            b[c] = random.choice("PPNBRQppnbrq" if 5 <= c < 20 else "NBRQnbrq")
        pos.append((tuple(b), random.random() < 0.5))
    text = "".join(f"{fen_of(b, 5, 5)} {'w' if w else 'b'}\n" for b, w in pos)
    out = subprocess.run(["node", "check2_english.mjs", "moves"], input=text, capture_output=True, text=True, check=True).stdout.split("\n")
    wrong = 0
    for (b, w), line in zip(pos, out):
        want = " ".join(sorted(verify.move_name(m, 5) for m in verify.legal(b, w, 5, 5))) + (" +" if verify.in_check(b, w, 5, 5) else "")
        wrong += want != line
    fails += wrong > 0
    print(f"rules: positions {len(pos)}, differences from verify.py {wrong}")

    # 2. A good file, large and tiny chunks
    expect("original file", True, run(good))
    expect("original file, tiny chunks", True, run(good, tiny))
    expect("lines in another order, tiny chunks", True, run(good[:4] + random.sample(good[4:], len(good) - 4), tiny))

    # 3. Damage: every one must be rejected
    H = 4
    for k in range(6):
        i = random.randrange(H + 1, len(good))
        expect("line missing", False, run(good[:i] + good[i + 1:], tiny if k % 2 else "check2_english.mjs"))
    for _ in range(4):
        i = random.randrange(H, len(good))
        fen, mv, z = good[i].split()
        b = verify.parse(fen, 5, 5)
        names = {verify.move_name(m, 5) for m in verify.legal(b, True, 5, 5)}
        bad = next(a for a in (f"{x}{y}{u}{v}" for x in "abcde" for y in "12345" for u in "edcba" for v in "54321") if a not in names)
        expect("impossible move", False, run(good[:i] + [f"{fen} {bad} 0"] + good[i + 1:]))
    i = random.randrange(H, len(good))
    expect("line twice", False, run(good + [good[i]]))
    expect("false stalemate", False, run(good[:i] + [good[i].split()[0] + " - 0"] + good[i + 1:]))
    expect("truncated file", False, run(None, raw="\n".join(good)[:-3]))
    expect("empty file", False, run(None, raw=""))
    expect("header only", False, run(good[:4]))
    expect("claim for Black", False, run([good[0], "claim black holds"] + good[2:]))
    expect("another board", False, run(["board 5 6"] + good[1:]))
    # checkmate by a queen protected by a rook
    mate = "4k/5/5/qr3/K4"
    b = verify.parse(mate, 5, 5)
    assert verify.in_check(b, True, 5, 5) and not verify.legal(b, True, 5, 5)
    expect("checkmate of White passed off as stalemate", False, run(good + [mate + " - 0"]))

    # 4. A move replaced by a losing one: take positions where another move allows a reply that is not listed
    n = 0
    have = {l.split()[0] for l in good[H:]}
    while n < 4:
        i = random.randrange(H, len(good))
        fen, mv, z = good[i].split()
        b = verify.parse(fen, 5, 5)
        for m, new in verify.legal(b, True, 5, 5).items():
            if sum(c != "." for c in new) > 7 and any(fen_of(r, 5, 5) not in have for r in verify.legal(new, False, 5, 5).values()):
                expect("another move", False, run(good[:i] + [f"{fen} {verify.move_name(m, 5)} 0"] + good[i + 1:]))
                n += 1
                break

    # 5. Damaged tables: a copy of the directory with one changed result; the small sets are checked completely
    box = os.path.join(tmp, "box")
    os.makedirs(box + "/tables"); os.makedirs(box + "/tables6")
    for f in os.listdir("tables"):
        os.symlink(os.path.abspath("tables/" + f), f"{box}/tables/{f}")
    for name in random.sample([f for f in os.listdir("tables") if len(f) == 4], 4):
        data = bytearray(open("tables/" + name, "rb").read())
        while True:
            at = random.randrange(len(data) * 4)
            old = data[at // 4] >> at % 4 * 2 & 3
            if old != 3:
                break
        data[at // 4] ^= (old ^ (old + 1) % 3) << at % 4 * 2
        os.unlink(f"{box}/tables/{name}"); open(f"{box}/tables/{name}", "wb").write(data)
        # only sets of up to 4 pieces: those with 5 cannot be removed, so share 1 is used on a cut-down copy of the program
        cut = src.replace("i => {\n      if (share < 1", "i => {\n      if (tables[i / 1250 | 0].name.length > 4) return 0;\n      if (share < 1")
        assert cut != src
        open(tiny, "w", encoding="utf-8").write(cut)
        expect(f"table {name}, result {old} → {(old + 1) % 3}", False, run(good, tiny, "1", cwd=box))
        os.unlink(f"{box}/tables/{name}"); os.symlink(os.path.abspath("tables/" + name), f"{box}/tables/{name}")
    expect("tables of up to 4 pieces intact", True, run(good, tiny, "1", cwd=box))
finally:
    shutil.rmtree(tmp); os.path.exists(tiny) and os.unlink(tiny)
print("ALL CORRECT" if not fails else f"ERRORS {fails}")
sys.exit(fails > 0)
