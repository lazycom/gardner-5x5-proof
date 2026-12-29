// Values from the tables. Lines from stdin: "<position> <w|b>", answer for the side to move: D, W, L, X (impossible) or ? (no table).
#include "tables.hpp"
#include <iostream>
int main() {
    Tables t;
    if (t.open_all().empty()) return 1;
    std::string fen, side;
    while (std::cin >> fen >> side) {
        const Pos p = from_fen(fen, side == "w");
        Value v;
        std::cout << (t.find(p, count_pieces(p), v) ? "DWLX"[v] : '?') << "\n";
    }
}
