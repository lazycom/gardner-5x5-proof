// Complete check of the tables: every position of every set.
// A value must follow exactly from the values after ALL moves:
//   WIN  there is a move to a position that is lost for the opponent
//   LOSS checkmate, or all moves lead to positions that are won for the opponent
//   DRAW everything else, including stalemate
// From this it follows strictly that every "does not lose" is correct: from a position that is not lost
// there is always a move after which every reply leads to a position that is not lost again.
// For "wins" this is not enough: the way to mate must also be finite, which is not checked here.
#include "tables.hpp"
#include <atomic>
#include <mutex>
#include <thread>

int main() {
    const uint64_t show = getenv("SHOW") ? atoll(getenv("SHOW")) : 3;  // how many errors to print per set
    Tables T;
    std::vector<Material> list = T.open_all();
    if (list.empty()) return 2;
    std::reverse(list.begin(), list.end());  // large ones first, so that the threads finish together
    std::atomic<size_t> at{0};
    std::atomic<uint64_t> indices{0}, positions{0}, moves{0}, wrong{0}, by[4] = {};
    std::mutex out;
    std::vector<std::thread> pool;
    for (int k = 0; k < 8; k++) pool.emplace_back([&] {
        for (size_t j; (j = at++) < list.size(); ) {
            const Table& t = T.all.at(list[j]);
            uint64_t n = 0, nm = 0, bad = 0, count[4] = {};
            Pos p, q;
            for (uint64_t i = 0; i < t.size; i++) {
                const Value have = Tables::get(t, i);
                count[have]++;
                Value want = INVALID;
                bool roundtrip = true;
                if (pos_of(t, i, p)) {
                    n++;
                    roundtrip = index_of(t, p) == i;
                    MoveList l;
                    raw_moves(p, l);
                    bool any = false, win = false, all_win = true, broken = false;
                    for (int m = 0; m < l.n; m++) {
                        if (!make(p, l.m[m], q)) continue;
                        any = true;
                        nm++;
                        const Value v = T.probe(q);
                        if (v == INVALID) broken = true;
                        if (v == LOSS) win = true;
                        if (v != WIN) all_win = false;
                    }
                    if (broken) roundtrip = false;
                    want = !any ? (in_check(p, p.white) ? LOSS : DRAW) : win ? WIN : all_win ? LOSS : DRAW;
                }
                if (want != have || !roundtrip) {
                    if (bad++ < show) {
                        std::lock_guard g(out);
                        printf("ERROR %s index %llu: stored %c, must be %c\n", Tables::file(list[j]).c_str(),
                               (unsigned long long)i, "DWLX"[have], "DWLX"[want]);
                    }
                }
            }
            indices += t.size; positions += n; moves += nm; wrong += bad;
            for (int v = 0; v < 4; v++) by[v] += count[v];
        }
    });
    for (auto& th : pool) th.join();
    printf("sets %zu, entries %llu, positions %llu, moves %llu\n", list.size(), (unsigned long long)indices,
           (unsigned long long)positions, (unsigned long long)moves);
    printf("win %llu, loss %llu, draw %llu\n", (unsigned long long)by[WIN], (unsigned long long)by[LOSS], (unsigned long long)by[DRAW]);
    printf(wrong ? "ERRORS FOUND: %llu\n" : "ALL ENTRIES ARE CORRECT, errors %llu\n", (unsigned long long)wrong);
    return wrong != 0;
}
