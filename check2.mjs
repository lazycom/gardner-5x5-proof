// Второй, независимый проверщик доказательств «белые не проигрывают» для шахмат 5x5.
//
//   node check2.mjs файл.strategy [доля таблиц, по умолчанию 1] [потоков, по умолчанию 6]     код 0 = принято, 1 = отклонено
//
// Зачем: чтобы результат не держался на одной программе verify5. Другой язык, правила написаны заново и иначе:
// ходы по заранее составленным лучам, шах ищется от короля наружу, позиции лежат в хеш-таблице с точными ключами.
// Общее с verify5 только описание формата файла и таблиц. Код поиска и verify5 не используется.
//
// Что проверяется
// 1. Каждая строка файла: ход белых возможен, и после ЛЮБОГО ответа чёрных позиция надёжна.
//    Надёжна = есть таблица и в ней не проигрыш, а если таблицы нет, то позиция есть в файле.
// 2. Каждая запись таблиц (или случайная доля): исход следует из исходов после всех ходов.
// 3. Начальная позиция надёжна, а если начинают чёрные, то надёжна после каждого их хода.
// Значит, у белых всегда есть ход, и мата им не будет.
//
// Для сверки правил: node check2.mjs moves < позиции     (строки «FEN w|b» → ходы по алфавиту)
import fs from 'node:fs';
import { Worker, isMainThread, workerData, parentPort } from 'node:worker_threads';

// ---------- правила ----------
// Клетка 0..24: a1 = 0, e1 = 4, a5 = 20. Фигуры: 0 пусто, белые P N B R Q K = 1..6, чёрные = 7..12
const LETTERS = '.PNBRQKpnbrqk';
const CODE = new Uint8Array(128).fill(255);
for (let i = 1; i < 13; i++) CODE[LETTERS.charCodeAt(i)] = i;
const on = (x, y) => x >= 0 && x < 5 && y >= 0 && y < 5;
const reach = (steps, far) => Array.from({ length: 25 }, (_, s) => steps.map(([dx, dy]) => {
  const line = [];
  for (let x = s % 5 + dx, y = (s / 5 | 0) + dy; on(x, y); x += dx, y += dy) { line.push(y * 5 + x); if (!far) break; }
  return line;
}).filter(l => l.length));
const STRAIGHT = reach([[1, 0], [-1, 0], [0, 1], [0, -1]], true), SLANT = reach([[1, 1], [1, -1], [-1, 1], [-1, -1]], true);
const JUMP = reach([[1, 2], [2, 1], [-1, 2], [-2, 1], [1, -2], [2, -1], [-1, -2], [-2, -1]], false).map(l => l.flat());
const NEAR = STRAIGHT.map((l, s) => [...l, ...SLANT[s]].map(r => r[0]));

// Бьют ли клетку s фигуры стороны foe (0 белые, 6 чёрные)
function hit(b, s, foe) {
  const knights = JUMP[s], around = NEAR[s];
  for (let i = 0; i < knights.length; i++) if (b[knights[i]] === foe + 2) return true;
  for (let i = 0; i < around.length; i++) if (b[around[i]] === foe + 6) return true;
  const row = foe ? s + 5 : s - 5, x = s % 5;  // белая пешка бьёт вверх, значит стоит рядом ниже
  if (row >= 0 && row < 25 && ((x > 0 && b[row - 1] === foe + 1) || (x < 4 && b[row + 1] === foe + 1))) return true;
  for (let kind = 3; kind < 5; kind++) {
    const rays = (kind === 3 ? SLANT : STRAIGHT)[s];
    for (let r = 0; r < rays.length; r++) {
      const ray = rays[r];
      for (let i = 0; i < ray.length; i++) {
        const p = b[ray[i]];
        if (p) { if (p === foe + kind || p === foe + 5) return true; break; }
      }
    }
  }
  return false;
}
const checked = (b, side) => hit(b, b.indexOf(side + 6), 6 - side);

// Все законные ходы стороны side (0 белые, 6 чёрные) в out: откуда | куда << 5 | фигура после хода << 10. Возвращает их число
function legal(b, side, out) {
  const foe = 6 - side, king = b.indexOf(side + 6);
  let n = 0;
  const add = (from, to, piece) => {
    const was = b[to], old = b[from];
    b[from] = 0; b[to] = piece;
    if (!hit(b, piece === side + 6 ? to : king, foe)) out[n++] = from | to << 5 | piece << 10;
    b[from] = old; b[to] = was;
  };
  const free = p => p === 0 || (p > 6) !== (side === 6);
  for (let s = 0; s < 25; s++) {
    const p = b[s];
    if (!p || (p > 6) !== (side === 6)) continue;
    const kind = p - side;
    if (kind === 1) {
      const ahead = side ? s - 5 : s + 5, x = s % 5;
      if (ahead < 0 || ahead > 24) throw new Error('пешка на крайнем ряду');
      for (let d = -1; d < 2; d++) {
        if (x + d < 0 || x + d > 4) continue;
        const to = ahead + d, q = b[to];
        if (d === 0 ? q !== 0 : q === 0 || !free(q)) continue;
        if (to < 5 || to > 19) for (let k = 2; k < 6; k++) add(s, to, side + k); else add(s, to, p);
      }
    } else if (kind === 2 || kind === 6) {
      const list = kind === 2 ? JUMP[s] : NEAR[s];
      for (let i = 0; i < list.length; i++) if (free(b[list[i]])) add(s, list[i], p);
    } else {
      for (let part = 0; part < 2; part++) {
        if (part === 0 ? kind === 4 : kind === 3) continue;  // ладья не ходит наискось, слон не ходит прямо
        const rays = (part === 0 ? SLANT : STRAIGHT)[s];
        for (let r = 0; r < rays.length; r++) for (let i = 0; i < rays[r].length; i++) {
          const to = rays[r][i];
          if (free(b[to])) add(s, to, p);
          if (b[to]) break;
        }
      }
    }
  }
  return n;
}
const SQUARE = s => 'abcde'[s % 5] + (1 + (s / 5 | 0));
const move_text = (b, m) => SQUARE(m & 31) + SQUARE(m >> 5 & 31) + (m >> 10 !== b[m & 31] ? LETTERS[m >> 10].toLowerCase() : '');

class Bad extends Error {}
const need = (ok, why) => { if (!ok) throw new Bad(why()); };
// Разбирает позицию из байтов buf[at...] до пробела в b; возвращает место за пробелом
function parse(buf, at, b) {
  let x = 0, y = 4, white = 0, black = 0;
  const from = at, text = () => 'неверная позиция ' + buf.toString('latin1', from, from + 40);
  for (;; at++) {
    const c = buf[at];
    if (c === 32) break;
    if (c === 47) { need(x === 5 && y > 0, text); x = 0; y--; continue; }
    if (c > 48 && c < 54) { need(x + c - 48 <= 5, text); for (let k = c - 48; k; k--) b[y * 5 + x++] = 0; continue; }
    const p = c < 128 ? CODE[c] : 255;
    need(p !== 255 && x < 5 && !((p === 1 || p === 7) && (y === 0 || y === 4)), text);
    if (p === 6) white++; else if (p === 12) black++;
    b[y * 5 + x++] = p;
  }
  need(x === 5 && y === 0 && white === 1 && black === 1, text);
  return at + 1;
}
const fen = b => [4, 3, 2, 1, 0].map(y => Array.from(b.subarray(y * 5, y * 5 + 5), p => LETTERS[p]).join('').replace(/\.+/g, d => d.length)).join('/');

// ---------- таблицы ----------
// Имя: K, k, белые PNBRQ, чёрные pnbrq. Индекс: сторона (1 белые), затем клетки фигур по порядку имени в системе счисления 25,
// одинаковые фигуры по возрастанию клеток. Два бита на запись, исход для ходящего: 0 ничья, 1 выигрыш, 2 проигрыш, 3 нет позиции
const PLACE = new Uint8Array(13);  // порядок фигуры в имени
'KkPNBRQpnbrq'.split('').forEach((c, i) => { PLACE[CODE[c.charCodeAt(0)]] = i; });
const weight = p => p === 6 || p === 12 ? 0 : 8 ** (PLACE[p] - 2);  // по три бита на число фигур каждого вида
const WEIGHT = Float64Array.from({ length: 13 }, (_, p) => p ? weight(p) : 0);
let tables = [], table_by = new Map();
function use_tables(list) {
  tables = list;
  table_by = new Map(list.map((t, i) => [[...t.name].reduce((a, c) => a + WEIGHT[CODE[c.charCodeAt(0)]], 0), i]));
  if (table_by.size !== list.length) throw new Bad('один набор таблиц дважды');
}
const mirrored = new Uint8Array(25), sorted = new Int32Array(8);
// Исход для ходящего (side) или -1, если таблицы нет
function outcome(b, side) {
  let n = 0, sum = 0, other = 0;
  for (let s = 0; s < 25; s++) {
    const p = b[s];
    if (!p) continue;
    if (++n > 6) return -1;
    sum += WEIGHT[p];
    other += WEIGHT[p > 6 ? p - 6 : p + 6];
  }
  let t = table_by.get(sum), from = b, white = side === 0;
  if (t === undefined) {
    t = table_by.get(other);
    if (t === undefined) { if (n < 6) throw new Bad('нет таблицы для ' + fen(b)); return -1; }
    for (let s = 0; s < 25; s++) { const p = b[s]; mirrored[20 - 5 * (s / 5 | 0) + s % 5] = p ? (p > 6 ? p - 6 : p + 6) : 0; }
    from = mirrored; white = !white;
  }
  let k = 0;
  for (let s = 0; s < 25; s++) {
    const p = from[s];
    if (!p) continue;
    const v = PLACE[p] * 32 + s;
    let i = k++;
    for (; i && sorted[i - 1] > v; i--) sorted[i] = sorted[i - 1];
    sorted[i] = v;
  }
  let index = white ? 1 : 0;
  for (let i = 0; i < k; i++) index = index * 25 + (sorted[i] & 31);
  return tables[t].data[index >> 2] >> (index & 3) * 2 & 3;
}

const DRAW = 0, WIN = 1, LOSS = 2;
const moves_at = Array.from({ length: 4 }, () => new Int32Array(256));
// Записи таблицы t с данной стороной и клетками обоих королей. Записи с одинаковыми фигурами не по порядку никогда не спрашиваются
function check_block(t, side, a, c) {
  const pieces = [...t.name].map(x => CODE[x.charCodeAt(0)]), b = new Uint8Array(25), out = moves_at[0];
  if (a === c) return 0;
  b[a] = 6; b[c] = 12;
  let count = 0;
  const test = index => {
    if (checked(b, 6 - side)) return;  // нет такой позиции: под шахом сторона, которая только что ходила
    count++;
    const n = legal(b, side, out);
    let wins = false, all = true;
    for (let i = 0; i < n; i++) {
      const m = out[i], from = m & 31, to = m >> 5 & 31, old = b[from], was = b[to];
      b[from] = 0; b[to] = m >> 10;
      const v = outcome(b, 6 - side);
      b[from] = old; b[to] = was;
      if (v < 0 || v === 3) throw new Bad(`таблица ${t.name}: после хода ${move_text(b, m)} из ${fen(b)} нет записи`);
      if (v === LOSS) { wins = true; break; }
      if (v !== WIN) all = false;
    }
    const want = n === 0 ? (checked(b, side) ? LOSS : DRAW) : wins ? WIN : all ? LOSS : DRAW;
    if ((t.data[index >> 2] >> (index & 3) * 2 & 3) !== want) throw new Bad(`таблица ${t.name}: неверный исход ${fen(b)} ${side ? 'b' : 'w'}`);
  };
  const place = (k, index) => {
    if (k === pieces.length) return test(index);
    const p = pieces[k], pawn = p === 1 || p === 7;
    for (let s = k > 2 && pieces[k - 1] === p ? index % 25 + 1 : pawn ? 5 : 0; s < (pawn ? 20 : 25); s++) {
      if (b[s]) continue;
      b[s] = p;
      place(k + 1, index * 25 + s);
      b[s] = 0;
    }
  };
  place(2, ((side ? 0 : 1) * 25 + a) * 25 + c);
  return count;
}

// ---------- позиции файла ----------
// Точный ключ: 13 клеток в одном числе и 12 в другом, система счисления 13 (меньше 2^53). Пустое место = 0, поэтому low хранится с +1
let high, low, mask;
let key_high = 0, key_low = 0;
function make_key(b) {
  let h = 0, l = 0;
  for (let s = 0; s < 13; s++) h = h * 13 + b[s];
  for (let s = 13; s < 25; s++) l = l * 13 + b[s];
  key_high = h; key_low = l + 1;
}
function slot() {  // место ключа или первое свободное
  let x = Math.imul((key_high % 4294967296) ^ 0x9E3779B9, 0x85EBCA6B) ^ Math.imul(key_high / 4294967296 | 0, 0xC2B2AE35);
  x = Math.imul(x ^ x >>> 15, 0x2545F491) ^ (key_low % 4294967296);
  x = Math.imul(x ^ x >>> 13, 0x5BD1E995) ^ Math.imul(key_low / 4294967296 | 0, 0x27D4EB2F);
  x = Math.imul(x ^ x >>> 16, 0x9E3779B1);
  for (let i = (x ^ x >>> 15) & mask; ; i = i + 1 & mask) if (low[i] === 0 || (low[i] === key_low && high[i] === key_high)) return i;
}
function reliable(b) {
  const v = outcome(b, 0);
  if (v >= 0) return v === DRAW || v === WIN;
  make_key(b);
  return low[slot()] !== 0;
}
function check_replies(b, where) {
  const out = moves_at[2], n = legal(b, 6, out);
  for (let i = 0; i < n; i++) {
    const m = out[i], from = m & 31, to = m >> 5 & 31, old = b[from], was = b[to];
    b[from] = 0; b[to] = m >> 10;
    const ok = reliable(b);
    b[from] = old; b[to] = was;
    if (!ok) throw new Bad(`${where()}: нет надёжного ответа на ${move_text(b, m)}`);
  }
}
const row = new Uint8Array(25);
// Строка buf[at...]; возвращает место начала следующей. seen — только занести позицию
function read_line(buf, at, seen) {
  const from = at, where = () => buf.toString('latin1', from, buf.indexOf(10, from));
  at = parse(buf, at, row);
  let end = at;
  while (buf[end] > 32) end++;
  need(buf[end] === 32 && buf[end + 1] === 48 && buf[end + 2] === 10, () => 'неверная строка: ' + where());
  if (seen) { seen(row); return end + 3; }
  need(!checked(row, 6), () => where() + ': под шахом чёрные при ходе белых');
  const out = moves_at[1], n = legal(row, 0, out);
  if (end === at + 1 && buf[at] === 45) { need(n === 0 && !checked(row, 0), () => where() + ': это не пат'); return end + 3; }
  const x = buf[at] - 97, y = buf[at + 1] - 49, u = buf[at + 2] - 97, v = buf[at + 3] - 49, size = end - at;
  need((size === 4 || size === 5) && on(x, y) && on(u, v), () => where() + ': неверная запись хода');
  const a = y * 5 + x, to = v * 5 + u;
  let piece = row[a];
  if (size === 5) { const k = 'nbrq'.indexOf(String.fromCharCode(buf[at + 4])); need(k >= 0 && piece === 1, () => where() + ': неверное превращение'); piece = k + 2; }
  const m = a | to << 5 | piece << 10;
  let found = false;
  for (let i = 0; i < n; i++) if (out[i] === m) found = true;
  need(found, () => where() + ': невозможный ход');
  row[a] = 0; row[to] = piece;
  check_replies(row, where);
  return end + 3;
}
// Строки, которые начинаются в куске [begin, begin + size); first - начало первой строки с позицией
const TAIL = 256, CHUNK = 1 << 23;
function each_line(fd, first, begin, size, total, buf, line) {
  const base = begin > first ? begin - 1 : begin;  // байт перед куском покажет, начинается ли строка ровно на границе
  const want = Math.min(begin + size + TAIL, total) - base;
  for (let got = 0; got < want;) {
    const n = fs.readSync(fd, buf, got, want - got, base + got);
    if (n <= 0) throw new Bad('файл не читается');
    got += n;
  }
  buf.fill(0, want);
  let at = 0, count = 0;
  if (begin > first) { at = buf.indexOf(10) + 1; if (at === 0 || at > TAIL) throw new Bad('слишком длинная строка'); }
  for (const stop = Math.min(begin + size, total) - base; at < stop; count++) at = line(buf, at);
  return count;
}

// ---------- запуск ----------
function report(e) {
  if (!(e instanceof Bad)) console.log(e);
  console.log('ОТКЛОНЕНО: ' + e.message);
  process.exit(1);
}

if (!isMainThread) {
  // Рабочий поток: берёт куски файла, затем блоки таблиц, пока они есть
  const { path, first, total, chunks, blocks, share, shared } = workerData;
  ({ high, low, mask } = shared);
  use_tables(shared.tables);
  const fd = fs.openSync(path), buf = Buffer.alloc(CHUNK + 2 * TAIL), next = shared.next;
  const run = (which, jobs, job) => { let n = 0; for (let i; (i = Atomics.add(next, which, 1)) < jobs;) n += job(i); return n; };
  try {
    const lines = run(0, chunks, i => each_line(fd, first, first + i * CHUNK, CHUNK, total, buf, (b, at) => read_line(b, at, null)));
    parentPort.postMessage({ lines });
    const records = run(1, blocks, i => {
      if (share < 1 && (Math.imul(i + 1, 0x9E3779B1) >>> 0) / 4294967296 >= share) return 0;
      const pair = i % 1250;
      return check_block(tables[i / 1250 | 0], pair >= 625 ? 6 : 0, (pair % 625) / 25 | 0, pair % 25);
    });
    parentPort.postMessage({ records });
  } catch (e) { parentPort.postMessage({ bad: e.message, other: e instanceof Bad ? '' : String(e.stack) }); }
} else if (process.argv[2] === 'moves') {
  const b = new Uint8Array(25), out = new Int32Array(256);
  for (const l of fs.readFileSync(0, 'latin1').split('\n').filter(Boolean)) {
    const side = l.endsWith(' b') ? 6 : 0;
    parse(Buffer.from(l), 0, b);
    const n = legal(b, side, out);
    console.log([...out.subarray(0, n)].map(m => move_text(b, m)).sort().join(' ') + (checked(b, side) ? ' +' : ''));
  }
} else {
  const [path, share_text = '1', threads_text = '6'] = process.argv.slice(2), share = Number(share_text), threads = Number(threads_text);
  if (!path || !(share >= 0 && share <= 1) || !(threads >= 1)) { console.log('node check2.mjs файл.strategy [доля таблиц] [потоков]'); process.exit(2); }
  const t0 = Date.now(), say = text => console.log(`[${String(Math.round((Date.now() - t0) / 1000)).padStart(5)} с] ${text}`);
  try {
    const fd = fs.openSync(path), total = fs.fstatSync(fd).size, head = Buffer.alloc(1 << 16);
    fs.readSync(fd, head, 0, head.length, 0);
    let first = 0;
    const header = [0, 1, 2, 3].map(() => { const end = head.indexOf(10, first), l = head.toString('latin1', first, end); need(end > 0, () => 'нет заголовка'); first = end + 1; return l; });
    need(header[0] === 'board 5 5' && header[1] === 'claim white holds', () => 'ожидалось: board 5 5 / claim white holds');
    const [word, five, ...named] = header[2].split(' ');
    need(word === 'tables' && five === '5', () => 'ожидалось: tables 5 [наборы из 6 фигур]');
    const [begin_word, start_fen, turn, extra] = header[3].split(' ');
    need(begin_word === 'start' && (turn === 'w' || turn === 'b') && extra === undefined, () => 'ожидалось: start позиция w|b');

    // Все таблицы до 5 фигур и названные в файле из 6
    const load = (folder, name) => {
      need(/^Kk[PNBRQ]*[pnbrq]*$/.test(name) && [...name].every((c, i) => i < 3 || PLACE[CODE[c.charCodeAt(0)]] >= PLACE[CODE[name.charCodeAt(i - 1)]]), () => 'неверное имя таблицы ' + name);
      const size = Math.ceil(2 * 25 ** name.length / 4), data = new Uint8Array(new SharedArrayBuffer(size)), f = fs.openSync(`${folder}/${name}`);
      need(fs.fstatSync(f).size === size, () => 'неверный размер таблицы ' + name);
      for (let got = 0; got < size;) { const n = fs.readSync(f, data, got, Math.min(size - got, 1 << 26), got); need(n > 0, () => 'таблица не читается'); got += n; }
      fs.closeSync(f);
      return { name, data };
    };
    const small = fs.readdirSync('tables');
    need(small.every(n => n.length <= 5) && named.every(n => n.length === 6), () => 'неверный набор таблиц');
    use_tables([...small.map(n => load('tables', n)), ...named.map(n => load('tables6', n))]);
    say(`таблиц ${tables.length}, из них на 6 фигур ${named.length}`);

    // Первый проход: занести все позиции
    const slots = 2 ** Math.ceil(Math.log2(Math.max(1024, (total - first) / 24 * 1.6)));
    high = new Float64Array(new SharedArrayBuffer(slots * 8)); low = new Float64Array(new SharedArrayBuffer(slots * 8)); mask = slots - 1;
    const chunks = Math.ceil((total - first) / CHUNK), buf = Buffer.alloc(CHUNK + 2 * TAIL);
    let written = 0;
    const seen = b => {
      make_key(b);
      const i = slot();
      need(low[i] === 0, () => 'позиция записана дважды: ' + fen(b));
      high[i] = key_high; low[i] = key_low;
      need(++written < slots * 0.9, () => 'мало места для позиций');
    };
    for (let i = 0; i < chunks; i++) each_line(fd, first, first + i * CHUNK, CHUNK, total, buf, (b, at) => read_line(b, at, seen));
    say(`позиций в файле ${written}, все разные`);

    // Начало
    const start = new Uint8Array(25);
    parse(Buffer.from(start_fen + ' '), 0, start);
    need(!checked(start, turn === 'w' ? 6 : 0), () => 'в начале под шахом не ходящая сторона');
    if (turn === 'w') need(reliable(start), () => 'начальная позиция не надёжна'); else check_replies(start, () => 'начало');

    // Второй проход и таблицы
    const blocks = share ? tables.length * 1250 : 0, sum = { lines: 0, records: 0 }, left = { lines: threads, records: threads };
    const shared = { high, low, mask, tables, next: new Int32Array(new SharedArrayBuffer(8)) };
    for (let k = 0; k < threads; k++) {
      const w = new Worker(new URL(import.meta.url), { workerData: { path, first, total, chunks, blocks, share, shared } });
      w.on('error', report);
      w.on('message', m => {
        if (m.bad !== undefined) { if (m.other) console.log(m.other); report(new Bad(m.bad)); }
        const key = 'lines' in m ? 'lines' : 'records';
        sum[key] += m[key];
        if (--left[key]) return;
        if (key === 'lines') {
          if (sum.lines !== written) report(new Bad(`проверено строк ${sum.lines}, а позиций ${written}`));
          say(`все строки верны: ${sum.lines}`);
        } else {
          say(`записи таблиц верны: ${sum.records}${share < 1 ? `, это случайная доля ${share}` : ', проверены все'}`);
          console.log(`ПРИНЯТО: белые не проигрывают из позиции ${start_fen} ${turn}${share < 1 ? ' (таблицы проверены не все)' : ''}`);
        }
      });
    }
  } catch (e) { report(e); }
}
