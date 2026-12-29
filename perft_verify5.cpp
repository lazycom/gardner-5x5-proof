// The rules of verify5_english.cpp in the same format as bin/perft: needed only by the tests
#define main verify5_main
#include "verify5_english.cpp"
#undef main
#include <iostream>
static uint64_t perft(const Board& b, int depth) {
    if (!depth) return 1;
    uint64_t n = 0;
    each_legal(b, [&](const Board& next, int, int, char) { n += perft(next, depth - 1); });
    return n;
}
int main() {
    string fen, side;
    int depth;
    while (std::cin >> fen >> side >> depth) std::cout << perft(parse(fen, side == "w"), depth) << "\n";
}
