// Rules of 5x5 chess (Gardner): no double pawn step, castling or en passant.
// A fast copy of the rules in verify.py. test_cpp.py checks that they agree.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

constexpr int W = 5, H = 5, N = W * H;
// White 1..6, Black 7..12
enum { NONE = 0, PAWN = 1, KNIGHT = 2, BISHOP = 3, ROOK = 4, QUEEN = 5, KING = 6 };
constexpr const char* PIECES = ".PNBRQKpnbrqk";
inline bool is_white(int p) { return p >= 1 && p <= 6; }
inline bool is_black(int p) { return p >= 7; }
inline int kind(int p) { return p > 6 ? p - 6 : p; }

struct Move {
    uint8_t from = 0, to = 0, promo = 0;
    bool operator==(const Move&) const = default;
};
struct MoveList {
    Move m[160];
    int n = 0;
    void add(int a, int b, int promo = 0) { m[n++] = {uint8_t(a), uint8_t(b), uint8_t(promo)}; }
};
struct Pos {
    uint8_t b[N] = {};
    bool white = true;
    uint8_t king[2] = {0, 0};  // [0] black, [1] white
};

struct Geometry {
    int8_t knight[N][9], kingstep[N][9], ray[N][8][5];  // -1 ends a list
    Geometry() {
        const int dx[8] = {1, -1, 0, 0, 1, 1, -1, -1}, dy[8] = {0, 0, 1, -1, 1, -1, 1, -1};
        const int nx[8] = {1, 2, -1, -2, 1, 2, -1, -2}, ny[8] = {2, 1, 2, 1, -2, -1, -2, -1};
        for (int s = 0; s < N; s++) {
            int x = s % W, y = s / W, kn = 0, kk = 0;
            for (int d = 0; d < 8; d++) {
                auto in = [](int a, int b) { return a >= 0 && a < W && b >= 0 && b < H; };
                if (in(x + nx[d], y + ny[d])) knight[s][kn++] = (y + ny[d]) * W + x + nx[d];
                int n = 0, a = x + dx[d], b = y + dy[d];
                if (in(a, b)) kingstep[s][kk++] = b * W + a;
                for (; in(a, b); a += dx[d], b += dy[d]) ray[s][d][n++] = b * W + a;
                ray[s][d][n] = -1;
            }
            knight[s][kn] = kingstep[s][kk] = -1;
        }
    }
};
inline const Geometry G;

// Do the pieces of the given colour attack square s
inline bool attacked(const Pos& p, int s, bool by_white) {
    const int c = by_white ? 0 : 6;
    for (const int8_t* t = G.knight[s]; *t >= 0; t++) if (p.b[*t] == KNIGHT + c) return true;
    for (const int8_t* t = G.kingstep[s]; *t >= 0; t++) if (p.b[*t] == KING + c) return true;
    int y = s / W + (by_white ? -1 : 1), x = s % W;
    if (y >= 0 && y < H) {
        if (x > 0 && p.b[y * W + x - 1] == PAWN + c) return true;
        if (x < W - 1 && p.b[y * W + x + 1] == PAWN + c) return true;
    }
    for (int d = 0; d < 8; d++) {
        const int slider = (d < 4 ? ROOK : BISHOP) + c;
        for (const int8_t* t = G.ray[s][d]; *t >= 0; t++) {
            int q = p.b[*t];
            if (!q) continue;
            if (q == slider || q == QUEEN + c) return true;
            break;
        }
    }
    return false;
}
inline bool in_check(const Pos& p, bool white) { return attacked(p, p.king[white], !white); }

// Moves, ignoring check to one's own king; captures_only: only captures and promotions
inline void raw_moves(const Pos& p, MoveList& out, bool captures_only = false) {
    const bool w = p.white;
    auto own = [&](int q) { return w ? is_white(q) : is_black(q); };
    auto step = [&](int a, int b) {
        int q = p.b[b];
        if (!own(q) && (q || !captures_only)) out.add(a, b);
        return q == 0;
    };
    for (int s = 0; s < N; s++) {
        if (!own(p.b[s])) continue;
        const int k = kind(p.b[s]);
        if (k == PAWN) {
            const int y = s / W + (w ? 1 : -1), x = s % W;
            const bool last = y == 0 || y == H - 1;
            for (int nx = x - 1; nx <= x + 1; nx++) {
                if (nx < 0 || nx >= W) continue;
                const int b = y * W + nx, q = p.b[b];
                if (nx == x ? q != 0 : (q == 0 || own(q))) continue;
                if (last) for (int pr = QUEEN; pr >= KNIGHT; pr--) out.add(s, b, pr);
                else if (q || !captures_only) out.add(s, b);
            }
        } else if (k == KNIGHT) {
            for (const int8_t* t = G.knight[s]; *t >= 0; t++) step(s, *t);
        } else if (k == KING) {
            for (const int8_t* t = G.kingstep[s]; *t >= 0; t++) step(s, *t);
        } else {
            for (int d = k == BISHOP ? 4 : 0; d < (k == ROOK ? 4 : 8); d++)
                for (const int8_t* t = G.ray[s][d]; *t >= 0; t++) if (!step(s, *t)) break;
        }
    }
}

// Returns false if the move leaves one's own king in check
inline bool make(const Pos& p, Move m, Pos& out) {
    out = p;
    const int q = p.b[m.from];
    out.b[m.from] = NONE;
    out.b[m.to] = m.promo ? m.promo + (p.white ? 0 : 6) : q;
    if (kind(q) == KING) out.king[p.white] = m.to;
    out.white = !p.white;
    return !in_check(out, p.white);
}

inline int count_pieces(const Pos& p) {
    int n = 0;
    for (int s = 0; s < N; s++) n += p.b[s] != 0;
    return n;
}

inline void find_kings(Pos& p) {
    for (int s = 0; s < N; s++) {
        if (p.b[s] == KING) p.king[1] = s;
        if (p.b[s] == KING + 6) p.king[0] = s;
    }
}

inline Pos from_fen(const std::string& fen, bool white) {
    Pos p;
    p.white = white;
    int x = 0, y = H - 1;
    for (char c : fen) {
        if (c == '/') { y--; x = 0; }
        else if (c >= '1' && c <= '5') x += c - '0';
        else {
            const char* f = strchr(PIECES, c);
            if (!f || x >= W || y < 0) { fprintf(stderr, "bad position %s\n", fen.c_str()); exit(2); }
            p.b[y * W + x++] = f - PIECES;
        }
    }
    find_kings(p);
    return p;
}
inline std::string to_fen(const Pos& p) {
    std::string out;
    for (int y = H - 1; y >= 0; y--) {
        int empty = 0;
        for (int x = 0; x < W; x++) {
            int q = p.b[y * W + x];
            if (!q) { empty++; continue; }
            if (empty) out += char('0' + empty);
            empty = 0;
            out += PIECES[q];
        }
        if (empty) out += char('0' + empty);
        if (y) out += '/';
    }
    return out;
}
inline std::string move_name(Move m) {
    std::string s;
    for (int q : {int(m.from), int(m.to)}) { s += char('a' + q % W); s += char('1' + q / W); }
    if (m.promo) s += PIECES[m.promo + 6];
    return s;
}

// Colour swap: the board is turned upside down, White and Black change places
inline Pos flip_colors(const Pos& p) {
    Pos o;
    o.white = !p.white;
    for (int s = 0; s < N; s++) {
        int q = p.b[s];
        o.b[(H - 1 - s / W) * W + s % W] = !q ? 0 : q > 6 ? q - 6 : q + 6;
    }
    find_kings(o);
    return o;
}
