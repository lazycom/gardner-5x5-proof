// Checker for "does not lose" proofs in 5x5 chess with endgame tables.
//
//   bin/verify5_english file.strategy tables_dir [tables6_dir]     exit code 0 = proven, 1 = rejected
//
// Self-contained: it searches for nothing and does not use the search code (chess5.hpp, tables.hpp).
// The rules are written anew and in a different way, so that a bug in the search is not repeated in the check.
//
// File:   board 5 5 / claim white|black holds / tables 5 [sets of 6 pieces] / start <position> <w|b>
//         All sets of up to 5 pieces are loaded; of the 6-piece sets only those named in the file, from the second directory.
//         Then lines "<position> <move> 0"; in each the proving side is to move; "-" means stalemate.
// Table:  name = pieces (K, k, then PNBRQ, then pnbrq), index = side to move (1 = white), then the squares of the pieces
//         in name order, in base 25; identical pieces in ascending order of squares.
//         2 bits per index, the result for the side to move: 0 draw, 1 win, 2 loss, 3 no such position.
//
// Why this is enough. Call a position with the prover to move safe if the table of its set is loaded and does not mark it
// as a loss, or, if there is no table, if it is in the file. Every entry of the loaded tables and every line of the file
// is checked: a safe position has a move after which EVERY reply leads to a safe position again, and it is not checkmate.
// The starting position is safe, so the prover is never checkmated.
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#include <fcntl.h>
#include <unistd.h>

using std::string;
using std::string_view;

[[noreturn]] static void reject(const string& why) {
    static std::mutex once;
    once.lock();  // only the first error found is printed
    printf("REJECTED: %s\n", why.c_str());
    fflush(stdout);
    _exit(1);
}

// ---------- rules ----------
// A 9x9 board with a border two squares wide: '#' off the board, '.' empty, letters as in FEN.
struct Board {
    char c[81];
    bool white;  // side to move
};
static int cell(int sq) { return (sq / 5 + 2) * 9 + sq % 5 + 2; }       // 0..24 -> bordered board
static int square(int at) { return (at / 9 - 2) * 5 + at % 9 - 2; }
static bool upper(char x) { return x >= 'A' && x <= 'Z'; }
static bool lower(char x) { return x >= 'a' && x <= 'z'; }

static Board empty_board(bool white) {
    Board b;
    memset(b.c, '#', 81);
    for (int s = 0; s < 25; s++) b.c[cell(s)] = '.';
    b.white = white;
    return b;
}

// Calls f(from, to, piece after the move) for the moves of side `white`, ignoring check.
// If f returns true, the enumeration stops and the result is true.
template <class F> static bool each_move(const Board& b, bool white, F f) {
    static const int LINES[8] = {1, -1, 9, -9, 10, 8, -8, -10}, JUMPS[8] = {19, 17, 11, 7, -7, -11, -17, -19};
    for (int row = 2; row < 7; row++) for (int col = 2; col < 7; col++) {
        const int a = row * 9 + col;
        const char piece = b.c[a];
        if (white ? !upper(piece) : !lower(piece)) continue;
        const char type = white ? piece : char(piece - 32);
        auto enemy = [&](int to) { return white ? lower(b.c[to]) : upper(b.c[to]); };
        if (type == 'P') {
            const int ahead = a + (white ? 9 : -9);
            const bool last = ahead / 9 == (white ? 6 : 2);
            for (int to : {ahead - 1, ahead, ahead + 1}) {
                if (to == ahead ? b.c[to] != '.' : !enemy(to)) continue;
                if (!last) { if (f(a, to, piece)) return true; continue; }
                for (char n : {'Q', 'R', 'B', 'N'}) if (f(a, to, white ? n : char(n + 32))) return true;
            }
            continue;
        }
        const int* step = type == 'N' ? JUMPS : LINES;
        const int from = type == 'B' ? 4 : 0, upto = type == 'R' ? 4 : 8;
        const bool slides = type == 'Q' || type == 'R' || type == 'B';
        for (int d = from; d < upto; d++)
            for (int to = a + step[d];; to += step[d]) {
                if (b.c[to] != '.' && !enemy(to)) break;  // edge or own piece
                if (f(a, to, piece)) return true;
                if (!slides || b.c[to] != '.') break;
            }
    }
    return false;
}
// Is the king of side `white` in check: could the opponent capture it on the next move
static bool in_check(const Board& b, bool white) {
    const char king = white ? 'K' : 'k';
    return each_move(b, !white, [&](int, int to, char) { return b.c[to] == king; });
}
// Calls f(position after the move, from, to, piece) for every legal move; returns their number
template <class F> static int each_legal(const Board& b, F f) {
    int n = 0;
    each_move(b, b.white, [&](int a, int to, char piece) {
        Board next = b;
        next.c[a] = '.';
        next.c[to] = piece;
        next.white = !b.white;
        if (!in_check(next, b.white)) { n++; f(next, a, to, piece); }
        return false;
    });
    return n;
}
static int pieces(const Board& b) {
    int n = 0;
    for (int s = 0; s < 25; s++) n += b.c[cell(s)] != '.';
    return n;
}

// ---------- tables ----------
static const string KINDS = "PNBRQpnbrq";
struct Table { string name; std::vector<uint8_t> data; uint64_t size = 0; };
static std::vector<Table> tables;
static std::vector<int> table_of(9765625, -1);  // 5^10: by the number of pieces of each kind, 0 to 4

// Only for sets of up to 6 pieces: then every counter is at most 4 and different sets do not collide
static uint32_t signature(string_view kinds) {
    if (kinds.size() > 6) reject("internal error: a set of more than 6 pieces");
    static const uint32_t POWER[10] = {1, 5, 25, 125, 625, 3125, 15625, 78125, 390625, 1953125};
    uint32_t s = 0;
    for (char k : kinds) if (k != 'K' && k != 'k') s += POWER[KINDS.find(k)];
    return s;
}
static Board swap_colors(const Board& b) {
    Board o = empty_board(!b.white);
    for (int s = 0; s < 25; s++) {
        const char x = b.c[cell(s)];
        o.c[cell((4 - s / 5) * 5 + s % 5)] = x == '.' ? '.' : char(x ^ 32);
    }
    return o;
}
static uint64_t table_index(const Table& t, const Board& b) {
    uint64_t i = b.white;
    int s = 0;
    for (size_t k = 0; k < t.name.size(); k++) {
        if (k == 0 || t.name[k] != t.name[k - 1]) s = 0;
        while (b.c[cell(s)] != t.name[k]) s++;
        i = i * 25 + s++;
    }
    return i;
}
static int entry(const Table& t, uint64_t i) { return t.data[i / 4] >> i % 4 * 2 & 3; }

enum { DRAW, WIN, LOSS, NONE, NO_TABLE };
// Result from the table, or NO_TABLE
static int look_up(const Board& b) {
    char kinds[25];
    int n = 0;
    for (int s = 0; s < 25; s++) if (b.c[cell(s)] != '.') kinds[n++] = b.c[cell(s)];
    if (n > 6) return NO_TABLE;
    int t = table_of[signature({kinds, size_t(n)})];
    if (t >= 0) return entry(tables[t], table_index(tables[t], b));
    const Board o = swap_colors(b);
    for (int i = 0; i < n; i++) kinds[i] ^= 32;
    t = table_of[signature({kinds, size_t(n)})];
    return t < 0 ? int(NO_TABLE) : entry(tables[t], table_index(tables[t], o));
}
// The same when the table must exist
static int outcome(const Board& b) {
    const int v = look_up(b);
    if (v == NO_TABLE) {
        string kinds;
        for (int s = 0; s < 25; s++) if (b.c[cell(s)] != '.') kinds += b.c[cell(s)];
        reject("no table for set " + kinds);
    }
    return v;
}

static void load_table(const string& folder, const string& name) {
    Table t;
    t.name = name;
    const size_t n = name.size();
    for (size_t i = 2; i < n; i++)
        if (KINDS.find(name[i]) == string::npos || (i > 2 && KINDS.find(name[i]) < KINDS.find(name[i - 1])))
            reject("bad table name: " + name);
    t.size = 2;
    for (size_t i = 0; i < n; i++) t.size *= 25;
    std::ifstream in(folder + "/" + name, std::ios::binary);
    t.data.resize((t.size + 3) / 4);
    in.read(reinterpret_cast<char*>(t.data.data()), t.data.size());
    if (!in || in.peek() != EOF) reject("table missing or of the wrong size: " + name);
    int& slot = table_of[signature(name)];
    if (slot >= 0) reject("table named twice: " + name);
    slot = tables.size();
    tables.push_back(std::move(t));
}
// All files from `small` and the named 6-piece sets from `big`
static void load_tables(const char* small, const char* big, const std::vector<string_view>& named) {
    for (const auto& f : std::filesystem::directory_iterator(small)) {
        const string name = f.path().filename().string();
        if (name.size() < 2 || name.size() > 5 || name.substr(0, 2) != "Kk") reject("unexpected file among the tables: " + name);
        load_table(small, name);
    }
    if (!named.empty() && !big) reject("the file needs 6-piece tables, but no directory is given");
    for (string_view name : named) {
        if (name.size() != 6 || name.substr(0, 2) != "Kk") reject("bad table name: " + string(name));
        load_table(big, string(name));
    }
}

// Checks the entries of a table: each result must follow from the results after ALL moves
static uint64_t check_table(const Table& t) {
    uint64_t count = 0;
    for (uint64_t i = 0; i < t.size; i++) {
        Board b = empty_board(i >= t.size / 2);
        uint64_t rest = i;
        bool exists = true;
        for (int k = int(t.name.size()) - 1; k >= 0; k--, rest /= 25) {
            const int s = rest % 25;
            if (b.c[cell(s)] != '.') { exists = false; break; }
            b.c[cell(s)] = t.name[k];
            if ((t.name[k] == 'P' || t.name[k] == 'p') && (s < 5 || s >= 20)) { exists = false; break; }
        }
        // identical pieces in another order give the same placement with another index: such entries are not used
        if (exists && (table_index(t, b) != i || in_check(b, !b.white))) exists = false;
        int want = NONE;
        if (exists) {
            count++;
            bool wins = false, all_lose = true;
            const int moves = each_legal(b, [&](const Board& next, int, int, char) {
                const int v = outcome(next);
                if (v == NONE) reject("table " + t.name + ": a move leads to a non-existent entry");
                wins |= v == LOSS;
                all_lose &= v == WIN;
            });
            want = !moves ? (in_check(b, b.white) ? LOSS : DRAW) : wins ? WIN : all_lose ? LOSS : DRAW;
        }
        if (want != entry(t, i)) reject("table " + t.name + ", entry " + std::to_string(i) + " is wrong");
    }
    return count;
}

// ---------- proof file ----------
using Key = unsigned __int128;  // 4 bits per square: an exact encoding, different positions cannot collide
static Key key_of(const Board& b) {
    static const string CODE = ".KkPNBRQpnbrq";
    static const auto code = [] {
        std::vector<uint8_t> t(128, 0);
        for (size_t i = 0; i < CODE.size(); i++) t[CODE[i]] = i;
        return t;
    }();
    Key k = 0;
    for (int s = 0; s < 25; s++) k = k << 4 | code[b.c[cell(s)]];
    return k;
}
static Board parse(string_view fen, bool white) {
    Board b = empty_board(white);
    int x = 0, y = 4, kings = 0, other = 0;
    for (char c : fen) {
        if (c == '/') {
            if (x != 5 || y == 0) reject("bad position " + string(fen));
            x = 0;
            y--;
        } else if (c >= '1' && c <= '5' && x + c - '0' <= 5) {
            x += c - '0';
        } else if (x < 5 && (c == 'K' || c == 'k' || KINDS.find(c) != string::npos)) {
            if ((c == 'P' || c == 'p') && (y == 0 || y == 4)) reject("pawn on the first or last rank " + string(fen));
            kings += c == 'K';
            other += c == 'k';
            b.c[cell(y * 5 + x++)] = c;
        } else {
            reject("bad position " + string(fen));
        }
    }
    if (x != 5 || y != 0 || kings != 1 || other != 1) reject("bad position " + string(fen));
    return b;
}
// The next line of text, split into fields at single spaces; `at` moves past the end of the line
static std::vector<string_view> next_line(string_view text, size_t& at) {
    const size_t end = text.find('\n', at);
    if (end == string_view::npos) reject("truncated file: the last line has no newline");
    string_view line = text.substr(at, end - at);
    at = end + 1;
    std::vector<string_view> fields;
    for (size_t p; (p = line.find(' ')) != string_view::npos; line.remove_prefix(p + 1)) fields.push_back(line.substr(0, p));
    fields.push_back(line);
    return fields;
}

static std::vector<Key> known;  // all positions of the file in ascending order

// Is a position with the prover to move safe
static bool reliable(const Board& b) {
    const int v = pieces(b) <= 5 ? outcome(b) : look_up(b);
    if (v != NO_TABLE) return v == DRAW || v == WIN;
    return std::binary_search(known.begin(), known.end(), key_of(b));
}
static string name_of(int a, int to, char piece, char before) {
    string s;
    for (int q : {square(a), square(to)}) { s += char('a' + q % 5); s += char('1' + q / 5); }
    if (piece != before) s += char(piece | 32);
    return s;
}
static void check_replies(const Board& b, const string& where) {
    each_legal(b, [&](const Board& next, int a, int to, char piece) {
        if (!reliable(next)) reject(where + ": no safe answer to " + name_of(a, to, piece, b.c[a]));
    });
}
static void check_line(const std::vector<string_view>& f, bool prover) {
    const Board b = parse(f[0], prover);
    const string where = string(f[0]) + " " + string(f[1]);
    if (in_check(b, !prover)) reject(where + ": the side not to move is in check");
    Board after = b;
    bool found = false;
    const int moves = each_legal(b, [&](const Board& next, int a, int to, char piece) {
        if (name_of(a, to, piece, b.c[a]) == f[1]) { found = true; after = next; }
    });
    if (f[1] == "-") {
        if (moves || in_check(b, prover)) reject(where + ": this is not stalemate");
        return;
    }
    if (!found) reject(where + ": illegal move");
    check_replies(after, where);
}

// Splits work between threads
template <class F> static void parallel(size_t jobs, F f) {
    std::atomic<size_t> at{0};
    std::vector<std::thread> pool;
    for (unsigned k = 0; k < std::max(1u, std::thread::hardware_concurrency()); k++)
        pool.emplace_back([&] { for (size_t i; (i = at++) < jobs; ) f(i); });
    for (auto& t : pool) t.join();
}

int main(int argc, char** argv) {
    if (argc != 3 && argc != 4) { fprintf(stderr, "bin/verify5_english file.strategy tables_dir [tables6_dir]\n"); return 2; }
    const int fd = open(argv[1], O_RDONLY);
    const off_t length = fd < 0 ? 0 : lseek(fd, 0, SEEK_END);
    if (length <= 0) reject("the file is unreadable or empty");
    // Our own copy, not mmap: the file is read twice, and a change between the passes could give a false "PROVEN"
    std::vector<char> memory(length);
    for (off_t got = 0; got < length; ) {
        const ssize_t n = pread(fd, memory.data() + got, length - got, got);
        if (n <= 0) reject("the file is unreadable");
        got += n;
    }
    const string_view text(memory.data(), length);

    size_t at = 0;
    using Fields = std::vector<string_view>;
    if (next_line(text, at) != Fields{"board", "5", "5"}) reject("expected: board 5 5");
    const Fields claim = next_line(text, at);
    if (claim != Fields{"claim", "white", "holds"} && claim != Fields{"claim", "black", "holds"}) reject("expected: claim white|black holds");
    Fields named = next_line(text, at);
    if (named.size() < 2 || named[0] != "tables" || named[1] != "5") reject("expected: tables 5 [sets of 6 pieces]");
    named.erase(named.begin(), named.begin() + 2);
    const Fields first = next_line(text, at);
    if (first.size() != 3 || first[0] != "start" || (first[2] != "w" && first[2] != "b")) reject("expected: start position w|b");
    const bool prover = claim[1] == "white";
    const Board start = parse(first[1], first[2] == "w");
    if (in_check(start, !start.white)) reject("in the starting position the side not to move is in check");

    // Chunks of the file along line boundaries
    std::vector<size_t> cut = {at};
    while (cut.back() < text.size()) {
        const size_t want = cut.back() + (1 << 20), end = want >= text.size() ? string_view::npos : text.find('\n', want);
        cut.push_back(end == string_view::npos ? text.size() : end + 1);
    }
    const size_t chunks = cut.size() - 1;

    load_tables(argv[2], argc > 3 ? argv[3] : nullptr, named);
    // First pass: collect all positions. Second: check every line
    std::vector<std::vector<Key>> part(chunks);
    parallel(chunks, [&](size_t i) {
        for (size_t p = cut[i]; p < cut[i + 1]; ) {
            const Fields f = next_line(text, p);
            if (f.size() != 3 || f[2] != "0") reject("expected: position move 0");
            part[i].push_back(key_of(parse(f[0], prover)));
        }
    });
    size_t total = 0;
    for (auto& v : part) total += v.size();
    known.reserve(total);
    for (auto& v : part) { known.insert(known.end(), v.begin(), v.end()); std::vector<Key>().swap(v); }
    std::sort(known.begin(), known.end());
    if (std::adjacent_find(known.begin(), known.end()) != known.end()) reject("a position is listed twice");

    if (start.white == prover) { if (!reliable(start)) reject("the starting position is not safe"); }
    else check_replies(start, "start");
    std::atomic<uint64_t> checked{0};
    parallel(chunks, [&](size_t i) {
        uint64_t n = 0;
        for (size_t p = cut[i]; p < cut[i + 1]; n++) check_line(next_line(text, p), prover);
        checked += n;
    });
    if (checked != total) reject("internal error: not all lines were checked");
    printf("the file is consistent: %llu lines, checking the tables\n", (unsigned long long)checked);
    fflush(stdout);

    // Up to here the table results were taken on trust; now every entry is checked
    std::atomic<uint64_t> table_positions{0};
    std::vector<size_t> order(tables.size());
    for (size_t i = 0; i < order.size(); i++) order[i] = i;
    std::sort(order.begin(), order.end(), [](size_t a, size_t b) { return tables[a].size > tables[b].size; });
    parallel(order.size(), [&](size_t i) { table_positions += check_table(tables[order[i]]); });
    printf("the tables are correct: %zu sets, %llu positions\n", tables.size(), (unsigned long long)table_positions);
    fflush(stdout);

    printf("PROVEN: %s does not lose from position %s %s (lines: %llu)\n", prover ? "White" : "Black",
           string(first[1]).c_str(), string(first[2]).c_str(), (unsigned long long)checked);
    return 0;
}
