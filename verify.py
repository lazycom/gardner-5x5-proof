#!/usr/bin/env python3
"""Checker for chess proofs. It searches for nothing, it only checks.

Usage: python3 verify.py file.proof     (exit code 0 = proven, 1 = rejected)

File format:
    board 8 8                  width and height of the board
    claim white wins           white|black  wins|holds   (holds = does not lose)
    start <position> <w|b>     position in FEN notation, side to move
    <position> <move> <rank>   one line for every position in which the proving side is to move

wins:  after the move EVERY reply of the opponent leads to a line of the file with a SMALLER rank,
       or there is no reply and it is checkmate. A rank cannot decrease for ever, so mate is unavoidable.
holds: after the move EVERY reply leads to a line of the file (the rank is not used, 0 is written).
       No line is a checkmate of the proving side, so that side never loses.
       The move "-" means: there are no moves, stalemate.

Every line is checked separately from the others, so the check can be run in parallel.
Rules: no castling, no double pawn step, no en passant
(as in Gardner's 5x5 chess). For this reason an 8x8 board with pawns is not accepted.
"""
import sys

KING = [(1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (1, -1), (-1, 1), (-1, -1)]
KNIGHT = [(1, 2), (2, 1), (-1, 2), (-2, 1), (1, -2), (2, -1), (-1, -2), (-2, -1)]
STEPS = {"k": KING, "n": KNIGHT}
SLIDES = {"q": KING, "r": KING[:4], "b": KING[4:]}


class Rejected(Exception):
    pass


def need(condition, message):
    if not condition:
        raise Rejected(message)


# ---------- the rules of chess ----------
# Board: a tuple of characters, square (x, y) has number y*W + x, y = 0 is the bottom rank.

def parse(fen, W, H):
    rows = fen.split("/")
    need(len(rows) == H, f"not {H} ranks: {fen}")
    board = []
    for row in reversed(rows):
        cells = []
        for c in row:
            need(c in "12345678" or c in "kqrbnpKQRBNP", f"symbol {c!r}: {fen}")
            cells += ["."] * int(c) if c.isdigit() else [c]
        need(len(cells) == W, f"a rank does not have {W} squares: {fen}")
        board += cells
    need(board.count("K") == 1 and board.count("k") == 1, f"not exactly one king each: {fen}")
    need(not {"p", "P"} & set(board[:W] + board[-W:]), f"pawn on the first or last rank: {fen}")
    return tuple(board)


def is_own(piece, white):
    return piece != "." and piece.isupper() == white


def raw_moves(board, white, W, H):
    """Moves (from, to, promotion), ignoring check to one's own king."""
    for a, piece in enumerate(board):
        if not is_own(piece, white):
            continue
        x, y, kind = a % W, a // W, piece.lower()
        if kind == "p":
            ny = y + (1 if white else -1)
            for nx in (x - 1, x, x + 1):
                if not (0 <= nx < W and 0 <= ny < H):
                    continue
                b = ny * W + nx
                ok = board[b] == "." if nx == x else is_own(board[b], not white)
                if ok:
                    for promo in ("qrbn" if ny in (0, H - 1) else [""]):
                        yield a, b, promo
            continue
        for dx, dy in STEPS.get(kind) or SLIDES[kind]:
            nx, ny = x + dx, y + dy
            while 0 <= nx < W and 0 <= ny < H:
                b = ny * W + nx
                if is_own(board[b], white):
                    break
                yield a, b, ""
                if board[b] != "." or kind in STEPS:
                    break
                nx, ny = nx + dx, ny + dy


def apply(board, move, white):
    a, b, promo = move
    new = list(board)
    new[b] = (promo.upper() if white else promo) or new[a]
    new[a] = "."
    return tuple(new)


def in_check(board, white, W, H):
    king = board.index("K" if white else "k")
    return any(b == king for _, b, _ in raw_moves(board, not white, W, H))


def legal(board, white, W, H):
    """Dictionary {move: position after the move}."""
    result = {}
    for move in raw_moves(board, white, W, H):
        new = apply(board, move, white)
        if not in_check(new, white, W, H):
            result[move] = new
    return result


def move_name(move, W):
    a, b, promo = move
    return "".join("abcdefgh"[s % W] + str(s // W + 1) for s in (a, b)) + promo


# ---------- checking the proof ----------

def load(path):
    with open(path, encoding="utf-8") as f:
        lines = [line.split() for line in f if line.strip()]
    need(len(lines) >= 3, "no header")
    head = lines[:3]
    need([h[0] for h in head] == ["board", "claim", "start"], "bad header")
    need([len(h) for h in head] == [3, 3, 3], "bad header")
    W, H = int(head[0][1]), int(head[0][2])
    need(3 <= W <= 8 and 3 <= H <= 8, "the board size must be from 3 to 8")
    side, goal = head[1][1:]
    need(side in ("white", "black") and goal in ("wins", "holds"), "bad claim")
    need(head[2][2] in ("w", "b"), "side to move: w or b")
    start = parse(head[2][1], W, H)
    need(H < 8 or not {"p", "P"} & set(start), "8x8 with pawns is not supported yet")
    table = {}
    for parts in lines[3:]:
        need(len(parts) == 3, f"a line does not have 3 fields: {parts}")
        board, rank = parse(parts[0], W, H), int(parts[2])
        need(rank >= 0, "negative rank")
        need(board not in table, f"position repeated {parts[0]}")
        table[board] = (parts[1], rank, parts[0])
    return W, H, side == "white", goal, start, head[2][2] == "w", table


def verify(path):
    W, H, prover, goal, start, start_white, table = load(path)

    def check_replies(board, rank, where):
        """The opponent moves: every reply must be covered by the file."""
        replies = legal(board, not prover, W, H)
        if not replies and goal == "wins":
            need(in_check(board, not prover, W, H), f"{where}: stalemate, not checkmate")
        for move, new in replies.items():
            need(new in table, f"{where}: no answer to {move_name(move, W)}")
            if goal == "wins" and rank is not None:
                need(table[new][1] < rank, f"{where}: the rank does not decrease after {move_name(move, W)}")

    need(not in_check(start, not start_white, W, H), "in the starting position the side not to move is in check")
    if start_white == prover:
        need(start in table, "the starting position is not in the file")
    else:
        check_replies(start, None, "start")

    for board, (name, rank, fen) in table.items():
        moves = {move_name(m, W): new for m, new in legal(board, prover, W, H).items()}
        if name == "-":
            need(goal == "holds" and not moves, f"{fen}: the move '-' is not allowed")
            need(not in_check(board, prover, W, H), f"{fen}: the proving side is checkmated")
            continue
        need(name in moves, f"{fen}: impossible move {name}")
        check_replies(moves[name], rank, f"{fen} {name}")

    longest = max((r for _, r, _ in table.values()), default=0)
    return prover, goal, len(table), longest


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    try:
        prover, goal, count, longest = verify(sys.argv[1])
    except (Rejected, ValueError, OSError) as error:
        print("REJECTED:", error)
        sys.exit(1)
    who = "White" if prover else "Black"
    print(f"PROVEN: {who} {'wins' if goal == 'wins' else 'does not lose'}"
          f" (positions checked: {count})")
    if goal == "wins":
        # 50 moves without a capture or a pawn move are a draw; with a rank of up to 50 this does not matter.
        print(f"Largest rank: {longest}"
              + ("" if longest <= 50 else "; the 50-move rule is NOT taken into account"))


if __name__ == "__main__":
    main()
