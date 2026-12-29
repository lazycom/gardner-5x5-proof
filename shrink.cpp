// Makes a finished proof shorter without adding positions: choose the move in each one so that fewer positions are needed.
//   bin/shrink file.strategy [rounds] [graph_file] [new.strategy]
// Any closed subset with the starting position is a proof too, circles do no harm. A position and its mirror image count as one.
// Method: first settle everything that has only one move (forced), then take the move that adds the fewest new positions.
// The next round searches inside the set just found, so the set can only get smaller.
#define main solve_main
#include "solve.cpp"
#undef main
#include <algorithm>
#include <fstream>
#include <random>

static std::vector<Key> keys;
static std::vector<uint32_t> table;
static size_t home(const Key& k) { return (k.lo * 0x9E3779B97F4A7C15ull ^ (k.hi * 0xC2B2AE3D27D4EB4Full >> 7)) >> 20 & (table.size() - 1); }
static int64_t find(const Key& k) {
    for (size_t i = home(k); table[i]; i = (i + 1) & (table.size() - 1)) if (keys[table[i] - 1] == k) return table[i] - 1;
    return -1;
}
int main(int argc, char** argv) {
    const int rounds = argc > 2 ? atoi(argv[2]) : 10;
    if (T.open_all().empty()) return 1;
    std::ifstream in(argv[1]);
    std::string a, b, c;
    for (int i = 0; i < 3; i++) std::getline(in, a);
    in >> a >> b >> c;
    const Pos root = from_fen(b, c == "w");
    size_t lines = 0;
    keys.reserve(80000000);  // only addresses: memory is taken as it fills, and there is no doubling
    while (in >> a >> b >> c) {
        lines++;
        const Pos p = from_fen(a, true);
        bool m;
        const Key k = key_of(p, m);
        if (table.size() < (keys.size() + 1) * 2) {
            table.assign(std::max<size_t>(1 << 16, table.size() * 2), 0);
            for (size_t i = 0; i < keys.size(); i++) { size_t s = home(keys[i]); while (table[s]) s = (s + 1) & (table.size() - 1); table[s] = i + 1; }
        }
        if (find(k) >= 0) continue;
        size_t s = home(k);
        while (table[s]) s = (s + 1) & (table.size() - 1);
        keys.push_back(k);
        table[s] = keys.size();
    }
    const uint32_t n = keys.size();
    printf("lines %zu, without mirror images %u\n", lines, n);
    fflush(stdout);
    // For each position, all moves after which all replies lead into the set or to a safe table. CSR: position -> moves -> children
    std::vector<uint64_t> move_at(n + 1), kid_at{0};
    std::vector<uint32_t> kid;
    std::vector<Move> named;  // the move itself; empty means stalemate
    std::vector<Pos> kids;
    kid.reserve(size_t(n) * 8); kid_at.reserve(size_t(n) * 5); named.reserve(size_t(n) * 5);
    uint64_t alone = 0;
    auto options = [&](const Pos& p) {
        MoveList l;
        raw_moves(p, l);
        Pos q;
        int good = 0, legal = 0;
        for (int i = 0; i < l.n; i++) {
            if (!make(p, l.m[i], q)) continue;
            legal++;
            bool lost = false;
            replies(q, kids, lost);
            const size_t from = kid.size();
            for (const Pos& x : kids) {
                bool m;
                const int64_t j = lost ? -1 : find(key_of(x, m));
                if (j < 0) { lost = true; break; }
                kid.push_back(j);
            }
            if (lost) { kid.resize(from); continue; }
            std::sort(kid.begin() + from, kid.end());
            kid.erase(std::unique(kid.begin() + from, kid.end()), kid.end());
            kid_at.push_back(kid.size());
            named.push_back(l.m[i]);
            good++;
        }
        if (!legal) { kid_at.push_back(kid.size()); named.push_back({}); good = 1; }  // stalemate
        return good;
    };
    for (uint32_t i = 0; i < n; i++) {
        const int g = options(pos_from(keys[i]));
        if (!g) { printf("the set is not closed: %s\n", to_fen(pos_from(keys[i])).c_str()); return 1; }
        alone += g == 1;
        move_at[i + 1] = kid_at.size() - 1;
    }
    std::vector<uint32_t> roots;
    if (root.white) { bool m; roots.push_back(find(key_of(root, m))); }
    else { bool lost = false; replies(root, kids, lost); for (const Pos& x : kids) { bool m; roots.push_back(find(key_of(x, m))); } }
    printf("only one move in %.1f%%, usable moves on average %.2f, links %zu\n", 100.0 * alone / n, double(move_at[n]) / n, kid.size());
    fflush(stdout);

    if (argc > 3 && argv[3][0] != '-') {  // graph for an exact solver: number of positions, starting ones, then the moves of each position (children separated by commas, "-" without children)
        FILE* f = fopen(argv[3], "w");
        fprintf(f, "%u\n", n);
        for (uint32_t r : roots) fprintf(f, "%u ", r);
        for (uint32_t i = 0; i < n; i++) {
            fputc('\n', f);
            for (uint64_t m = move_at[i]; m < move_at[i + 1]; m++) {
                if (kid_at[m] == kid_at[m + 1]) fputs("- ", f);
                for (uint64_t k = kid_at[m]; k < kid_at[m + 1]; k++) fprintf(f, "%u%c", kid[k], k + 1 < kid_at[m + 1] ? ',' : ' ');
            }
        }
        fclose(f);
    }

    std::vector<uint8_t> inside(n, 1);
    std::vector<uint32_t> pick(n), best;
    size_t best_size = n;
    for (int r = 0; r < rounds; r++) {
        std::mt19937 rng(r);
        std::vector<uint8_t> have(n, 0);
        std::vector<uint32_t> forced, open;
        size_t size = 0;
        auto usable = [&](uint64_t m) { for (uint64_t k = kid_at[m]; k < kid_at[m + 1]; k++) if (!inside[kid[k]]) return false; return true; };
        auto add = [&](uint32_t i) {
            if (have[i]) return;
            have[i] = 1; size++;
            int g = 0;
            for (uint64_t m = move_at[i]; m < move_at[i + 1] && g < 2; m++) g += usable(m);
            (g < 2 ? forced : open).push_back(i);
        };
        for (uint32_t i : roots) add(i);
        while (!forced.empty() || !open.empty()) {
            auto& from = forced.empty() ? open : forced;
            if (r % 2 && &from == &open) std::swap(open[rng() % open.size()], open.back());
            const uint32_t i = from.back();
            from.pop_back();
            uint64_t choice = 0;
            int least = 1 << 30;
            for (uint64_t m = move_at[i]; m < move_at[i + 1] && least; m++) {
                if (!usable(m)) continue;
                int fresh = 0;
                for (uint64_t k = kid_at[m]; k < kid_at[m + 1]; k++) fresh += !have[kid[k]];
                if (fresh < least || (fresh == least && rng() % 2)) least = fresh, choice = m;
            }
            pick[i] = choice - move_at[i];
            for (uint64_t k = kid_at[choice]; k < kid_at[choice + 1]; k++) add(kid[k]);
        }
        if (size < best_size) best_size = size, best = pick, inside = have;
        printf("round %d: %zu (%.1f%%), best %zu\n", r + 1, size, 100.0 * size / n, best_size);
        fflush(stdout);
    }
    if (argc < 5) return 0;
    // Export: the file holds exact positions, so we walk through those and take the move from the entry without mirroring
    std::ifstream again(argv[1]);
    FILE* f = fopen(argv[4], "w");
    for (int i = 0; i < 4; i++) { std::getline(again, a); fprintf(f, "%s\n", a.c_str()); }
    std::vector<uint8_t> seen(n, 0);  // bit 1: the entry itself, bit 2: its mirror image
    std::vector<Pos> walk;
    auto visit = [&](const Pos& p) {
        bool m;
        const int64_t i = find(key_of(p, m));
        if (seen[i] & (1 << m)) return;
        seen[i] |= 1 << m;
        walk.push_back(p);
    };
    bool lost = false;
    if (root.white) visit(root); else { replies(root, kids, lost); for (const Pos& p : std::vector<Pos>(kids)) visit(p); }
    size_t written = 0;
    while (!walk.empty()) {
        const Pos p = walk.back();
        walk.pop_back();
        bool m;
        const int64_t i = find(key_of(p, m));
        Move v = named[move_at[i] + best[i]];
        const bool stale = v == Move{};
        if (m && !stale) v.from += W - 1 - 2 * (v.from % W), v.to += W - 1 - 2 * (v.to % W);
        fprintf(f, "%s %s 0\n", to_fen(p).c_str(), stale ? "-" : move_name(v).c_str());
        written++;
        Pos q;
        if (stale || !make(p, v, q)) continue;
        replies(q, kids, lost);
        for (const Pos& x : kids) visit(x);
    }
    printf("written %zu lines to %s\n", written, argv[4]);
    return ferror(f) || fclose(f) || lost;
}
