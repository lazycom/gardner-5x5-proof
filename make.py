#!/usr/bin/env python3
"""Generator of proofs for small positions. It does not have to be trusted.

Usage: python3 make.py WIDTH HEIGHT POSITION w|b file.proof
Visits all reachable positions, finds the result and writes a proof:
a win for one side or, for a draw, two files "does not lose" (.white and .black).
"""
import sys
from collections import defaultdict

from verify import in_check, legal, move_name, parse


def fen_of(board, W, H):
    rows = []
    for y in reversed(range(H)):
        row, empty = "", 0
        for c in board[y * W:(y + 1) * W] + ("|",):
            if c == ".":
                empty += 1
                continue
            row += (str(empty) if empty else "") + c
            empty = 0
        rows.append(row[:-1])
    return "/".join(rows)


def covered(board, named):
    """Is there a table for the position: always with up to 5 pieces, with 6 only for the sets in named (called like the files)."""
    pieces = [c for c in board if c != "."]
    name = lambda ps: "".join(sorted(ps, key="KkPNBRQpnbrq".index))
    return len(pieces) <= 5 or name(pieces) in named or name(c.swapcase() for c in pieces) in named


def explore(root, W, H):
    """Graph of all positions reachable from the start: {(board, white to move): {move: node}}."""
    graph, stack = {}, [root]
    while stack:
        node = stack.pop()
        if node in graph:
            continue
        board, white = node
        graph[node] = {m: (b, not white) for m, b in legal(board, white, W, H).items()}
        stack += graph[node].values()
    return graph


def mate_depths(graph, attacker, W, H):
    """Analysis from the end: {node: in how many moves attacker checkmates}."""
    parents, left = defaultdict(list), {}
    for node, children in graph.items():
        left[node] = len(children)
        for child in children.values():
            parents[child].append(node)
    layer = [n for n, c in graph.items()
             if not c and n[1] != attacker and in_check(n[0], n[1], W, H)]
    depth = {n: 0 for n in layer}
    d = 0
    while layer:
        d += 1
        wins = {p for n in layer for p in parents[n] if p not in depth}
        depth.update((p, d) for p in wins)
        layer = []
        for n in wins:
            for p in parents[n]:
                left[p] -= 1
                if left[p] == 0:
                    depth[p] = d
                    layer.append(p)
    return depth


def write(path, graph, root, prover, goal, choose, W, H):
    """Visits only positions that can arise when the proving side plays the chosen moves."""
    seen, stack, lines = {root}, [root], []
    while stack:
        node = stack.pop()
        children = graph[node]
        if node[1] == prover:
            move, rank = choose(node)
            lines.append(f"{fen_of(node[0], W, H)} {move_name(move, W) if move else '-'} {rank}")
            following = [children[move]] if move else []
        else:
            following = children.values()
        for n in following:
            if n not in seen:
                seen.add(n)
                stack.append(n)
    with open(path, "w", encoding="utf-8") as f:
        f.write(f"board {W} {H}\nclaim {'white' if prover else 'black'} {goal}\n")
        f.write(f"start {fen_of(root[0], W, H)} {'w' if root[1] else 'b'}\n")
        f.write("\n".join(lines) + "\n")
    print(f"{path}: {len(lines)} positions")


def main():
    W, H, fen, side, path = int(sys.argv[1]), int(sys.argv[2]), *sys.argv[3:6]
    root = (parse(fen, W, H), side == "w")
    graph = explore(root, W, H)
    print(f"Reachable positions: {len(graph)}")
    depths = {s: mate_depths(graph, s, W, H) for s in (True, False)}
    for s in (True, False):
        depth = depths[s]
        if root in depth:
            print(f"{'White' if s else 'Black'} wins, mate in {depth[root]}; "
                  f"longest mate among the reachable positions: {max(depth.values())}")

            def fastest(node):
                move = min((m for m, c in graph[node].items() if c in depth),
                           key=lambda m: depth[graph[node][m]])
                return move, depth[node]
            return write(path, graph, root, s, "wins", fastest, W, H)
    print("Draw")
    for s in (True, False):
        lost = depths[not s]

        def safe(node):
            return next((m for m, c in graph[node].items() if c not in lost), None), 0
        write(f"{path}.{'white' if s else 'black'}", graph, root, s, "holds", safe, W, H)


if __name__ == "__main__":
    main()
