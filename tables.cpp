// Builds the tables by analysis from the end.
//   bin/tables                 tables/*: all 5x5 positions with up to 5 pieces
//   bin/tables KBRknr KQkbrq   the same and tables6/*: the named sets of 6 pieces and everything their pawns promote to
#include "tables.hpp"
#include <atomic>
#include <ctime>
#include <thread>

static Tables T;

static void solve(Material mat) {
    const Table t = Tables::describe(mat);
    std::vector<uint8_t> val(t.size), left(t.size);  // left: how many quiet moves are not lost yet
    std::vector<bool> safe(t.size);                  // there is a capture or promotion that leads to a draw
    std::vector<uint32_t> layer, next;
    Pos p, q;
    for (uint64_t i = 0; i < t.size; i++) {
        if (!pos_of(t, i, p)) { val[i] = INVALID; continue; }
        MoveList l;
        raw_moves(p, l);
        int quiet = 0, moves = 0;
        bool win = false;
        for (int k = 0; k < l.n; k++) {
            const Move m = l.m[k];
            const bool capture = p.b[m.to];
            if (!make(p, m, q)) continue;
            moves++;
            if (!capture && !m.promo) { quiet++; continue; }
            Value v = T.probe(q);
            if (v == INVALID) { fprintf(stderr, "internal error: INVALID\n"); exit(4); }
            if (v == LOSS) win = true;
            if (v == DRAW) safe[i] = true;
        }
        left[i] = quiet;
        if (win) val[i] = WIN;
        else if (!moves) { if (in_check(p, p.white)) val[i] = LOSS; else safe[i] = true; }
        else if (!quiet && !safe[i]) val[i] = LOSS;
        if (val[i]) layer.push_back(i);
    }
    while (!layer.empty()) {
        next.clear();
        for (uint32_t i : layer) {
            const bool lost = val[i] == LOSS;
            pos_of(t, i, p);
            // quiet moves, taken back, of the side that has just moved
            const bool mover = !p.white;
            Pos r = p;
            r.white = mover;
            auto back = [&](int s, int from) {
                const int piece = p.b[s];
                r.b[s] = NONE;
                r.b[from] = piece;
                if (kind(piece) == KING) r.king[mover] = from;
                const uint64_t j = index_of(t, r);
                if (!val[j]) {
                    if (lost) { val[j] = WIN; next.push_back(j); }
                    else if (--left[j] == 0 && !safe[j]) { val[j] = LOSS; next.push_back(j); }
                }
                r.b[from] = NONE;
                r.b[s] = piece;
                if (kind(piece) == KING) r.king[mover] = s;
            };
            for (int s = 0; s < N; s++) {
                const int piece = p.b[s], k = kind(piece);
                if (!piece || is_white(piece) != mover) continue;
                if (k == PAWN) {
                    const int from = s + (mover ? -W : W), y = from / W;
                    if (from >= 0 && y > 0 && y < H - 1 && !p.b[from]) back(s, from);
                } else if (k == KNIGHT || k == KING) {
                    for (const int8_t* f = (k == KING ? G.kingstep : G.knight)[s]; *f >= 0; f++)
                        if (!p.b[*f]) back(s, *f);
                } else {
                    for (int d = k == BISHOP ? 4 : 0; d < (k == ROOK ? 4 : 8); d++)
                        for (const int8_t* f = G.ray[s][d]; *f >= 0 && !p.b[*f]; f++) back(s, *f);
                }
            }
        }
        std::swap(layer, next);
    }
    std::vector<uint8_t> packed((t.size + 3) / 4);
    for (uint64_t i = 0; i < t.size; i++) packed[i / 4] |= val[i] << (i % 4 * 2);
    const std::string name = Tables::file(mat), tmp = name + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f || fwrite(packed.data(), 1, packed.size(), f) != packed.size() || fclose(f)) { perror("write"); exit(5); }
    if (rename(tmp.c_str(), name.c_str())) { perror("rename"); exit(5); }
}

int main(int argc, char** argv) {
    std::set<Material> wanted;
    for (int a = 1; a < argc; a++) {
        Material m = 0;
        int kings = 0, others = 0;
        for (const char* c = argv[a]; *c; c++) {
            const char* f = strchr(PIECES + 1, *c);
            const int q = f ? f - PIECES : 0;
            if (q && kind(q) == KING) kings += q == KING ? 1 : 10;
            else if (q) { m += Material(1) << 3 * (q - 1); others++; }
            else kings = 99;
        }
        if (kings != 11 || others != MAX_PARTIAL - 2) { fprintf(stderr, "a set of 6 pieces is needed, not %s\n", argv[a]); return 2; }
        add_with_promotions(m, wanted);
    }
    // A set of 6 pieces takes up to 2 GB of memory, so there are fewer threads
    const int threads6 = getenv("THREADS6") ? atoi(getenv("THREADS6")) : 4;
    mkdir("tables", 0755);
    mkdir("tables6", 0755);
    const time_t start = time(nullptr);
    for (int extra = 0; extra <= MAX_PARTIAL - 2; extra++) {
        const auto list = extra <= MAX_TABLE - 2 ? materials(extra) : std::vector<Material>(wanted.begin(), wanted.end());
        // a promotion does not change the number of pieces, so sets with fewer pawns come first
        for (int pw = 0; pw <= extra; pw++) {
            std::vector<Material> group;
            for (Material m : list) if (pawns(m) == pw && !T.open_table(m)) group.push_back(m);
            std::atomic<size_t> at{0};
            std::vector<std::thread> pool;
            for (int k = 0; k < (extra > MAX_TABLE - 2 ? threads6 : 7); k++) pool.emplace_back([&] {
                for (size_t i; (i = at++) < group.size(); ) solve(group[i]);
            });
            for (auto& th : pool) th.join();
            for (Material m : group) if (!T.open_table(m)) { fprintf(stderr, "a table could not be opened\n"); return 6; }
            if (!group.empty())
                printf("pieces %d, pawns %d: tables %zu, elapsed %ld s\n", extra + 2, pw, group.size(), long(time(nullptr) - start));
            fflush(stdout);
        }
    }
    printf("tables in total: %zu\n", T.all.size());
}
