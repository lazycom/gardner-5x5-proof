// 5x5 result tables: all positions with up to 5 pieces (tables/) and selected sets of 6 (tables6/).
// Of each pair "colours swapped" one set is stored. 2 bits per position, the value is for the side to move.
#pragma once
#include "chess5.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <vector>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

enum Value : uint8_t { DRAW = 0, WIN = 1, LOSS = 2, INVALID = 3 };
constexpr int MAX_TABLE = 5;    // all sets exist up to this many pieces
constexpr int MAX_PARTIAL = 6;  // with this many, only some exist

// Set of pieces: the counter of the kind with code q is in bits 3*(q-1), kings are not counted.
// 64 bits are needed: four black queens do not fit into 32.
using Material = uint64_t;
inline Material material(const Pos& p) {
    Material m = 0;
    for (int s = 0; s < N; s++) {
        int q = p.b[s];
        if (q && kind(q) != KING) m += Material(1) << (3 * (q - 1));
    }
    return m;
}
inline Material flip_material(Material m) { return (m >> 18 & 0x7fff) | (m & 0x7fff) << 18; }

struct Table {
    std::vector<uint8_t> pieces;  // piece codes in order, the first two are K and k
    uint64_t size = 0;            // number of indices
    const uint8_t* data = nullptr;
};

inline uint64_t index_of(const Table& t, const Pos& p) {
    int sq[MAX_PARTIAL], n = 0;
    sq[n++] = p.king[1];
    sq[n++] = p.king[0];
    // pieces of one kind stand next to each other, squares within a kind in ascending order
    for (size_t i = 2; i < t.pieces.size(); ) {
        int code = t.pieces[i];
        for (int s = 0; s < N; s++) if (p.b[s] == code) { sq[n++] = s; i++; }
    }
    uint64_t idx = p.white;
    for (int i = 0; i < n; i++) idx = idx * N + sq[i];
    return idx;
}

// Returns false for indices to which no position corresponds
inline bool pos_of(const Table& t, uint64_t idx, Pos& p) {
    p = Pos();
    int sq[MAX_PARTIAL], n = t.pieces.size();
    for (int i = n - 1; i >= 0; i--) { sq[i] = idx % N; idx /= N; }
    p.white = idx;
    for (int i = 0; i < n; i++) {
        int code = t.pieces[i], y = sq[i] / W;
        if (p.b[sq[i]]) return false;
        if (kind(code) == PAWN && (y == 0 || y == H - 1)) return false;
        if (i > 2 && code == t.pieces[i - 1] && sq[i] < sq[i - 1]) return false;
        p.b[sq[i]] = code;
    }
    p.king[1] = sq[0];
    p.king[0] = sq[1];
    return !in_check(p, !p.white);
}

struct Tables {
    std::map<Material, Table> all;

    static Table describe(Material m) {
        Table t;
        t.pieces = {KING, KING + 6};
        for (int i = 0; i < 11; i++)
            for (int k = m >> (3 * i) & 7; k--; ) t.pieces.push_back(i + 1);
        t.size = 2;
        for (size_t i = 0; i < t.pieces.size(); i++) t.size *= N;
        return t;
    }
    static std::string name(Material m) {
        std::string s;
        for (int q : describe(m).pieces) s += PIECES[q];
        return s;
    }
    static std::string file(Material m) {
        const std::string s = name(m);
        return (s.size() > MAX_TABLE ? "tables6/" : "tables/") + s;
    }
    bool open_table(Material m) {
        Table t = describe(m);
        int fd = open(file(m).c_str(), O_RDONLY);
        if (fd < 0) return false;
        struct stat st;
        if (fstat(fd, &st) || uint64_t(st.st_size) != (t.size + 3) / 4) { close(fd); return false; }
        void* p = mmap(nullptr, st.st_size, PROT_READ, MAP_SHARED | MAP_POPULATE, fd, 0);
        close(fd);
        if (p == MAP_FAILED) return false;
        t.data = static_cast<uint8_t*>(p);
        all[m] = t;
        return true;
    }
    static Value get(const Table& t, uint64_t i) { return Value(t.data[i / 4] >> (i % 4 * 2) & 3); }

    // The result, if the set has a table. pieces = number of pieces in p
    bool find(const Pos& p, int pieces, Value& v) const {
        if (pieces > MAX_PARTIAL) return false;
        const Material m = material(p);
        auto it = all.find(m);
        if (it != all.end()) { v = get(it->second, index_of(it->second, p)); return true; }
        it = all.find(flip_material(m));
        if (it != all.end()) { v = get(it->second, index_of(it->second, flip_colors(p))); return true; }
        if (pieces <= MAX_TABLE) { fprintf(stderr, "no table for %s\n", to_fen(p).c_str()); exit(3); }
        return false;
    }
    // When the table must exist
    Value probe(const Pos& p) const {
        Value v;
        if (!find(p, count_pieces(p), v)) { fprintf(stderr, "no table for %s\n", to_fen(p).c_str()); exit(3); }
        return v;
    }
    // All sets with up to MAX_TABLE pieces and those of 6 that have been built. Returns the opened sets, empty = a required one is missing
    std::vector<Material> open_all();
};

// All sets with the given number of pieces besides the kings, one of each pair of colours
inline std::vector<Material> materials(int extra) {
    std::vector<Material> level = {0};
    for (int i = 0; i < extra; i++) {
        std::vector<Material> next;
        for (Material m : level) for (int k = 0; k < 11; k++) if (k != 5) next.push_back(m + (Material(1) << 3 * k));
        std::sort(next.begin(), next.end());
        next.erase(std::unique(next.begin(), next.end()), next.end());
        level = next;
    }
    std::erase_if(level, [](Material m) { return flip_material(m) < m; });
    return level;
}
inline int pawns(Material m) { return (m & 7) + (m >> 18 & 7); }

// A set and all sets that arise from it by promotion: without them its table can be neither built nor checked
inline void add_with_promotions(Material m, std::set<Material>& out) {
    m = std::min(m, flip_material(m));
    if (!out.insert(m).second) return;
    for (int side : {0, 18}) if (m >> side & 7)
        for (int k = KNIGHT; k <= QUEEN; k++) add_with_promotions(m - (Material(1) << side) + (Material(1) << (side + 3 * (k - 1))), out);
}

inline std::vector<Material> Tables::open_all() {
    std::vector<Material> opened;
    for (int e = 0; e <= MAX_PARTIAL - 2; e++) for (Material m : materials(e)) {
        if (open_table(m)) opened.push_back(m);
        else if (!access(file(m).c_str(), F_OK)) { fprintf(stderr, "table %s is damaged: wrong size\n", file(m).c_str()); return {}; }
        else if (e <= MAX_TABLE - 2) { fprintf(stderr, "no table %s, run bin/tables\n", file(m).c_str()); return {}; }
    }
    return opened;
}
