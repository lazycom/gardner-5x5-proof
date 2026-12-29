// The second, independent checker for "White does not lose" proofs in 5x5 chess.
//
//   node check2_english.mjs file.strategy [share of tables, default 1] [threads, default 6]     exit code 0 = accepted, 1 = rejected
//
// Purpose: the result should not rest on the single program verify5. Another language, rules written anew and differently:
// moves along precomputed rays, check is looked for from the king outwards, positions are kept in a hash table with exact keys.
// Only the description of the file and table formats is shared with verify5. No code of the search or of verify5 is used.
//
// What is checked
// 1. Every line of the file: White's move is legal, and after ANY reply of Black the position is safe.
//    Safe = there is a table and it does not say loss or, if there is no table, the position is in the file.
// 2. Every table entry (or a random share of them): the result follows from the results after all moves.
// 3. The starting position is safe or, if Black starts, it is safe after each move of Black.
// So White always has a move and is never checkmated.
//
// To compare the rules: node check2_english.mjs moves < positions     (lines "FEN w|b" -> moves in alphabetical order)
import fs from 'node:fs';
import { Worker, isMainThread, workerData, parentPort } from 'node:worker_threads';

// ---------- rules ----------
// Square 0..24: a1 = 0, e1 = 4, a5 = 20. Pieces: 0 empty, white P N B R Q K = 1..6, black = 7..12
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

// Is square s attacked by the pieces of side foe (0 white, 6 black)
function hit(b, s, foe) {
  const knights = JUMP[s], around = NEAR[s];
  for (let i = 0; i < knights.length; i++) if (b[knights[i]] === foe + 2) return true;
  for (let i = 0; i < around.length; i++) if (b[around[i]] === foe + 6) return true;
  const row = foe ? s + 5 : s - 5, x = s % 5;  // a white pawn captures upwards, so it stands one rank below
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

// All legal moves of side `side` (0 white, 6 black) into out: from | to << 5 | piece after the move << 10. Returns their number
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
      if (ahead < 0 || ahead > 24) throw new Error('pawn on the first or last rank');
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
        if (part === 0 ? kind === 4 : kind === 3) continue;  // a rook does not move diagonally, a bishop does not move straight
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
// Parses a position from bytes buf[at...] up to a space into b; returns the place after the space
function parse(buf, at, b) {
  let x = 0, y = 4, white = 0, black = 0;
  const from = at, text = () => 'bad position ' + buf.toString('latin1', from, from + 40);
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

// ---------- tables ----------
// Name: K, k, white PNBRQ, black pnbrq. Index: side to move (1 = white), then the squares of the pieces in name order, in base 25,
// identical pieces in ascending order of squares. Two bits per entry, result for the side to move: 0 draw, 1 win, 2 loss, 3 no position
const PLACE = new Uint8Array(13);  // order of the piece in the name
'KkPNBRQpnbrq'.split('').forEach((c, i) => { PLACE[CODE[c.charCodeAt(0)]] = i; });
const weight = p => p === 6 || p === 12 ? 0 : 8 ** (PLACE[p] - 2);  // three bits for the number of pieces of each kind
const WEIGHT = Float64Array.from({ length: 13 }, (_, p) => p ? weight(p) : 0);
let tables = [], table_by = new Map();
function use_tables(list) {
  tables = list;
  table_by = new Map(list.map((t, i) => [[...t.name].reduce((a, c) => a + WEIGHT[CODE[c.charCodeAt(0)]], 0), i]));
  if (table_by.size !== list.length) throw new Bad('the same table set twice');
}
const mirrored = new Uint8Array(25), sorted = new Int32Array(8);
// Result for the side to move (side), or -1 if there is no table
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
    if (t === undefined) { if (n < 6) throw new Bad('no table for ' + fen(b)); return -1; }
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
// Entries of table t with the given side to move and squares of both kings. Entries with identical pieces out of order are never asked for
function check_block(t, side, a, c) {
  const pieces = [...t.name].map(x => CODE[x.charCodeAt(0)]), b = new Uint8Array(25), out = moves_at[0];
  if (a === c) return 0;
  b[a] = 6; b[c] = 12;
  let count = 0;
  const test = index => {
    if (checked(b, 6 - side)) return;  // no such position: the side that has just moved is in check
    count++;
    const n = legal(b, side, out);
    let wins = false, all = true;
    for (let i = 0; i < n; i++) {
      const m = out[i], from = m & 31, to = m >> 5 & 31, old = b[from], was = b[to];
      b[from] = 0; b[to] = m >> 10;
      const v = outcome(b, 6 - side);
      b[from] = old; b[to] = was;
      if (v < 0 || v === 3) throw new Bad(`table ${t.name}: after move ${move_text(b, m)} from ${fen(b)} there is no entry`);
      if (v === LOSS) { wins = true; break; }
      if (v !== WIN) all = false;
    }
    const want = n === 0 ? (checked(b, side) ? LOSS : DRAW) : wins ? WIN : all ? LOSS : DRAW;
    if ((t.data[index >> 2] >> (index & 3) * 2 & 3) !== want) throw new Bad(`table ${t.name}: wrong result ${fen(b)} ${side ? 'b' : 'w'}`);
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

// ---------- positions of the file ----------
// Exact key: 13 squares in one number and 12 in the other, base 13 (below 2^53). An empty slot = 0, so low is stored with +1
let high, low, mask;
let key_high = 0, key_low = 0;
function make_key(b) {
  let h = 0, l = 0;
  for (let s = 0; s < 13; s++) h = h * 13 + b[s];
  for (let s = 13; s < 25; s++) l = l * 13 + b[s];
  key_high = h; key_low = l + 1;
}
function slot() {  // the slot of the key, or the first free one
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
    if (!ok) throw new Bad(`${where()}: no safe answer to ${move_text(b, m)}`);
  }
}
const row = new Uint8Array(25);
// The line buf[at...]; returns where the next one starts. seen: only record the position
function read_line(buf, at, seen) {
  const from = at, where = () => buf.toString('latin1', from, buf.indexOf(10, from));
  at = parse(buf, at, row);
  let end = at;
  while (buf[end] > 32) end++;
  need(buf[end] === 32 && buf[end + 1] === 48 && buf[end + 2] === 10, () => 'bad line: ' + where());
  if (seen) { seen(row); return end + 3; }
  need(!checked(row, 6), () => where() + ': Black is in check with White to move');
  const out = moves_at[1], n = legal(row, 0, out);
  if (end === at + 1 && buf[at] === 45) { need(n === 0 && !checked(row, 0), () => where() + ': this is not stalemate'); return end + 3; }
  const x = buf[at] - 97, y = buf[at + 1] - 49, u = buf[at + 2] - 97, v = buf[at + 3] - 49, size = end - at;
  need((size === 4 || size === 5) && on(x, y) && on(u, v), () => where() + ': malformed move');
  const a = y * 5 + x, to = v * 5 + u;
  let piece = row[a];
  if (size === 5) { const k = 'nbrq'.indexOf(String.fromCharCode(buf[at + 4])); need(k >= 0 && piece === 1, () => where() + ': bad promotion'); piece = k + 2; }
  const m = a | to << 5 | piece << 10;
  let found = false;
  for (let i = 0; i < n; i++) if (out[i] === m) found = true;
  need(found, () => where() + ': illegal move');
  row[a] = 0; row[to] = piece;
  check_replies(row, where);
  return end + 3;
}
// Lines that start within the chunk [begin, begin + size); first = start of the first line with a position
const TAIL = 256, CHUNK = 1 << 23;
function each_line(fd, first, begin, size, total, buf, line) {
  const base = begin > first ? begin - 1 : begin;  // the byte before the chunk shows whether a line starts exactly at the boundary
  const want = Math.min(begin + size + TAIL, total) - base;
  for (let got = 0; got < want;) {
    const n = fs.readSync(fd, buf, got, want - got, base + got);
    if (n <= 0) throw new Bad('the file is unreadable');
    got += n;
  }
  buf.fill(0, want);
  let at = 0, count = 0;
  if (begin > first) { at = buf.indexOf(10) + 1; if (at === 0 || at > TAIL) throw new Bad('line too long'); }
  for (const stop = Math.min(begin + size, total) - base; at < stop; count++) at = line(buf, at);
  return count;
}

// ---------- main ----------
function report(e) {
  if (!(e instanceof Bad)) console.log(e);
  console.log('REJECTED: ' + e.message);
  process.exit(1);
}

if (!isMainThread) {
  // Worker thread: takes chunks of the file, then blocks of the tables, while there are any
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
  if (!path || !(share >= 0 && share <= 1) || !(threads >= 1)) { console.log('node check2_english.mjs file.strategy [share of tables] [threads]'); process.exit(2); }
  const t0 = Date.now(), say = text => console.log(`[${String(Math.round((Date.now() - t0) / 1000)).padStart(5)} s] ${text}`);
  try {
    const fd = fs.openSync(path), total = fs.fstatSync(fd).size, head = Buffer.alloc(1 << 16);
    fs.readSync(fd, head, 0, head.length, 0);
    let first = 0;
    const header = [0, 1, 2, 3].map(() => { const end = head.indexOf(10, first), l = head.toString('latin1', first, end); need(end > 0, () => 'no header'); first = end + 1; return l; });
    need(header[0] === 'board 5 5' && header[1] === 'claim white holds', () => 'expected: board 5 5 / claim white holds');
    const [word, five, ...named] = header[2].split(' ');
    need(word === 'tables' && five === '5', () => 'expected: tables 5 [sets of 6 pieces]');
    const [begin_word, start_fen, turn, extra] = header[3].split(' ');
    need(begin_word === 'start' && (turn === 'w' || turn === 'b') && extra === undefined, () => 'expected: start position w|b');

    // All tables of up to 5 pieces and the 6-piece ones named in the file
    const load = (folder, name) => {
      need(/^Kk[PNBRQ]*[pnbrq]*$/.test(name) && [...name].every((c, i) => i < 3 || PLACE[CODE[c.charCodeAt(0)]] >= PLACE[CODE[name.charCodeAt(i - 1)]]), () => 'bad table name ' + name);
      const size = Math.ceil(2 * 25 ** name.length / 4), data = new Uint8Array(new SharedArrayBuffer(size)), f = fs.openSync(`${folder}/${name}`);
      need(fs.fstatSync(f).size === size, () => 'wrong size of table ' + name);
      for (let got = 0; got < size;) { const n = fs.readSync(f, data, got, Math.min(size - got, 1 << 26), got); need(n > 0, () => 'a table is unreadable'); got += n; }
      fs.closeSync(f);
      return { name, data };
    };
    const small = fs.readdirSync('tables');
    need(small.every(n => n.length <= 5) && named.every(n => n.length === 6), () => 'bad collection of tables');
    use_tables([...small.map(n => load('tables', n)), ...named.map(n => load('tables6', n))]);
    say(`tables ${tables.length}, of them with 6 pieces ${named.length}`);

    // First pass: record all positions
    const slots = 2 ** Math.ceil(Math.log2(Math.max(1024, (total - first) / 24 * 1.6)));
    high = new Float64Array(new SharedArrayBuffer(slots * 8)); low = new Float64Array(new SharedArrayBuffer(slots * 8)); mask = slots - 1;
    const chunks = Math.ceil((total - first) / CHUNK), buf = Buffer.alloc(CHUNK + 2 * TAIL);
    let written = 0;
    const seen = b => {
      make_key(b);
      const i = slot();
      need(low[i] === 0, () => 'position listed twice: ' + fen(b));
      high[i] = key_high; low[i] = key_low;
      need(++written < slots * 0.9, () => 'not enough room for positions');
    };
    for (let i = 0; i < chunks; i++) each_line(fd, first, first + i * CHUNK, CHUNK, total, buf, (b, at) => read_line(b, at, seen));
    say(`positions in the file ${written}, all different`);

    // Start
    const start = new Uint8Array(25);
    parse(Buffer.from(start_fen + ' '), 0, start);
    need(!checked(start, turn === 'w' ? 6 : 0), () => 'in the starting position the side not to move is in check');
    if (turn === 'w') need(reliable(start), () => 'the starting position is not safe'); else check_replies(start, () => 'start');

    // Second pass and the tables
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
          if (sum.lines !== written) report(new Bad(`lines checked ${sum.lines}, but positions ${written}`));
          say(`all lines are correct: ${sum.lines}`);
        } else {
          say(`table entries are correct: ${sum.records}${share < 1 ? `, a random share of ${share}` : ', all checked'}`);
          console.log(`ACCEPTED: White does not lose from position ${start_fen} ${turn}${share < 1 ? ' (not all table entries were checked)' : ''}`);
        }
      });
    }
  } catch (e) { report(e); }
}
