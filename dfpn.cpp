// Second search "White does not lose" for 5x5 chess: by proof numbers (df-pn).
//
//   bin/dfpn POSITION w|b [seconds] [position_limit] [name=value ...]
//
// A position has two numbers: h - how much work is left to show "White holds", l - "Black checkmates".
// The search goes where the numbers are smaller. EXPORT=file: write a strategy for bin/verify5_english. STATE=file: as in solve.
//
// A position repeated on the current path: White holds, but conditionally: if that earlier position stands.
// Conditional results live in Tent and move to S only when a walk has shown that the set is closed (commit).
// Checkmate does not depend on repetitions: for Black a repetition is always a failure.
//
// Settings (name=value):
//   threads  number of threads; seconds are counted per thread. Each has its own working numbers and slightly different settings (VARIANTS, noise),
//            only the storage S of unconditional results is common. Common working numbers alone were tried: the threads get in each other's way.
//   shared   1 - the threads build one proof: common working numbers, a busy branch costs more by the number of threads in it,
//            a solved one calls the others out of itself at once, all use the same evaluation settings (one by one these changes do not help)
//   learned  1 - evaluation from runs/dfpn/learn/pst.txt (not included) instead of material
//   locked   so many points for White for each pair of pawns blocking each other (a closed position is easier to hold)
//   transfer transfer of proofs: White held after one reply - try the same plan after the others,
//            visiting at most so many positions; 0 - off
//   noise    random addition to the evaluation in all threads but the first, in hundredths of a pawn
//   bits     size of the table of working numbers of one thread, 2^bits entries of 24 bytes
//   center, scale  initial numbers, h = 2^(-(value - center) / scale), l the other way round
//   depth    evaluation by an ordinary search of so many plies (0 - only exchanges); -1 - material alone
//   base     both numbers are multiplied by 2^base. Without it they end up at 1 and almost all moves look equal.
//            Too large a value drowns the term "how many replies are left", and the proof swells.
#define main solve_main  // storage, evaluation, export - from the first search
#include "solve.cpp"
#undef main
#include <array>
#include <cmath>
#include <ctime>
#include <map>
#include <mutex>
#include <unordered_map>

constexpr uint32_t BIG = 1000000000, CAP = 100000000;  // BIG: the result is known; CAP: the largest ordinary number
constexpr int FREE = 1 << 30, MAX_PLY = 1200;
static int center = -300, scale = 150, depth = 0, base = 8, threads = 1, noise = 40, bits = 26, learned = 0, locked = 0, transfer = 0, shared = 0, keep = 3;
static const std::map<std::string, int*> OPTIONS{{"center", &center}, {"scale", &scale}, {"depth", &depth}, {"base", &base}, {"threads", &threads}, {"noise", &noise}, {"bits", &bits}, {"learned", &learned}, {"locked", &locked}, {"transfer", &transfer}, {"shared", &shared}, {"keep", &keep}};

// lo, hi - the earliest and the latest ancestor (number on the path) on which "holds" depends; FREE, -1 - on none
struct Val { uint32_t h, l; int lo = FREE, hi = -1; };
constexpr Val HOLDS{0, BIG}, LOSES{BIG, 0};

struct Node { Pos p; Key k; };
static Node canonical(const Pos& p) {
    bool mirrored;
    Node n{p, key_of(p, mirrored)};
    if (mirrored) { n.p = pos_from(n.k); n.p.white = p.white; }
    return n;
}

// Working numbers of one thread; old ones are displaced
struct Work {
    struct Entry { uint64_t code; uint32_t h, l, effort; };
    std::vector<Entry> e;
    uint64_t mask;
    explicit Work(int bits) : e(1ull << bits), mask((1ull << bits) - 4) {}
    static uint64_t code(const Node& n) { return (hash(n.k) ^ (n.p.white ? 0 : 0x5851F42D4C957F2Dull)) | 1; }
    // Several threads write to the table at once: the code is mixed with the numbers, so a half-written line is not recognised
    static uint64_t seal(uint64_t c, uint32_t h, uint32_t l) { return c ^ (uint64_t(h) << 32 | l) * 0x9E3779B97F4A7C15ull; }
    bool get(uint64_t c, Val& v) const {
        const Entry* b = &e[c >> 20 & mask];
        for (int i = 0; i < 4; i++) {
            if (const uint32_t h = b[i].h, l = b[i].l; b[i].code == seal(c, h, l)) { v = {h, l}; return true; }
        }
        return false;
    }
    void put(uint64_t c, uint32_t h, uint32_t l, uint64_t effort) {
        Entry* b = &e[c >> 20 & mask];
        Entry* victim = b;
        bool same = false;
        for (int i = 0; i < 4 && !same; i++) {
            if (b[i].code == seal(c, b[i].h, b[i].l)) { victim = b + i; effort += b[i].effort; same = true; }
            else if (b[i].effort < victim->effort) victim = b + i;
        }
        if (!same) for (int i = 0; i < 4; i++) b[i].effort -= b[i].effort / 8;
        *victim = {seal(c, h, l), h, l, uint32_t(std::min<uint64_t>(effort, 4000000000u))};
    }
};
// Unconditional results in S. One thread writes at a time; lo is written last, so a reader sees the whole entry or none
static std::mutex store_lock;
static std::atomic<uint64_t> held{0}, lost{0}, conflicts{0};
static std::atomic<bool> stop_all{false};
static void mark(Key k, State st, Move m) {
    std::lock_guard<std::mutex> g(store_lock);
    for (uint64_t i = hash(k) & S.mask;; i = (i + 1) & S.mask) {
        if (Store::empty(S.slot[i])) {
            const uint64_t hi = k.hi | uint64_t(m.from | m.to << 5 | m.promo << 10) << 36 | uint64_t(st) << 49;
            std::atomic_ref<uint64_t>(S.slot[i].hi).store(hi, std::memory_order_release);
            std::atomic_ref<uint64_t>(S.slot[i].lo).store(k.lo, std::memory_order_release);
            S.count++;
            (st == CHOSEN ? held : lost)++;
            return;
        }
        if (S.slot[i].lo == k.lo && (S.slot[i].hi & HI_MASK) == k.hi) {
            if (S.state(i) != st) conflicts++;  // must not happen: it would mean an error somewhere
            return;
        }
    }
}

static int PST[13][N], PST_LOCKED, PST_FREE;
static int locked_pairs(const Pos& p) {
    int n = 0;
    for (int s = W; s < N - W; s++) n += p.b[s] == PAWN && s + W < N && p.b[s + W] == PAWN + 6;
    return n;
}
static int learned_evaluate(const Pos& p) {
    int score = PST_FREE - 300;  // the zero of the model ("holds" and "lost" equally likely) is where material has -300
    for (int s = 0; s < N; s++) score += PST[p.b[s]][s];
    return std::clamp(score + PST_LOCKED * locked_pairs(p), -5000, 5000);
}
static bool load_learned(const char* path) {
    FILE* f = fopen(path, "r");
    if (!f) return false;
    bool ok = true;
    for (int k = 1; k <= 12; k++) for (int s = 0; s < N; s++) ok &= fscanf(f, "%d", &PST[k][s]) == 1;
    ok &= fscanf(f, "%d %d", &PST_LOCKED, &PST_FREE) == 2;
    fclose(f);
    other_evaluate = learned_evaluate;
    return ok;
}

struct KeyHash { size_t operator()(const Key& k) const { return hash(k); } };
struct Tentative { Move m; int lo, hi; uint64_t sig; };

constexpr int VARIANTS[8][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, -150}, {2, 0}, {0, 150}, {1, -150}, {-2, 0}};  // additions to base and center

static std::vector<std::atomic<uint8_t>> busy(1 << 22);          // shared: how many threads are in the position now
static std::array<std::atomic<uint64_t>, 64> solved_note;        // shared: the last position solved by another thread

struct Dfpn {  // one thread
    const int id, kin;  // kin - number of the group of settings: with common numbers all have the same
    Work& work;
    Dfpn(int id, Work& work) : id(id), kin(shared ? 0 : id), work(work) {}
    std::vector<uint64_t> stack = std::vector<uint64_t>(MAX_PLY + 1);  // codes of the positions from the start to the current one
    int leave = FREE;                                                    // go back up to this depth: it is already solved there
    static std::atomic<uint8_t>& busy_at(uint64_t code) { return busy[code >> 30 & (busy.size() - 1)]; }
    std::unordered_map<Key, Tentative, KeyHash> tent;
    std::vector<Key> path;       // positions with White to move from the start to the current one
    std::vector<uint64_t> sigs;  // signature of the path to each of them
    uint8_t bloom[4096] = {};
    struct Child { Node n; Move m; Val v; };
    std::vector<std::vector<Child>> pool = std::vector<std::vector<Child>>(MAX_PLY + 1);
    uint64_t visits = 0, commits = 0, holes = 0;
    size_t deepest = 0;
    Searcher quick;
    std::vector<std::pair<uint32_t, int16_t>> scores = std::vector<std::pair<uint32_t, int16_t>>(1 << 22);  // values, so as not to search again

    int estimate(const Node& n) {
        if (depth < 0) return evaluate(n.p);
        const uint64_t c = Work::code(n);
        auto& e = scores[c >> 32 & (scores.size() - 1)];
        if (e.first != uint32_t(c)) {
            quick.limit = ~0ull;
            e = {uint32_t(c), int16_t(quick.search(n.p, depth, -INF, INF, 1, count_pieces(n.p), nullptr))};
        }
        return e.second;
    }

    double shake(const Node& n) const { return kin ? double((Work::code(n) * (2 * kin + 1) * 0x9E3779B97F4A7C15ull) >> 40) / (1 << 24) * 2 * noise - noise : 0; }

    // known: numbers the thread itself remembers. If a line was displaced from the common table, they stay, not the initial value
    Val lookup(const Node& n, const Val* known = nullptr) {
        if (Value v; T.find(n.p, count_pieces(n.p), v)) return (n.p.white ? v == LOSS : v == WIN) ? LOSES : HOLDS;
        if (n.p.white) {
            const int64_t i = S.find(n.k);
            if (i >= 0) return S.state(i) == CHOSEN ? HOLDS : LOSES;
            if (bloom[hash(n.k) & 4095])
                for (int j = int(path.size()) - 1; j >= 0; j--) if (path[j] == n.k) return {0, BIG, j, j};
            const auto t = tent.find(n.k);
            if (t != tent.end() && t->second.hi < int(path.size()) && sigs[t->second.hi] == t->second.sig)
                return {0, BIG, t->second.lo, t->second.hi};
        }
        if (Val v; work.get(Work::code(n), v)) {
            if (shared && v.h && v.l) { uint32_t& x = n.p.white ? v.l : v.h; x = std::min(x + busy_at(Work::code(n)).load(std::memory_order_relaxed), CAP); }
            return v;
        }
        if (known) return *known;
        const double x = std::clamp((estimate(n) + locked * locked_pairs(n.p) - center - VARIANTS[kin & 7][1] + shake(n)) / scale, -10.0, 10.0);
        auto number = [&](double e) { return uint32_t(std::exp2(std::clamp(e + base + VARIANTS[kin & 7][0], 0.0, 20.0))); };
        return {number(-x), number(x)};
    }

    // Is the set closed from position k with move m? If yes, the whole set becomes unconditional
    bool commit(Key k, Move m) {
        std::unordered_map<Key, Move, KeyHash> seen{{k, m}};
        std::vector<Key> walk{k};
        std::vector<Pos> kids;
        while (!walk.empty()) {
            const Key at = walk.back();
            walk.pop_back();
            const Move move = seen.at(at);
            if (move == Move{}) continue;  // stalemate
            Pos q;
            bool bad = !make(pos_from(at), move, q);
            if (!bad) replies(q, kids, bad);
            for (const Pos& c : kids) {
                const Key ck = key_of(c);
                if (bad || seen.count(ck)) continue;
                const int64_t i = S.find(ck);
                if (i >= 0) { bad = S.state(i) != CHOSEN; continue; }
                const auto t = tent.find(ck);
                if (t == tent.end()) { bad = true; continue; }
                seen.emplace(ck, t->second.m);
                walk.push_back(ck);
            }
            if (bad) {
                holes++;
                for (const auto& [x, y] : seen) tent.erase(x);
                return false;
            }
        }
        for (const auto& [x, y] : seen) { mark(x, CHOSEN, y); tent.erase(x); }
        commits++;
        return true;
    }

    // The move from S for the position in its own orientation; false if it is not there or the result comes from a table
    static bool known_move(const Pos& p, Move& m) {
        bool mirrored;
        const int64_t i = S.find(key_of(p, mirrored));
        if (i < 0 || S.state(i) != CHOSEN) return false;
        m = S.move(i);
        if (mirrored && !(m == Move{})) for (uint8_t* x : {&m.from, &m.to}) *x = *x / W * W + (W - 1 - *x % W);
        return true;
    }

    uint64_t tried = 0, copied = 0;
    // Does White hold in p by playing as in the already solved model? Success is a closed set, unconditional at once
    bool imitate(const Pos& p, const Pos& model) {
        tried++;
        std::unordered_map<Key, Move, KeyHash> seen;  // the move is in the orientation of the key
        std::vector<std::pair<Pos, Pos>> walk{{p, model}};
        seen.emplace(key_of(p), Move{});
        while (!walk.empty()) {
            const auto [at, like] = walk.back();
            walk.pop_back();
            Move m;
            if (int(seen.size()) > transfer || !known_move(like, m) || m == Move{}) return false;
            const int mine = at.b[m.from];
            if (!is_white(mine) || mine != like.b[m.from]) return false;
            MoveList l;
            raw_moves(at, l);
            Pos q, model_q;
            bool legal = false;
            for (int i = 0; i < l.n && !legal; i++) legal = l.m[i] == m;
            if (!legal || !make(at, m, q) || !make(like, m, model_q)) return false;
            bool mirrored;
            const Key k = key_of(at, mirrored);
            Move stored = m;
            if (mirrored) for (uint8_t* x : {&stored.from, &stored.to}) *x = *x / W * W + (W - 1 - *x % W);
            seen[k] = stored;
            l.n = 0;
            raw_moves(q, l);
            for (int i = 0; i < l.n; i++) {
                Pos next, model_next;
                if (!make(q, l.m[i], next)) continue;
                if (Value v; T.find(next, count_pieces(next), v)) { if (v == LOSS) return false; continue; }
                const Key nk = key_of(next);
                if (seen.count(nk)) continue;
                if (const int64_t j = S.find(nk); j >= 0) { if (S.state(j) != CHOSEN) return false; continue; }
                if (model_q.b[l.m[i].from] != q.b[l.m[i].from] || !make(model_q, l.m[i], model_next)) return false;
                seen.emplace(nk, Move{});
                walk.push_back({next, model_next});
            }
        }
        for (const auto& [x, y] : seen) mark(x, CHOSEN, y);
        copied++;
        return true;
    }

    void expand(const Node& n, std::vector<Child>& kids) {
        kids.clear();
        MoveList l;
        raw_moves(n.p, l);
        Pos q;
        for (int i = 0; i < l.n; i++) {
            if (!make(n.p, l.m[i], q)) continue;
            kids.push_back({canonical(q), l.m[i], {}});
            kids.back().v = lookup(kids.back().n);
        }
    }

    Val search(const Node& n, int ply, uint32_t th, uint32_t tl) {
        if (stop_all.load(std::memory_order_relaxed)) return {1, 1};
        if (ply >= MAX_PLY) return {CAP, CAP};
        const uint64_t before = visits++;
        const bool white = n.p.white;
        const int me = int(path.size());
        if (white) {
            path.push_back(n.k);
            sigs.push_back(hash({n.k.lo ^ (me ? sigs[me - 1] * 31 : 7), n.k.hi}));
            bloom[hash(n.k) & 4095]++;
            deepest = std::max(deepest, path.size());
        }
        const uint64_t code = stack[ply] = Work::code(n);
        if (shared) busy_at(code)++;
        const Val v = loop(n, ply, th, tl, me, before);
        if (shared && --busy_at(code) && ((!v.h && v.lo == FREE) || !v.l))
            for (int t = 0; t < threads; t++) if (t != id) solved_note[t].store(code, std::memory_order_relaxed);
        if (white) { path.pop_back(); sigs.pop_back(); bloom[hash(n.k) & 4095]--; }
        return v;
    }

    Val loop(const Node& n, int ply, uint32_t th, uint32_t tl, int me, uint64_t before) {
        const bool white = n.p.white;
        std::vector<Child>& kids = pool[ply];
        expand(n, kids);
        if (kids.empty()) {
            if (!white) return HOLDS;  // checkmate of Black or stalemate
            const bool mate = in_check(n.p, true);
            mark(n.k, mate ? BAD : CHOSEN, {});
            return mate ? LOSES : HOLDS;
        }
        // a - the number used to choose (minimum), b - the one that is added up. For White a = h, for Black a = l
        auto a = [&](const Val& v) { return white ? v.h : v.l; };
        auto b = [&](const Val& v) { return white ? v.l : v.h; };
        const uint32_t ta = white ? th : tl, tb = white ? tl : th;
        for (bool first = true;; first = false) {
            if (shared) {
                if (const uint64_t c = solved_note[id].exchange(0, std::memory_order_relaxed))
                    for (int i = 0; i <= ply; i++) if (stack[i] == c) { leave = std::min(leave, i); break; }
                if (leave < ply) return {1, 1};  // an ancestor is already solved, the numbers are not stored
                if (leave == ply) {
                    leave = FREE;
                    if (const Val v = lookup(n); (!v.h && v.lo == FREE) || !v.l) return v;
                }
                if (!first) for (Child& c : kids) if (c.v.h && c.v.l) c.v = lookup(c.n, keep & 1 ? &c.v : nullptr);
            }
            Child* best = nullptr;
            uint32_t second = BIG, top = 0, open = 0, chosen = BIG;
            for (Child& c : kids) {
                const uint32_t x = a(c.v);
                // if equal, the better move is the one after which the opponent is further from the goal; among proven ones, the one that depends on a later ancestor
                if (!best || x < chosen || (x == chosen && (b(c.v) > b(best->v) || (!x && c.v.lo > best->v.lo)))) {
                    second = std::min(second, chosen);
                    best = &c;
                    chosen = x;
                } else second = std::min(second, x);
                if (b(c.v)) { open++; top = std::max(top, b(c.v)); }
            }
            if (!a(best->v)) {  // one move is enough
                if (!white) { work.put(Work::code(n), BIG, 0, visits - before); return LOSES; }
                Val v = best->v;
                if (v.lo >= me) {
                    if (commit(n.k, best->m)) return HOLDS;
                    for (Child& c : kids) c.v = lookup(c.n);
                    if (!a(best->v)) best->v = {1, 1};
                    continue;
                }
                v.hi = std::min(v.hi, me - 1);
                tent[n.k] = {best->m, v.lo, v.hi, sigs[v.hi]};
                return v;
            }
            if (!open) {  // all moves have been examined
                if (white) { mark(n.k, BAD, {}); return LOSES; }
                Val v = HOLDS;
                for (const Child& c : kids) { v.lo = std::min(v.lo, c.v.lo); v.hi = std::max(v.hi, c.v.hi); }
                if (v.lo == FREE) work.put(Work::code(n), 0, BIG, visits - before);
                return v;
            }
            const uint32_t na = std::min(chosen, CAP), nb = std::min(top + open - 1, CAP);
            const bool aborted = stop_all.load(std::memory_order_relaxed);
            if (na >= ta || nb >= tb || aborted) {
                const Val v = white ? Val{na, nb} : Val{nb, na};
                if (!aborted) work.put(Work::code(n), v.h, v.l, visits - before);
                return v;
            }
            const uint32_t ca = std::min(ta, second >= CAP ? BIG : second + 1 + second / 4), cb = tb - (open - 1);
            best->v = lookup(best->n, shared && keep & 2 ? &best->v : nullptr);  // it may have been solved in another branch
            if (a(best->v) && b(best->v) && a(best->v) < ca && b(best->v) < cb) best->v = white ? search(best->n, ply + 1, ca, cb) : search(best->n, ply + 1, cb, ca);
            if (transfer && !white && !best->v.h && best->v.lo == FREE) {
                Pos model, p;
                make(n.p, best->m, model);
                for (Child& c : kids) if (&c != best && c.v.h && c.v.l && make(n.p, c.m, p) && imitate(p, model)) c.v = HOLDS;
            }
            if (white) if (const int64_t i = S.find(n.k); i >= 0) return S.state(i) == CHOSEN ? HOLDS : LOSES;
        }
    }
};

int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "bin/dfpn POSITION w|b [seconds] [position_limit] [name=value ...]\n"); return 2; }
    const Pos root = from_fen(argv[1], argv[2][0] == 'w');
    if (T.open_all().empty()) return 1;
    const double seconds = argc > 3 ? atof(argv[3]) : 1e18;
    const uint64_t cap = argc > 4 ? atoll(argv[4]) : 50000000;
    for (int i = 5; i < argc; i++) {
        const std::string arg = argv[i], name = arg.substr(0, arg.find('='));
        if (!OPTIONS.count(name) || name.size() == arg.size()) { fprintf(stderr, "no such setting: %s\n", argv[i]); return 2; }
        *OPTIONS.at(name) = atoi(argv[i] + name.size() + 1);
    }
    std::signal(SIGINT, [](int) { stop_flag = 1; });
    std::signal(SIGTERM, [](int) { stop_flag = 1; });
    S.init(cap);
    const char* state = getenv("STATE");  // only unconditional results; the position limit must be the same
    if (state && S.load(state)) printf("positions loaded: %llu\n", (unsigned long long)S.count);
    if (learned && !load_learned("runs/dfpn/learn/pst.txt")) { fprintf(stderr, "no runs/dfpn/learn/pst.txt\n"); return 2; }
    const Node n = canonical(root);
    std::vector<std::unique_ptr<Dfpn>> workers;
    std::vector<std::unique_ptr<Work>> numbers;
    for (int k = 0; k < (shared ? 1 : threads); k++) numbers.push_back(std::make_unique<Work>(bits));
    for (int k = 0; k < threads; k++) workers.push_back(std::make_unique<Dfpn>(k, *numbers[shared ? 0 : k]));
    Val result = workers[0]->lookup(n);
    std::atomic<bool> done{!result.h || !result.l};
    std::vector<std::thread> pool;
    for (auto& w : workers) pool.emplace_back([&, d = w.get()] {
        while (!done && !stop_all) {
            const Val v = d->search(n, 0, BIG, BIG);
            if (stop_all || (v.h && v.l)) continue;
            std::lock_guard<std::mutex> g(store_lock);
            if (!done) { result = v; done = true; }
        }
        stop_all = true;
    });
    auto cpu = [] { return double(clock()) / CLOCKS_PER_SEC; };
    const auto t0 = std::chrono::steady_clock::now();
    auto wall = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    const double cpu0 = cpu();
    auto report = [&](const char* what) {
        uint64_t visits = 0, commits = 0, holes = 0, tent = 0;
        size_t deepest = 0;
        for (auto& w : workers) { visits += w->visits; commits += w->commits; holes += w->holes; tent += w->tent.size(); deepest = std::max(deepest, w->deepest); }
        printf("[%7.0f s] %s visits %llu, holding %llu, lost %llu, conditional %llu, closures %llu, holes %llu, contradictions %llu, depth %zu, CPU %.0f s\n",
               wall(), what, (unsigned long long)visits, (unsigned long long)held, (unsigned long long)lost, (unsigned long long)tent,
               (unsigned long long)commits, (unsigned long long)holes, (unsigned long long)conflicts, deepest, cpu() - cpu0);
        fflush(stdout);
    };
    auto save = [&] {
        std::lock_guard<std::mutex> g(store_lock);
        printf(S.save(state) ? "state saved\n" : "ERROR WHILE SAVING\n");
        fflush(stdout);
    };
    double next_report = 30, next_save = 1800;
    while (!stop_all) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        if (stop_flag || cpu() - cpu0 > seconds * threads || S.count + 100000 > cap) stop_all = true;
        if (wall() > next_report) { report(""); next_report += 30; }
        if (state && wall() > next_save) { save(); next_save = wall() + 1800; }
    }
    for (auto& t : pool) t.join();
    report(!done ? "STOPPED:" : result.h ? "NOT PROVEN, White loses:" : "HOLDS:");
    if (transfer) { uint64_t t = 0, c = 0; for (auto& w : workers) t += w->tried, c += w->copied; printf("successful transfers %llu of %llu\n", (unsigned long long)c, (unsigned long long)t); }
    if (state) save();
    if (!done || result.h) return 1;

    // Walk through the finished strategy: is it closed, and on which 6-piece tables does it rest
    std::set<Material> sets;
    used = &sets;
    std::vector<Pos> walk, kids;
    std::vector<bool> seen(S.slot.size());
    bool bad = false;
    uint64_t size = 0, by[N + 1] = {};
    auto visit = [&](const Pos& p) {
        const int64_t i = S.find(key_of(p));
        if (i < 0 || S.state(i) != CHOSEN) { bad = true; return; }
        if (!seen[i]) { seen[i] = true; size++; by[count_pieces(p)]++; walk.push_back(pos_from(S.key(i))); }
    };
    Value known;
    if (!root.white) { replies(root, kids, bad); for (const Pos& c : kids) visit(c); }
    else if (T.find(root, count_pieces(root), known)) add_with_promotions(material(root), sets);
    else visit(root);
    while (!walk.empty() && !bad) {
        const Pos p = walk.back();
        walk.pop_back();
        const Move m = S.move(S.find(key_of(p)));
        Pos q;
        if (m == Move{}) continue;
        if (!make(p, m, q)) { bad = true; break; }
        replies(q, kids, bad);
        for (const Pos& c : kids) visit(c);
    }
    if (bad) { printf("error: the strategy is not closed\n"); return 4; }
    printf("CLOSED: positions in the strategy %llu, sets of 6 pieces %zu, CPU time %.0f s\n", (unsigned long long)size, sets.size(), cpu() - cpu0);
    for (int i = 0; i <= N; i++) if (by[i]) printf("  pieces %d: %llu\n", i, (unsigned long long)by[i]);
    if (const char* path = getenv("EXPORT")) return export_proof(path, root, 100000000, sets) ? 0 : 5;
    return 0;
}
