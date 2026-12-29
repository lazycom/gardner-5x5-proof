// Проверщик доказательств "не проигрывает" для шахмат 5x5 с таблицами концовок.
//
//   bin/verify5 файл.strategy папка_таблиц [папка_таблиц_6]     код выхода 0 = доказано, 1 = отклонено
//
// Самостоятельная программа: ничего не ищет и не использует код поиска (chess5.hpp, tables.hpp).
// Правила здесь написаны заново и другим способом, чтобы ошибка поиска не повторилась в проверке.
//
// Файл:   board 5 5 / claim white|black holds / tables 5 [наборы из 6 фигур] / start <позиция> <w|b>
//         Наборы до 5 фигур берутся все, из 6 фигур только названные в файле, из второй папки.
//         дальше строки "<позиция> <ход> 0", в каждой ходит доказывающая сторона; "-" значит пат.
// Таблица: имя = фигуры (K, k, затем PNBRQ, затем pnbrq), индекс = сторона (1 белые), потом клетки фигур
//         по порядку в системе счисления 25; одинаковые фигуры по возрастанию клеток.
//         По 2 бита на индекс, исход для ходящей стороны: 0 ничья, 1 выигрыш, 2 проигрыш, 3 нет позиции.
//
// Почему этого достаточно. Назовём позицию с ходом доказывающего надёжной, если таблица её набора загружена
// и не помечает её проигрышем, а если таблицы нет, то когда она есть в файле. Проверяется каждая запись
// загруженных таблиц и каждая строка файла: из надёжной позиции есть ход, после которого ЛЮБОЙ ответ снова ведёт в надёжную, и мата в ней нет.
// Начальная позиция надёжна, значит доказывающий не получит мат никогда.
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
    once.lock();  // печатает только первая найденная ошибка
    printf("ОТКЛОНЕНО: %s\n", why.c_str());
    fflush(stdout);
    _exit(1);
}

// ---------- правила ----------
// Доска 9x9 с рамкой в две клетки: '#' за краем, '.' пусто, буквы как в FEN.
struct Board {
    char c[81];
    bool white;  // чей ход
};
static int cell(int sq) { return (sq / 5 + 2) * 9 + sq % 5 + 2; }       // 0..24 -> доска с рамкой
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

// Вызывает f(откуда, куда, фигура после хода) для ходов стороны white без учёта шаха.
// Если f вернула true, перебор прекращается и результат true.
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
                if (b.c[to] != '.' && !enemy(to)) break;  // край или своя фигура
                if (f(a, to, piece)) return true;
                if (!slides || b.c[to] != '.') break;
            }
    }
    return false;
}
// Под шахом ли король стороны white: может ли соперник взять его следующим ходом
static bool in_check(const Board& b, bool white) {
    const char king = white ? 'K' : 'k';
    return each_move(b, !white, [&](int, int to, char) { return b.c[to] == king; });
}
// Вызывает f(позиция после хода, откуда, куда, фигура) для каждого возможного хода; возвращает их число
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

// ---------- таблицы ----------
static const string KINDS = "PNBRQpnbrq";
struct Table { string name; std::vector<uint8_t> data; uint64_t size = 0; };
static std::vector<Table> tables;
static std::vector<int> table_of(9765625, -1);  // 5^10: по числу фигур каждого вида, от 0 до 4

// Только для наборов до 6 фигур: тогда каждый счётчик не больше 4 и разные наборы не совпадают
static uint32_t signature(string_view kinds) {
    if (kinds.size() > 6) reject("внутренняя ошибка: набор больше 6 фигур");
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
// Исход по таблице или NO_TABLE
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
// То же, когда таблица обязана быть
static int outcome(const Board& b) {
    const int v = look_up(b);
    if (v == NO_TABLE) {
        string kinds;
        for (int s = 0; s < 25; s++) if (b.c[cell(s)] != '.') kinds += b.c[cell(s)];
        reject("нет таблицы для набора " + kinds);
    }
    return v;
}

static void load_table(const string& folder, const string& name) {
    Table t;
    t.name = name;
    const size_t n = name.size();
    for (size_t i = 2; i < n; i++)
        if (KINDS.find(name[i]) == string::npos || (i > 2 && KINDS.find(name[i]) < KINDS.find(name[i - 1])))
            reject("неверное имя таблицы: " + name);
    t.size = 2;
    for (size_t i = 0; i < n; i++) t.size *= 25;
    std::ifstream in(folder + "/" + name, std::ios::binary);
    t.data.resize((t.size + 3) / 4);
    in.read(reinterpret_cast<char*>(t.data.data()), t.data.size());
    if (!in || in.peek() != EOF) reject("нет таблицы или неверный размер: " + name);
    int& slot = table_of[signature(name)];
    if (slot >= 0) reject("таблица названа дважды: " + name);
    slot = tables.size();
    tables.push_back(std::move(t));
}
// Все файлы из small и названные наборы из 6 фигур из big
static void load_tables(const char* small, const char* big, const std::vector<string_view>& named) {
    for (const auto& f : std::filesystem::directory_iterator(small)) {
        const string name = f.path().filename().string();
        if (name.size() < 2 || name.size() > 5 || name.substr(0, 2) != "Kk") reject("чужой файл в таблицах: " + name);
        load_table(small, name);
    }
    if (!named.empty() && !big) reject("файл требует таблиц на 6 фигур, а папка не указана");
    for (string_view name : named) {
        if (name.size() != 6 || name.substr(0, 2) != "Kk") reject("неверное имя таблицы: " + string(name));
        load_table(big, string(name));
    }
}

// Проверяет записи таблицы: исход обязан следовать из исходов после ВСЕХ ходов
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
        // одинаковые фигуры в другом порядке дают тот же расклад с другим индексом: такие записи не используются
        if (exists && (table_index(t, b) != i || in_check(b, !b.white))) exists = false;
        int want = NONE;
        if (exists) {
            count++;
            bool wins = false, all_lose = true;
            const int moves = each_legal(b, [&](const Board& next, int, int, char) {
                const int v = outcome(next);
                if (v == NONE) reject("таблица " + t.name + ": ход ведёт в несуществующую запись");
                wins |= v == LOSS;
                all_lose &= v == WIN;
            });
            want = !moves ? (in_check(b, b.white) ? LOSS : DRAW) : wins ? WIN : all_lose ? LOSS : DRAW;
        }
        if (want != entry(t, i)) reject("таблица " + t.name + ", запись " + std::to_string(i) + " неверна");
    }
    return count;
}

// ---------- файл доказательства ----------
using Key = unsigned __int128;  // 4 бита на клетку: точная запись позиции, совпадения разных позиций невозможны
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
            if (x != 5 || y == 0) reject("неверная позиция " + string(fen));
            x = 0;
            y--;
        } else if (c >= '1' && c <= '5' && x + c - '0' <= 5) {
            x += c - '0';
        } else if (x < 5 && (c == 'K' || c == 'k' || KINDS.find(c) != string::npos)) {
            if ((c == 'P' || c == 'p') && (y == 0 || y == 4)) reject("пешка на крайнем ряду " + string(fen));
            kings += c == 'K';
            other += c == 'k';
            b.c[cell(y * 5 + x++)] = c;
        } else {
            reject("неверная позиция " + string(fen));
        }
    }
    if (x != 5 || y != 0 || kings != 1 || other != 1) reject("неверная позиция " + string(fen));
    return b;
}
// Следующая строка из text, разбитая на поля по одному пробелу; at сдвигается за конец строки
static std::vector<string_view> next_line(string_view text, size_t& at) {
    const size_t end = text.find('\n', at);
    if (end == string_view::npos) reject("файл оборван: последняя строка без перевода строки");
    string_view line = text.substr(at, end - at);
    at = end + 1;
    std::vector<string_view> fields;
    for (size_t p; (p = line.find(' ')) != string_view::npos; line.remove_prefix(p + 1)) fields.push_back(line.substr(0, p));
    fields.push_back(line);
    return fields;
}

static std::vector<Key> known;  // все позиции файла по возрастанию

// Надёжна ли позиция, где ходит доказывающий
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
        if (!reliable(next)) reject(where + ": нет надёжного ответа на " + name_of(a, to, piece, b.c[a]));
    });
}
static void check_line(const std::vector<string_view>& f, bool prover) {
    const Board b = parse(f[0], prover);
    const string where = string(f[0]) + " " + string(f[1]);
    if (in_check(b, !prover)) reject(where + ": не ходящая сторона под шахом");
    Board after = b;
    bool found = false;
    const int moves = each_legal(b, [&](const Board& next, int a, int to, char piece) {
        if (name_of(a, to, piece, b.c[a]) == f[1]) { found = true; after = next; }
    });
    if (f[1] == "-") {
        if (moves || in_check(b, prover)) reject(where + ": это не пат");
        return;
    }
    if (!found) reject(where + ": невозможный ход");
    check_replies(after, where);
}

// Делит работу между потоками
template <class F> static void parallel(size_t jobs, F f) {
    std::atomic<size_t> at{0};
    std::vector<std::thread> pool;
    for (unsigned k = 0; k < std::max(1u, std::thread::hardware_concurrency()); k++)
        pool.emplace_back([&] { for (size_t i; (i = at++) < jobs; ) f(i); });
    for (auto& t : pool) t.join();
}

int main(int argc, char** argv) {
    if (argc != 3 && argc != 4) { fprintf(stderr, "bin/verify5 файл.strategy папка_таблиц [папка_таблиц_6]\n"); return 2; }
    const int fd = open(argv[1], O_RDONLY);
    const off_t length = fd < 0 ? 0 : lseek(fd, 0, SEEK_END);
    if (length <= 0) reject("файл не читается или пуст");
    // Своя копия, а не mmap: файл просматривается дважды, и подмена между проходами дала бы ложное "ДОКАЗАНО"
    std::vector<char> memory(length);
    for (off_t got = 0; got < length; ) {
        const ssize_t n = pread(fd, memory.data() + got, length - got, got);
        if (n <= 0) reject("файл не читается");
        got += n;
    }
    const string_view text(memory.data(), length);

    size_t at = 0;
    using Fields = std::vector<string_view>;
    if (next_line(text, at) != Fields{"board", "5", "5"}) reject("ожидалось: board 5 5");
    const Fields claim = next_line(text, at);
    if (claim != Fields{"claim", "white", "holds"} && claim != Fields{"claim", "black", "holds"}) reject("ожидалось: claim white|black holds");
    Fields named = next_line(text, at);
    if (named.size() < 2 || named[0] != "tables" || named[1] != "5") reject("ожидалось: tables 5 [наборы из 6 фигур]");
    named.erase(named.begin(), named.begin() + 2);
    const Fields first = next_line(text, at);
    if (first.size() != 3 || first[0] != "start" || (first[2] != "w" && first[2] != "b")) reject("ожидалось: start позиция w|b");
    const bool prover = claim[1] == "white";
    const Board start = parse(first[1], first[2] == "w");
    if (in_check(start, !start.white)) reject("в начале под шахом не ходящая сторона");

    // Куски файла по границам строк
    std::vector<size_t> cut = {at};
    while (cut.back() < text.size()) {
        const size_t want = cut.back() + (1 << 20), end = want >= text.size() ? string_view::npos : text.find('\n', want);
        cut.push_back(end == string_view::npos ? text.size() : end + 1);
    }
    const size_t chunks = cut.size() - 1;

    load_tables(argv[2], argc > 3 ? argv[3] : nullptr, named);
    // Первый проход: собрать все позиции. Второй: проверить каждую строку
    std::vector<std::vector<Key>> part(chunks);
    parallel(chunks, [&](size_t i) {
        for (size_t p = cut[i]; p < cut[i + 1]; ) {
            const Fields f = next_line(text, p);
            if (f.size() != 3 || f[2] != "0") reject("ожидалось: позиция ход 0");
            part[i].push_back(key_of(parse(f[0], prover)));
        }
    });
    size_t total = 0;
    for (auto& v : part) total += v.size();
    known.reserve(total);
    for (auto& v : part) { known.insert(known.end(), v.begin(), v.end()); std::vector<Key>().swap(v); }
    std::sort(known.begin(), known.end());
    if (std::adjacent_find(known.begin(), known.end()) != known.end()) reject("одна позиция записана дважды");

    if (start.white == prover) { if (!reliable(start)) reject("начальная позиция не надёжна"); }
    else check_replies(start, "начало");
    std::atomic<uint64_t> checked{0};
    parallel(chunks, [&](size_t i) {
        uint64_t n = 0;
        for (size_t p = cut[i]; p < cut[i + 1]; n++) check_line(next_line(text, p), prover);
        checked += n;
    });
    if (checked != total) reject("внутренняя ошибка: проверены не все строки");
    printf("файл согласован: %llu строк, проверяю таблицы\n", (unsigned long long)checked);
    fflush(stdout);

    // До этого места исходам из таблиц верили на слово; теперь проверяется каждая запись
    std::atomic<uint64_t> table_positions{0};
    std::vector<size_t> order(tables.size());
    for (size_t i = 0; i < order.size(); i++) order[i] = i;
    std::sort(order.begin(), order.end(), [](size_t a, size_t b) { return tables[a].size > tables[b].size; });
    parallel(order.size(), [&](size_t i) { table_positions += check_table(tables[order[i]]); });
    printf("таблицы верны: %zu наборов, %llu позиций\n", tables.size(), (unsigned long long)table_positions);
    fflush(stdout);

    printf("ДОКАЗАНО: %s не проигрывают из позиции %s %s (строк: %llu)\n", prover ? "белые" : "чёрные",
           string(first[1]).c_str(), string(first[2]).c_str(), (unsigned long long)checked);
    return 0;
}
