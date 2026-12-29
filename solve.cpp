// Searches for a strategy "White does not lose" for 5x5 chess.
//
//   bin/solve POSITION w|b [nodes_per_move] [position_limit] [threshold] [seconds]
//
// Builds a closed set of positions: one chosen move for White in each, all replies of Black taken into account.
// EXPORT=file: write the finished strategy. STATE=file: save the state when stopping and continue from it.
//
// Positions whose set has a table (all with up to 5 pieces, some with 6) are not expanded.
// The values of the search are only hints. A result is announced only when the final walk
// from the starting position has confirmed that the set is closed and White is not checkmated in any position.
// To prove "Black does not lose", give the position with colours swapped.
#include "tables.hpp"
#include <atomic>
#include <chrono>
#include <csignal>
#include <unordered_set>
#include <thread>
#include <vector>

static Tables T;
constexpr size_t BATCH = 64;  // the smaller, the more often neighbouring branches use common positions
static volatile std::sig_atomic_t stop_flag = 0;

// ---------- storage of positions (White to move) ----------
// Key: 4 bits per square, the smaller one of the position and its mirror image. Free bits of hi: move and state.
struct Key { uint64_t lo, hi; bool operator==(const Key&) const = default; };
constexpr uint64_t HI_MASK = (1ull << 36) - 1;

static Key key_of(const Pos& p, bool& mirrored) {
    Key a{0, 0}, b{0, 0};
    for (int s = 0; s < N; s++) {
        const int m = s / W * W + (W - 1 - s % W);
        if (s < 16) { a.lo |= uint64_t(p.b[s]) << 4 * s; b.lo |= uint64_t(p.b[m]) << 4 * s; }
        else { a.hi |= uint64_t(p.b[s]) << 4 * (s - 16); b.hi |= uint64_t(p.b[m]) << 4 * (s - 16); }
    }
    mirrored = b.hi < a.hi || (b.hi == a.hi && b.lo < a.lo);
    return mirrored ? b : a;
}
static Key key_of(const Pos& p) { bool m; return key_of(p, m); }
static Pos pos_from(Key k) {
    Pos p;
    for (int s = 0; s < N; s++) p.b[s] = (s < 16 ? k.lo >> 4 * s : k.hi >> 4 * (s - 16)) & 15;
    find_kings(p);
    return p;
}
static uint64_t hash(Key k) {
    uint64_t h = (k.lo ^ (k.hi * 0x9E3779B97F4A7C15ull)) * 0xBF58476D1CE4E5B9ull;
    h ^= h >> 32;
    h *= 0x94D049BB133111EBull;
    return h ^ h >> 29;
}

enum State { OPEN = 0, CHOSEN = 1, BAD = 2 };
struct Store {
    std::vector<Key> slot;       // hi: 36 bits of the key, 13 bits of the move, 2 bits of state; lo == 0 means empty
    std::vector<uint32_t> parent;
    uint64_t mask = 0, count = 0;

    void init(uint64_t limit) {
        uint64_t n = 1024;
        while (n < limit * 4 / 3) n *= 2;
        slot.assign(n, Key{0, 0});
        parent.assign(n, 0);
        mask = n - 1;
    }
    static bool empty(const Key& k) { return !k.lo && !k.hi; }
    // Through a temporary file: a failed write does not spoil the previous state
    bool save(const char* path) const {
        const std::string tmp = std::string(path) + ".tmp";
        FILE* f = fopen(tmp.c_str(), "wb");
        if (!f) return false;
        const bool ok = fwrite(&count, 8, 1, f) == 1 && fwrite(slot.data(), sizeof(Key), slot.size(), f) == slot.size()
            && fwrite(parent.data(), 4, parent.size(), f) == parent.size();
        if (fclose(f) || !ok) { remove(tmp.c_str()); return false; }
        return !rename(tmp.c_str(), path);
    }
    bool load(const char* path) {
        FILE* f = fopen(path, "rb");
        if (!f) return false;
        const bool ok = fread(&count, 8, 1, f) == 1 && fread(slot.data(), sizeof(Key), slot.size(), f) == slot.size()
            && fread(parent.data(), 4, parent.size(), f) == parent.size() && fgetc(f) == EOF;
        fclose(f);
        if (!ok) { fprintf(stderr, "the state does not fit: another position limit?\n"); exit(7); }
        return true;
    }
    // Slot number or -1
    int64_t find(Key k) const {
        for (uint64_t i = hash(k) & mask;; i = (i + 1) & mask) {
            if (empty(slot[i])) return -1;
            if (slot[i].lo == k.lo && (slot[i].hi & HI_MASK) == k.hi) return i;
        }
    }
    uint32_t add(Key k, uint32_t par, bool& fresh) {
        for (uint64_t i = hash(k) & mask;; i = (i + 1) & mask) {
            if (empty(slot[i])) { slot[i] = k; parent[i] = par; count++; fresh = true; return i; }
            if (slot[i].lo == k.lo && (slot[i].hi & HI_MASK) == k.hi) { fresh = false; return i; }
        }
    }
    State state(uint64_t i) const { return State(slot[i].hi >> 49 & 3); }
    Key key(uint64_t i) const { return {slot[i].lo, slot[i].hi & HI_MASK}; }
    Move move(uint64_t i) const {
        const uint64_t m = slot[i].hi >> 36;
        return {uint8_t(m & 31), uint8_t(m >> 5 & 31), uint8_t(m >> 10 & 7)};
    }
    void set(uint64_t i, State s, Move m) {
        slot[i].hi = (slot[i].hi & HI_MASK) | uint64_t(m.from | m.to << 5 | m.promo << 10) << 36 | uint64_t(s) << 49;
    }
};
static Store S;

// ---------- search for a move ----------
constexpr int SAFE = 10000, LOST = -10000, INF = 20000;  // from White's point of view
static const int VALUE[7] = {0, 100, 290, 300, 480, 900, 0};

static int (*other_evaluate)(const Pos&) = nullptr;  // a different evaluation for dfpn.cpp
static int evaluate(const Pos& p) {
    if (other_evaluate) return other_evaluate(p);
    int score = 0;
    for (int s = 0; s < N; s++) {
        const int q = p.b[s], k = kind(q), y = s / W;
        if (!q || k == KING) continue;
        // a black piece is worth slightly more than one's own: exchanges make the proof simpler
        if (is_white(q)) score += VALUE[k] + (k == PAWN ? 12 * (y - 1) * y : 0);
        else score -= VALUE[k] * 108 / 100 + (k == PAWN ? 12 * (H - 2 - y) * (H - 1 - y) : 0);
    }
    return score;
}

struct TTEntry { uint64_t key = 0; int16_t score = 0; int8_t depth = 0; uint8_t bound = 0; Move move; };

struct Searcher {
    std::vector<TTEntry> tt = std::vector<TTEntry>(1 << 16);
    uint64_t nodes = 0, limit = 0;
    uint64_t age = 0;
    bool aborted = false;

    // Known result: a table or the set built so far. true if a value was obtained
    bool known(const Pos& p, int pieces, int ply, int& score) const {
        if (Value v; T.find(p, pieces, v)) {
            score = (p.white ? v == LOSS : v == WIN) ? LOST + ply : SAFE - ply;
            return true;
        }
        if (p.white && ply > 0) {
            const int64_t i = S.find(key_of(p));
            if (i >= 0 && S.state(i) != OPEN) {
                score = S.state(i) == BAD ? LOST + ply : SAFE - ply;
                return true;
            }
        }
        return false;
    }

    // The value is always for White; the side to move maximises or minimises
    int search(const Pos& p, int depth, int alpha, int beta, int ply, int pieces, Move* best_out) {
        if (++nodes > limit) { aborted = true; return 0; }
        int score;
        if (known(p, pieces, ply, score)) return score;
        const bool check = in_check(p, p.white);
        const bool quiet_only = depth <= 0 && !check;
        int best = p.white ? -INF : INF;
        if (quiet_only || ply > 40) {
            best = evaluate(p);
            if (ply > 40) return best;
            if (p.white ? best >= beta : best <= alpha) return best;
            if (p.white) alpha = std::max(alpha, best); else beta = std::min(beta, best);
        }
        uint64_t h = 0;
        TTEntry* e = nullptr;
        Move first{};
        if (!quiet_only) {
            Key raw{0, 0};
            memcpy(&raw.lo, p.b, 8);
            uint64_t mid, end = p.b[24] | uint64_t(p.white) << 8;
            memcpy(&mid, p.b + 8, 8);
            memcpy(&raw.hi, p.b + 16, 8);
            h = hash({raw.lo * 31 + mid, raw.hi * 17 + end}) ^ age * 0x9E3779B97F4A7C15ull;
            e = &tt[h & (tt.size() - 1)];
            if (e->key == h) {
                first = e->move;
                if (e->depth >= depth && ply > 0) {
                    if (e->bound == 0) return e->score;
                    if (e->bound == 1 && e->score >= beta) return e->score;
                    if (e->bound == 2 && e->score <= alpha) return e->score;
                }
            }
        }
        MoveList l;
        raw_moves(p, l, quiet_only);
        int order[160];
        for (int i = 0; i < l.n; i++) {
            const Move m = l.m[i];
            const int victim = VALUE[kind(p.b[m.to])];
            order[i] = victim ? 1000 + victim * 8 - VALUE[kind(p.b[m.from])] : 0;
            if (m.promo) order[i] += VALUE[m.promo];
            if (m == first && !(first == Move{})) order[i] = 1 << 20;
        }
        const int a0 = alpha, b0 = beta;
        Move best_move{};
        bool any = false;
        Pos q;
        for (int i = 0; i < l.n; i++) {
            int j = i;
            for (int k = i + 1; k < l.n; k++) if (order[k] > order[j]) j = k;
            std::swap(l.m[i], l.m[j]);
            std::swap(order[i], order[j]);
            const Move m = l.m[i];
            if (!make(p, m, q)) continue;
            any = true;
            const int v = search(q, depth - 1, alpha, beta, ply + 1, pieces - (p.b[m.to] != 0), nullptr);
            if (aborted) return 0;
            if (p.white ? v > best : v < best) { best = v; best_move = m; }
            if (p.white) alpha = std::max(alpha, best); else beta = std::min(beta, best);
            if (alpha >= beta) break;
        }
        if (!any && !quiet_only)  // checkmate or stalemate; stalemate of White is fine
            return p.white && check ? LOST + ply : SAFE - ply;
        if (e) *e = {h, int16_t(best), int8_t(std::max(depth, 0)), uint8_t(best >= b0 ? 1 : best <= a0 ? 2 : 0), best_move};
        if (best_out) *best_out = best_move;
        return best;
    }

    // White's best move. Searches deeper until it finds a proven way out or the node limit is reached
    int choose(const Pos& p, uint64_t budget, Move& move) {
        age++;
        nodes = 0;
        aborted = false;
        const int pieces = count_pieces(p);
        int score = 0;
        // depth 2 is required: it sees all replies of Black
        for (int depth = 2; depth <= 24; depth++) {
            limit = depth == 2 ? ~0ull : budget;
            Move m{};
            const int v = search(p, depth, -INF, INF, 0, pieces, &m);
            if (aborted) break;
            score = v;
            move = m;
            if (std::abs(v) > SAFE - 100) break;
        }
        return score;
    }
};

// ---------- building the set ----------
static bool no_moves(const Pos& p) {
    MoveList l;
    raw_moves(p, l);
    Pos q;
    for (int i = 0; i < l.n; i++) if (make(p, l.m[i], q)) return false;
    return true;
}

static std::set<Material>* used = nullptr;  // if given, replies marks here the 6-piece sets whose result was used

// Positions after all replies of Black. lost = true if one of them is lost according to a table
static void replies(const Pos& black_to_move, std::vector<Pos>& out, bool& lost) {
    out.clear();
    MoveList l;
    raw_moves(black_to_move, l);
    Pos q;
    for (int i = 0; i < l.n; i++) {
        if (!make(black_to_move, l.m[i], q)) continue;
        const int n = count_pieces(q);
        if (Value v; T.find(q, n, v)) {
            if (v == LOSS) lost = true;
            if (used && n > MAX_TABLE) add_with_promotions(material(q), *used);
        }
        else out.push_back(q);
    }
}

// Where the work goes: expanded positions by number of pieces and White's material advantage
static void statistics() {
    uint64_t by[N + 1][6] = {}, total = 0;
    std::vector<std::string> sample[6];
    for (uint64_t i = 0; i < S.slot.size(); i++) {
        if (Store::empty(S.slot[i]) || S.state(i) != CHOSEN) continue;
        const Pos p = pos_from(S.key(i));
        int diff = 0;
        for (int s = 0; s < N; s++) diff += (is_white(p.b[s]) ? 1 : -1) * VALUE[kind(p.b[s])];
        const int c = diff < -250 ? 0 : diff < -50 ? 1 : diff <= 50 ? 2 : diff <= 250 ? 3 : diff <= 700 ? 4 : 5;
        by[count_pieces(p)][c]++;
        total++;
        if (sample[c].size() < 6 && hash(S.key(i)) % 9973 == 0) sample[c].push_back(to_fen(p) + " " + move_name(S.move(i)));
    }
    printf("shares of expanded positions, %%\npieces  <-2.5  -2.5..  equal   ..2.5   ..7    >7\n");
    for (int n = 0; n <= N; n++) {
        uint64_t sum = 0;
        for (uint64_t v : by[n]) sum += v;
        if (!sum) continue;
        printf("%5d ", n);
        for (uint64_t v : by[n]) printf(" %6.2f", 100.0 * v / total);
        printf("\n");
    }
    for (auto& v : sample) { for (auto& x : v) printf("  %s", x.c_str()); printf("\n"); }
}

// The move from the set for the real position (without mirroring)
static Move strategy_move(const Pos& p) {
    bool mirrored;
    const int64_t i = S.find(key_of(p, mirrored));
    if (i < 0 || S.state(i) != CHOSEN) { printf("export error\n"); exit(4); }
    Move m = S.move(i);
    if (mirrored && !(m == Move{}))
        for (uint8_t* s : {&m.from, &m.to}) *s = *s / W * W + (W - 1 - *s % W);
    return m;
}

// Writes a strategy for bin/verify5_english: mirror images separately, positions covered by tables are not written.
// The tables line: 5 and the names of the 6-piece sets on which the strategy rests, together with their promotions
static bool export_proof(const char* path, const Pos& root, uint64_t max, const std::set<Material>& sets) {
    FILE* f = fopen(path, "w");
    if (!f) { perror(path); return false; }
    fprintf(f, "board %d %d\nclaim white holds\ntables %d", W, H, MAX_TABLE);
    for (Material m : sets) fprintf(f, " %s", Tables::name(m).c_str());
    fprintf(f, "\nstart %s %c\n", to_fen(root).c_str(), root.white ? 'w' : 'b');
    struct KeyHash { size_t operator()(const Key& k) const { return hash(k); } };
    std::unordered_set<Key, KeyHash> seen;
    std::vector<Pos> walk;
    auto visit = [&](const Pos& p) {
        Key k{0, 0};
        for (int s = 0; s < N; s++) (s < 16 ? k.lo : k.hi) |= uint64_t(p.b[s]) << 4 * (s % 16);
        if (seen.insert(k).second) walk.push_back(p);
    };
    auto answer = [&](const Pos& black) {
        MoveList l;
        raw_moves(black, l);
        Pos q;
        for (int i = 0; i < l.n; i++) {
            Value v;
            if (make(black, l.m[i], q) && !T.find(q, count_pieces(q), v)) visit(q);
        }
    };
    Value known;
    if (!root.white) answer(root); else if (!T.find(root, count_pieces(root), known)) visit(root);
    while (!walk.empty() && seen.size() <= max) {
        const Pos p = walk.back();
        walk.pop_back();
        const Move m = strategy_move(p);
        fprintf(f, "%s %s 0\n", to_fen(p).c_str(), m == Move{} ? "-" : move_name(m).c_str());
        Pos q;
        if (!(m == Move{}) && make(p, m, q)) answer(q);
    }
    const bool failed = ferror(f);
    if (fclose(f) || failed) { printf("EXPORT ERROR: %s was not written completely\n", path); return false; }
    if (seen.size() > max) { remove(path); printf("the export has more than %llu positions, the file was not written\n", (unsigned long long)max); return false; }
    printf("exported to %s: %zu positions\n", path, seen.size());
    return true;
}

int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "bin/solve POSITION w|b [nodes] [position_limit] [threshold] [seconds]\n"); return 2; }
    const Pos root = from_fen(argv[1], argv[2][0] == 'w');
    const uint64_t budget = argc > 3 ? atoll(argv[3]) : 80000;
    const uint64_t cap = argc > 4 ? atoll(argv[4]) : 100000000;
    const int threshold = argc > 5 ? atoi(argv[5]) : -450;
    const double seconds = argc > 6 ? atof(argv[6]) : 1e18;
    std::signal(SIGINT, [](int) { stop_flag = 1; });
    std::signal(SIGTERM, [](int) { stop_flag = 1; });
    if (T.open_all().empty()) return 1;
    printf("sets in the tables: %zu\n", T.all.size());
    S.init(cap);
    const char* state = getenv("STATE");
    const bool resumed = state && S.load(state);

    const int THREADS = 8;
    std::vector<Searcher> workers(THREADS);
    std::vector<uint32_t> stack, roots;
    std::vector<Pos> kids;
    const auto t0 = std::chrono::steady_clock::now();
    auto elapsed = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    const uint32_t NO_PARENT = ~0u;

    auto push_position = [&](const Pos& p, uint32_t par, std::vector<uint32_t>* keep) {
        bool fresh;
        const uint32_t i = S.add(key_of(p), par, fresh);
        if (keep) { keep->push_back(i); S.parent[i] = NO_PARENT; }  // in a loaded state it could have had a parent
        if (fresh || (keep && S.state(i) == OPEN)) stack.push_back(i);
        return S.state(i);
    };
    if (Value v; root.white && T.find(root, count_pieces(root), v)) {
        if (v == LOSS) { printf("NOT PROVEN: lost at once according to a table\n"); return 1; }
        printf("the starting position is in a table, nothing to search\n");
    } else if (root.white) push_position(root, NO_PARENT, &roots);
    else {
        bool lost = false;
        replies(root, kids, lost);
        if (lost) { printf("NOT PROVEN: lost at once according to a table\n"); return 1; }
        for (const Pos& p : kids) push_position(p, NO_PARENT, &roots);
    }

    uint64_t chosen = 0, bad = 0, skipped = 0;
    if (resumed) for (uint64_t i = 0; i < S.slot.size(); i++) { chosen += S.state(i) == CHOSEN; bad += S.state(i) == BAD; }
    double next_report = 0;
    size_t low = 0;  // shortest queue since the last report: it decreases when branches are really being closed
    auto report = [&](const char* what) {
        printf("[%7.0f s] %s positions %llu, expanded %llu, refuted %llu, in the queue %zu (minimum %zu), skipped %llu\n", elapsed(), what,
               (unsigned long long)S.count, (unsigned long long)chosen, (unsigned long long)bad, stack.size(), low, (unsigned long long)skipped);
        fflush(stdout);
    };

    struct Job { uint32_t i; Move m; int score; };
    std::vector<Job> jobs;
    for (int round = 1;; round++) {
        while (!stack.empty()) {
            if (stop_flag || elapsed() > seconds) { report("STOPPED:"); statistics(); if (state) printf(S.save(state) ? "state saved\n" : "ERROR WHILE SAVING\n"); return 1; }
            if (S.count + BATCH * 40 > cap) { report("POSITION LIMIT:"); statistics(); if (state) printf(S.save(state) ? "state saved\n" : "ERROR WHILE SAVING\n"); return 1; }
            jobs.clear();
            while (!stack.empty() && jobs.size() < BATCH) {
                const uint32_t i = stack.back();
                stack.pop_back();
                if (S.state(i) != OPEN) continue;
                // the parent changed its mind: the position is probably not needed any more; if it is, the walk will bring it back
                bool stale = false;
                uint32_t a = S.parent[i];
                for (int k = 0; k < 12 && a != NO_PARENT; k++, a = S.parent[a]) if (S.state(a) != CHOSEN) { stale = true; break; }
                if (stale) { skipped++; continue; }
                jobs.push_back({i, {}, 0});
            }
            low = std::min(low, stack.size());
            std::atomic<size_t> at{0};
            std::vector<std::thread> pool;
            for (int k = 0; k < THREADS; k++) pool.emplace_back([&, k] {
                for (size_t j; (j = at++) < jobs.size(); )
                    jobs[j].score = workers[k].choose(pos_from(S.key(jobs[j].i)), budget, jobs[j].m);
            });
            for (auto& th : pool) th.join();
            for (const Job& j : jobs) {
                if (S.state(j.i) != OPEN) continue;
                const Pos p = pos_from(S.key(j.i));
                Pos q;
                bool refuted = j.score < threshold;
                kids.clear();
                if (j.m == Move{}) {
                    if (!no_moves(p) || in_check(p, true)) refuted = true;  // stalemate is allowed
                } else if (!refuted) {
                    make(p, j.m, q);
                    replies(q, kids, refuted);
                    for (const Pos& c : kids) {
                        const int64_t i = S.find(key_of(c));
                        if (i >= 0 && S.state(i) == BAD) refuted = true;
                    }
                }
                if (!refuted) {
                    S.set(j.i, CHOSEN, j.m);
                    chosen++;
                    for (const Pos& c : kids) push_position(c, j.i, nullptr);
                    continue;
                }
                S.set(j.i, BAD, {});
                bad++;
                const uint32_t par = S.parent[j.i];
                if (par == NO_PARENT) { report("NOT PROVEN, a position from the start was refuted:"); printf("%s\n", to_fen(p).c_str()); return 1; }
                if (S.state(par) == CHOSEN) { S.set(par, OPEN, {}); chosen--; stack.push_back(par); }
            }
            if (elapsed() > next_report) { report(""); next_report = elapsed() + 30; low = stack.size(); }
        }
        // Walk from the start: look for expansions that lead to refuted positions, and for positions not expanded yet
        std::vector<bool> seen(S.slot.size());
        std::vector<uint32_t> walk;
        uint64_t reach = 0, by_pieces[N + 1] = {};
        std::set<Material> sets;
        used = &sets;
        if (Value v; !root.white) { bool lost = false; replies(root, kids, lost); }
        else if (count_pieces(root) > MAX_TABLE && T.find(root, count_pieces(root), v)) add_with_promotions(material(root), sets);
        for (uint32_t r : roots) if (!seen[r]) { seen[r] = true; walk.push_back(r); }
        while (!walk.empty()) {
            const uint32_t i = walk.back();
            walk.pop_back();
            const Pos p = pos_from(S.key(i));
            reach++;
            by_pieces[count_pieces(p)]++;
            if (S.state(i) != CHOSEN) { if (S.state(i) == OPEN) stack.push_back(i); else { printf("error: a refuted position in the set\n"); return 4; } continue; }
            const Move m = S.move(i);
            if (m == Move{}) continue;
            Pos q;
            if (!make(p, m, q)) { printf("error: impossible move\n"); return 4; }
            bool lost = false;
            replies(q, kids, lost);
            for (const Pos& c : kids) {
                const int64_t k = S.find(key_of(c));
                if (k < 0) { printf("error: a reply is not in the set\n"); return 4; }
                if (S.state(k) == BAD) lost = true;
            }
            if (lost) { S.set(i, OPEN, {}); chosen--; stack.push_back(i); continue; }
            for (const Pos& c : kids) {
                const uint32_t k = S.find(key_of(c));
                if (!seen[k]) { seen[k] = true; S.parent[k] = i; walk.push_back(k); }
            }
        }
        used = nullptr;
        printf("walk %d: reachable %llu, still to expand %zu\n", round, (unsigned long long)reach, stack.size());
        if (stack.empty()) {
            report("CLOSED:");
            printf("PROVEN (by the tables and the C++ rules): White does not lose. Positions in the strategy: %llu\n", (unsigned long long)reach);
            for (int n = 0; n <= N; n++) if (by_pieces[n]) printf("  pieces %2d: %llu\n", n, (unsigned long long)by_pieces[n]);
            printf("sets of 6 pieces on which the strategy rests: %zu\n", sets.size());
            const char* path = getenv("EXPORT");
            if (!path) return 0;
            // The state first: the export can fail, and the calculation is long
            if (state) printf(S.save(state) ? "state saved\n" : "ERROR WHILE SAVING\n");
            fflush(stdout);
            return export_proof(path, root, 100000000, sets) ? 0 : 5;
        }
    }
}
