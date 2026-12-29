#!/usr/bin/env python3
"""Tests verify.py. Usage: python3 test.py (needs krk8.proof and kpk_b.proof.black).

python-chess is in testlibs and is needed only here; verify.py itself does not depend on it.
"""
import os
import random
import sys
import tempfile

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "testlibs"))
import chess

import verify
from make import fen_of

random.seed(1)


def accepted(lines):
    with tempfile.NamedTemporaryFile("w", suffix=".proof", delete=False) as f:
        f.write("\n".join(lines) + "\n")
    try:
        verify.verify(f.name)
        return True
    except (verify.Rejected, ValueError):
        return False
    finally:
        os.unlink(f.name)


def rules(count):
    """Moves, check and checkmate agree with python-chess on random 8x8 positions."""
    done = mates = checks = 0
    while done < count:
        cells = ["."] * 64
        pieces = "Kk" + "".join(random.choices("QRBNPqrbnp", k=random.randint(1, 12)))
        for piece, sq in zip(pieces, random.sample(range(64), len(pieces))):
            if piece in "Pp" and not 8 <= sq < 56:
                continue
            cells[sq] = piece
        board, white = tuple(cells), random.random() < 0.5
        if verify.in_check(board, not white, 8, 8):
            continue
        other = chess.Board(f"{fen_of(board, 8, 8)} {'w' if white else 'b'} - - 0 1")
        expected = {m.uci() for m in other.legal_moves
                    if not (other.piece_type_at(m.from_square) == chess.PAWN
                            and abs(m.to_square - m.from_square) == 16)}
        mine = {verify.move_name(m, 8) for m in verify.legal(board, white, 8, 8)}
        assert mine == expected, (other.fen(), mine ^ expected)
        check = verify.in_check(board, white, 8, 8)
        assert check == other.is_check(), other.fen()
        checks += check
        mates += check and not mine
        done += 1
    print(f"rules: {count} positions agree ({checks} of them checks, {mates} checkmates)")


def tamper(path, count):
    """Damaged proofs must be rejected."""
    with open(path) as f:
        good = f.read().splitlines()
    assert accepted(good)
    wins = "wins" in good[1]
    side, goal = good[1].split()[1:]
    results = {}

    def expect_rejected(kind, lines):
        ok, total = results.get(kind, (0, 0))
        results[kind] = (ok + (not accepted(lines)), total + 1)

    for i in random.sample(range(4, len(good)), count):
        fen, move, rank = good[i].split()

        def replaced(line):
            return good[:i] + [line] + good[i + 1:]
        expect_rejected("line removed", good[:i] + good[i + 1:])
        expect_rejected("line repeated", good + [good[i]])
        expect_rejected("impossible move", replaced(f"{fen} {move[2:4]}{move[:2]} {rank}"))
        expect_rejected("'-' instead of a move", replaced(f"{fen} - {rank}"))
        if wins:
            expect_rejected("rank too high", replaced(f"{fen} {move} 999"))
    other = "black" if side == "white" else "white"
    expect_rejected("the other side", [good[0], f"claim {other} {goal}"] + good[2:])
    if not wins:
        expect_rejected("a draw claimed as a win", [good[0], f"claim {side} wins"] + good[2:])
    print(f"damage to {path}:")
    for kind, (ok, total) in results.items():
        print(f"  {kind}: rejected {ok} of {total}")
        assert ok == total, kind


def play(path, games):
    """Games that follow the proof against random replies; python-chess is the referee."""
    with open(path) as f:
        lines = [line.split() for line in f]
    start, table = lines[2][1], {p[0]: p[1] for p in lines[3:]}
    longest = 0
    for _ in range(games):
        board = chess.Board(f"{start} w - - 0 1")
        n = 0
        while not board.is_checkmate():
            assert not board.is_stalemate() and n < 50
            board.push_uci(table[board.board_fen()])
            n += 1
            if not board.is_checkmate():
                board.push(random.choice(list(board.legal_moves)))
        longest = max(longest, n)
    print(f"games: {games} of {games} ended in checkmate, the longest took {longest} moves")


rules(20000)
tamper("krk8.proof", 40)
tamper("kpk_b.proof.black", 10)
play("krk8.proof", 1000)
print("ALL CHECKS PASSED")
