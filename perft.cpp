// Number of positions by depth. Lines from stdin: "<position> <w|b> <depth>"
#include "chess5.hpp"
#include <iostream>

static uint64_t perft(const Pos& p, int depth) {
    if (!depth) return 1;
    MoveList l;
    raw_moves(p, l);
    uint64_t n = 0;
    Pos q;
    for (int i = 0; i < l.n; i++) if (make(p, l.m[i], q)) n += perft(q, depth - 1);
    return n;
}

int main() {
    std::string fen, side;
    int depth;
    while (std::cin >> fen >> side >> depth)
        std::cout << perft(from_fen(fen, side == "w"), depth) << "\n";
}
