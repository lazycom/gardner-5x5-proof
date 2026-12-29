#!/usr/bin/env python3
"""Tests the tests: breaks verify5_english.cpp in one place at a time and looks whether test_verify5.py notices.

Usage: python3 test_mutants.py [numbers]     run it after every change of verify5_english.cpp
Needs runs/task1.strategy and, for mutant 14, runs/test6.strategy (see README.md).
Two harmless mutants are left out: 'an entry "no position" is safe' (the checker never asks about such positions)
and "5 pieces without a table are looked up in the file" (the lines of the file are checked in any case).
"""
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPLY = '        if (!reliable(next)) reject(where + ": no safe answer'
WRONG = "if (want != entry(t, i)) reject"
MUTANTS = {
    "00": ("unchanged, must pass", []),
    "01": ("'-' is accepted for checkmate", [("if (moves || in_check(b, prover)) reject", "if (moves) reject")]),
    "02": ("in a line, check to the side not to move is not tested", [("if (in_check(b, !prover)) reject", "if (false) reject")]),
    "03": ("at the start, check to the side not to move is not tested", [("if (in_check(start, !start.white)) reject", "if (false) reject")]),
    "04": ("lines are checked only in the first chunk", [
        ("check_line(next_line(text, p), prover);", "{ const Fields f = next_line(text, p); if (!i) check_line(f, prover); }")]),
    "05": ("promotion replies are not checked", [(REPLY, REPLY.replace("if (", "if (piece == b.c[a] && "))]),
    "06": ("promotion to a knight is not checked", [(REPLY, REPLY.replace("if (", "if ((piece == b.c[a] || (piece | 32) != 'n') && "))]),
    "07": ("a table loss counts as safe", [("return v == DRAW || v == WIN;", "return v != NONE;")]),
    "09": ("a loss counts as safe in a mirrored table", [
        ("return t < 0 ? int(NO_TABLE) : entry(tables[t], table_index(tables[t], o));",
         "if (t < 0) return NO_TABLE; const int v = entry(tables[t], table_index(tables[t], o)); return v == LOSS ? int(DRAW) : v;")]),
    "10": ("piece counters in base 4", [
        ("{1, 5, 25, 125, 625, 3125, 15625, 78125, 390625, 1953125}", "{1, 4, 16, 64, 256, 1024, 4096, 16384, 65536, 262144}")]),
    "11": ("replies to the start are not checked", [('else check_replies(start, "start");', "")]),
    "12": ("a repeated position is allowed", [("if (std::adjacent_find(known.begin(), known.end()) != known.end()) reject", "if (false) reject")]),
    "13": ("6 pieces without a table are safe without a line", [
        ("    if (v != NO_TABLE) return v ==", "    if (v == NO_TABLE && pieces(b) == 6) return true;\n    if (v != NO_TABLE) return v ==")]),
    "14": ("6-piece tables are not checked", [
        ("parallel(order.size(), [&](size_t i) {", "parallel(order.size(), [&](size_t i) { if (tables[order[i]].name.size() > 5) return;")]),
    "15": ("in the tables only White to move is checked", [("for (uint64_t i = 0; i < t.size; i++) {\n", "for (uint64_t i = t.size / 2; i < t.size; i++) {\n")]),
    "16": ("the last table of the list is not checked", [("parallel(order.size(), [&]", "parallel(order.size() - !order.empty(), [&]")]),
    "17": ("a checkmate in a table may be stored as a draw", [
        (WRONG, "if (want != entry(t, i) && !(want == LOSS && entry(t, i) == DRAW && in_check(b, b.white))) reject")]),
    "18": ("a loss in a table may be stored as a win", [(WRONG, "if (want != entry(t, i) && !(want == LOSS && entry(t, i) == WIN)) reject")]),
    "19": ("extra bytes in a table are allowed", [("if (!in || in.peek() != EOF) reject", "if (!in) reject")]),
}
# For speed the copy checks only the table named in CHANGED_TABLE; without it, none
FAST = ("    std::sort(order.begin(), order.end(),",
        '    { const char* only = getenv("CHANGED_TABLE"); std::erase_if(order, [&](size_t i) { return !only || tables[i].name != only; }); }\n'
        "    std::sort(order.begin(), order.end(),")


def notices(number):
    with open(os.path.join(HERE, "verify5_english.cpp"), encoding="utf-8") as f:
        source = f.read()
    for old, new in MUTANTS[number][1] + [FAST]:
        assert source.count(old) == 1, f"mutant {number}: this place in verify5_english.cpp has changed, correct the list: {old}"
        source = source.replace(old, new)
    strategy = "runs/test6.strategy" if number == "14" else "runs/task1.strategy"
    with tempfile.TemporaryDirectory() as tmp:
        with open(os.path.join(tmp, "verify5_english.cpp"), "w", encoding="utf-8") as f:
            f.write(source)
        shutil.copy(os.path.join(HERE, "build.sh"), tmp)
        for name in ("tools", "tables", "tables6", "runs"):
            os.symlink(os.path.join(HERE, name), os.path.join(tmp, name))
        subprocess.run(["./build.sh", "verify5_english"], cwd=tmp, check=True, capture_output=True)
        os.symlink(os.path.join(HERE, "bin/probe"), os.path.join(tmp, "bin/probe"))
        run = subprocess.run([sys.executable, os.path.join(HERE, "test_verify5.py"), strategy], cwd=tmp, text=True, capture_output=True)
    last = (run.stdout.strip().splitlines() or [""])[-1]
    # A crash of the test itself does not count: it must notice the mutant by a failed experiment
    assert last == "ALL TESTS PASSED" or last.startswith("FAILURES"), run.stderr[-2000:]
    return run.returncode != 0, last


missed = 0
for number in sys.argv[1:] or MUTANTS:
    noticed, last = notices(number)
    right = noticed == (number != "00")
    missed += not right
    print(f"{'ok   ' if right else 'WRONG'} {number} {MUTANTS[number][0]}: {'noticed' if noticed else 'not noticed'} [{last}]", flush=True)
print("THE TESTS NOTICE ALL MUTANTS" if not missed else f"NOT AS EXPECTED: {missed}")
sys.exit(missed != 0)
