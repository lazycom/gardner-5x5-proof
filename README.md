# Gardner's 5×5 minichess is a draw: a complete, machine-checkable proof

Author: Lazycom. License: [MIT](LICENSE).
Contact: lazycomchess@gmail.com, or open an [issue](https://github.com/lazycom/gardner-5x5-proof/issues).

From the starting position of Gardner's minichess, neither side can force a win.
This repository contains two explicit strategies, one for each side, and two separate programs that check them move by move.
The two programs share no code, but both were written by the same AI assistant (see [Limitations](#limitations)).
You do not have to trust the search that found the strategies.

**The idea in three sentences.** We give White a complete set of answers (a list, plus tables for positions with few pieces) with which White is never checkmated, so Black cannot force a win.
We give Black such a set too, so White cannot force a win either. When neither side can force a win, the game is called a draw.

```
r n b q k
p p p p p
. . . . .        White moves first
P P P P P
R N B Q K
```

**Rules.** Ordinary chess on a 5×5 board, without the double pawn step, en passant and castling.
A pawn promotes to a queen, rook, bishop or knight. Stalemate is a draw.
These are the rules used by Mhalla and Prost (see below). Some people play this board with the double step or castling; this proof says nothing about that.

**Repetition and the 50-move rule do not matter.** The proof shows that each side can play so that it is *never* checkmated,
however long the game lasts. A game that goes on for ever has no winner, so it counts as a draw.
Any rule that ends such a game early as a draw leaves the result unchanged.

This is a *weak* solution: it settles the starting position, not every position on the board.

## What is new and what is not

- The result itself is not new. Mhalla and Prost published a proof of the draw in 2013 ([arXiv:1307.7118](https://arxiv.org/abs/1307.7118)).
  Many of its end positions rest on forced mates reported by an engine without the lines, or on a judgement that the position is clearly drawn,
  and some replies are left out as unreasonable.
- One of those lines contains a losing move: 1.b4 cxb4 2.cxb4 d4 3.e4 f4 4.Bxf4 exf4 5.Qd2 Be5 6.Ke2, and Black wins. This was found by
  [B. Cowgill](https://github.com/bocowgill/gardner-defense-correction) in December 2026; the evidence is in that repository, not in this one.
  The strategy here leaves that line earlier, with 3.f4. (Moves in this paragraph use the paper's coordinates, files b–f and ranks 2–6.
  Our files use a–e and 1–5, so take one off the file and one off the rank: the paper's f3–f4 is `e2e3` here.)
- What this repository adds is a proof in which every step can be checked by a program: every reply of the opponent leads to another listed position or to a checked table.
  We searched for another complete, checkable proof and did not find one (29 December 2026), but the search was not exhaustive.
- Related work on a larger board: R. Sayle, "Los Alamos chess game 2 (after P-K3) is solved; black wins in 21 moves",
  ICGA Journal, 2024 ([doi:10.3233/icg-240247](https://doi.org/10.3233/icg-240247)). It concerns one opening of 6×6 chess without bishops.

## The proof

| File | Claim | Lines |
|---|---|---|
| `white_holds.strategy` | White, moving first, is never checkmated | 3,579,994 |
| `black_holds.strategy` | Black is never checkmated, whatever White's first move | 35,869,732 |

**How to read a line.** A strategy file is plain text, and each line says "in this position, play this move". For example, from the first file:

```
r1bqk/ppppp/n4/1PPPP/RNBQK b2a3 0
```

The position is written row by row from the top (rank 5) to the bottom (rank 1), rows separated by `/`. Capital letters are White's pieces,
small letters are Black's (K king, Q queen, R rook, B bishop, N knight, P pawn), and a digit is that many empty squares.
Here White has played a2–a3 and the black knight has captured on a3. The move `b2a3` answers: the pawn goes from b2 to a3 and takes the knight.
Squares are a1–e5. In every listed position the defending side is to move. A promotion adds a letter (`d4d5q`: the pawn becomes a queen).
In place of a move, `-` means stalemate. The final `0` is a fixed field with no meaning here.

The first four lines are a header: the board size; who is defended (both files say `white`; in the second one this is the real Black, see below); `tables 5` followed by the names of the 6-piece tables that are used;
the starting position and who moves first (`w` or `b`). A table (explained below) is named after its pieces: both kings,
then White's pieces in capitals, then Black's in small letters, each in the order P N B R Q. `KkBRnr` is king, bishop and rook against king, knight and rook.

**The second file is stored with colours swapped and the board turned upside down** (rank 1 becomes rank 5, and so on; files stay the same).
This way the defending side is always written as White, with pawns moving up the board, and the file starts with Black to move.
To get the real position, write the rows in the opposite order and exchange capital and small letters; in a move, rank 1 becomes 5, 2 becomes 4, and so on.
The rules are the same for both colours, so every legal move stays legal, and the starting position turns into itself.
The "Black" who moves first in this file is therefore the real White, and the "White" who is defended is the real Black. For example, its first line after the header is

```
r1bqk/ppppp/n4/PPPPP/RNBQK b2a3 0
```

In the real game this is 1.Nb1–a3, and Black answers with the pawn from b4, taking on a3.

**Endgame tables.** An endgame table lists every possible position with certain pieces and gives the result of each:
does the side to move win, lose or draw? Positions with at most 5 pieces, kings included, are looked up in tables instead of the file.
Two sets of pieces that differ only by swapping the colours share one table (king against king and queen is looked up in `KkQ` with colours
swapped and the board turned over). That leaves 146 tables. For 27 sets of 6 pieces there are tables too; other positions with 6 or more pieces are looked up in the file.
In total the tables cover 2,789,000,629 positions. The files take 3.8 GB, because they also have slots for impossible positions
(two pieces on one square, for example). The tables are not distributed; you build them in the steps below.

**Why this is enough.** Call a position with the defender to move *safe* if its table does not say "loss" or, when there is no table for it,
if it is listed in the file. The checkers verify three things.

1. **Every line of the file.** The listed move is legal, and *every* reply leads to a safe position.
   (If the line says stalemate, the position really is stalemate, and the game is over.)
2. **Every position in the tables.** They recompute its result from all legal moves by this rule, always from the point of view of the side to move:
   - checkmated: loss; stalemate: draw;
   - some move leads to a position that is a loss for the opponent: win;
   - every move leads to a position that is a win for the opponent: loss;
   - anything else: draw.

   A small example with a white king, a black king and a black queen. These are four examples of what the rule gives; the checkers do this for every position in the tables:

   | Position | To move | Why | Result |
   |---|---|---|---|
   | `5/5/2k2/1q3/K4`: king a1, queen b2, black king c3 | White | in check; the queen is protected, a2 and b1 are attacked: checkmate | loss |
   | `1q3/5/2k2/5/K4`: the same, but the queen is still on b5 | Black | the move b5–b2 leads to the position above, a loss for the opponent | win |
   | `4k/5/5/1K3/5`: only the kings are left | Black | nobody can ever win: every move leads to a draw | draw |
   | `4k/5/5/1q3/K4`: queen b2, but the black king is far away on e5 | White | the only move takes the queen and leads to the position above, a draw | draw |

3. **The start.** The starting position is safe or, if the opponent moves first, every first move leads to a safe position.

From this it follows that **from a safe position the defender can always reach a safe position again**:

- *Safe because it is in the file.* That is point 1. It is not checkmate either: the line gives a legal move, or it is a checked stalemate.
- *Safe because of a table.* The entry is not "loss". So the defender is not checkmated. If it is stalemate, the game is over and drawn.
  Otherwise some move leads to a position that is *not* a win for the opponent, because if every move led to a win for the opponent, the entry would be "loss".
  The defender plays that move. Now no reply can lead to a "loss" for the defender, because then the opponent's entry would be "win".
  So after every reply the position is safe. (If there is no reply, the opponent is checkmated or stalemated, which is fine too.)
  In short: *my position is "not loss" → I move → yours is "not win" → you make any move → mine is "not loss" again.*
  All these positions have tables: a move never adds a piece, and if a capture or promotion led to a set without a table, the checkers would reject the proof.

So the first position in which the defender has to move is safe (point 3), and then every later one is safe too. A safe position is never a checkmate. So the defender is never checkmated.

Is this going round in circles? No. We never say "this position is good because a later one is good because this one is good".
We say: the defender is not checkmated now, and can move so that the same is true next time. That covers turn 1, turn 2, turn 3 and so on without end.
Positions may repeat; it does no harm. (Entries that only agree with one another would *not* be enough to prove that somebody *wins*. We do not claim that.)

## Checking it yourself

You need Linux, Python 3, Node.js, `xz`, about 8 GB of free disk space and 8 GB of memory. No system-wide installation is required.
The programs use up to 6.1 GB of memory at their peak, so with 8 GB close other large programs first.
Tested on Ubuntu 22.04 with Python 3.10 and Node.js 24. The table builder uses Linux system calls; other systems are untested.

**On Windows,** use WSL 2 (Linux inside Windows) and keep the project in the Linux home folder, not under `/mnt/c`:
Windows does not distinguish capital and small letters in file names, so 20 pairs of tables, such as `KkRr` and `KkRR`, would overwrite each other.
Make sure WSL may use enough memory (see above). We have not tested this setup yet.

The two proofs are too large for the repository itself. They are attached to [release v1.0](https://github.com/lazycom/gardner-5x5-proof/releases/tag/v1.0):
[`white_holds.strategy.xz`](https://github.com/lazycom/gardner-5x5-proof/releases/download/v1.0/white_holds.strategy.xz) (17 MB) and
[`black_holds.strategy.xz`](https://github.com/lazycom/gardner-5x5-proof/releases/download/v1.0/black_holds.strategy.xz) (163 MB).
The commands below download them; `reproduce.sh` compares the unpacked and the packed files with our checksums.

```sh
git clone https://github.com/lazycom/gardner-5x5-proof && cd gardner-5x5-proof
for f in white_holds black_holds; do
  curl -fL --create-dirs -o proofs/$f.strategy.xz https://github.com/lazycom/gardner-5x5-proof/releases/download/v1.0/$f.strategy.xz
done
python3 -m pip install --target tools ziglang==0.17.1    # C++ compiler; or set CXX to your own C++20 compiler
THREADS6=2 ./reproduce.sh
```

`THREADS6` is the number of threads for the 6-piece tables; each needs about 1.7 GB of memory.
The script names only 15 sets of 6 pieces, with the kings in front of each colour (`KBRknr` is the table `KkBRnr`); the builder adds the other 12, to which their pawns can promote.

`reproduce.sh` builds the tables, compares their checksums, unpacks the proofs and runs both checkers on both files.
Timing on our 8-core server, using 6 cores while other jobs were running:

| Step | Time |
|---|---|
| tables up to 5 pieces | 1.5 min |
| 27 table sets with 6 pieces (`THREADS6=2`) | 30 min |
| checker 1, each proof | 24 min |
| checker 2, each proof | 13 min |

Together that is about 1 hour 45 minutes. Almost all of the checking time goes into the tables; checking the lines themselves takes about a minute.
Each of the four checks goes through all the tables again, so that none of them relies on another.

Exit code 0 means accepted, 1 means rejected. The checkers take the starting position from the file, so the last line matters too.
`reproduce.sh` compares it with the lines below and stops if anything differs; if you run a checker by hand, **compare it yourself**. By hand, from the project folder and after `reproduce.sh` has built the tables:

```sh
bin/verify5_english proofs/white_holds.strategy tables tables6
node check2_english.mjs proofs/white_holds.strategy
```

The same two commands work for `black_holds.strategy`. Expected last lines:

```
PROVEN: White does not lose from position rnbqk/ppppp/5/PPPPP/RNBQK w (lines: 3579994)
ACCEPTED: White does not lose from position rnbqk/ppppp/5/PPPPP/RNBQK w
PROVEN: White does not lose from position rnbqk/ppppp/5/PPPPP/RNBQK b (lines: 35869732)
ACCEPTED: White does not lose from position rnbqk/ppppp/5/PPPPP/RNBQK b
```

The first two lines are the first half: White moves first and does not lose. The last two are the second half. They also say "White", because in that file
the defender, really Black, is written as White; the `b` at the end means that the *other* side moves first.
A rejected file gives `REJECTED:` and the reason.

`verify5_english.cpp` and `check2_english.mjs` are the files to read. They were first written with Russian comments and messages;
those originals are included as `verify5.cpp` and `check2.mjs`. `python3 compare_english.py` shows that the code is the same and prints every message that was reworded.

## Why trust the checkers

- `verify5_english.cpp` (C++) and `check2_english.mjs` (JavaScript) contain no search. They share no code with each other or with the search, only the file formats.
- Their move generators are tested against a third, deliberately simple program, `verify.py`, which reproduces the position counts published by
  K. Kryukov for [3×3](https://kirill-kryukov.com/chess/3x3-chess/), [3×4](https://kirill-kryukov.com/chess/3x4-chess/) and
  [4×4](https://kirill-kryukov.com/chess/4x4-chess/) chess (positions with 3 and 4 pieces; the numbers for 3×3 are in
  [his forum thread](https://kirill-kryukov.com/chess/discussion-board/viewtopic.php?t=344); run `python3 count_small.py`, 20 seconds). `test.py` compares `verify.py` with the
  python-chess library, but only on random 8×8 positions, because that library does not know the 5×5 board.
- `test_verify5.py` and `test_check2.py` damage valid proofs and tables on purpose and check that both English checkers reject the damage.
  `test_mutants.py` plants bugs in `verify5_english.cpp` and checks that the tests notice. It is not part of `run_tests.sh`; see "Running the tests".

## Limitations

- All programs, including both checkers, were written by an AI assistant (Claude) under the direction of the human author.
  A shared misunderstanding of the rules is unlikely but cannot be excluded from inside the project. **Nobody outside the project has checked this yet; independent checks are very welcome.**
- The proof is not minimal. The search found 6,157,317 and 58,055,354 lines; `shrink.cpp` then kept only a part of them that still
  answers every reply (58% and 62% of the lines). It picks step by step whatever looks cheapest at the moment, so a smaller proof probably exists.
- The search is included for completeness. It ran in several sessions that reused earlier results, with several threads,
  so running it again will give a different (equally checkable) strategy.

## Files

| File | Role |
|---|---|
| `verify5_english.cpp`, `check2_english.mjs` | the two checkers |
| `verify5.cpp`, `check2.mjs`, `compare_english.py` | the same checkers with Russian text, and the program that compares them with the English ones |
| `verify.py`, `make.py` | simple reference checker and small proofs for tests |
| `tables.cpp`, `check_tables.cpp`, `tables.hpp`, `chess5.hpp` | building the tables, a separate check of them, the rules used by the search |
| `dfpn.cpp`, `solve.cpp` | the search and the storage it uses. The method is df-pn (depth-first proof-number search: always look where the least work seems to be left), guided by counting material |
| `shrink.cpp` | makes a finished proof shorter |
| `reproduce.sh`, `build.sh`, `run_tests.sh` | the whole check, building one program, all tests except the mutants |
| `test*.py`, `count_small.py`, `perft*.cpp`, `probe.cpp` | tests and their helper programs |
| `SHA256SUMS.proofs`, `SHA256SUMS.tables` | checksums: fingerprints that show whether a file is exactly the same as ours |

### Running the tests

Run `reproduce.sh` first: the tests need its tables and the compiler.

```sh
python3 -m pip install --target testlibs chess==1.11.2
./run_tests.sh    # 80 minutes on 2 cores
```

The tests use a small strategy that needs no 6-piece tables, so they do not damage-test those. `python3 test_verify5.py FILE` does this too
if FILE names 6-piece tables, but then it runs for hours.

`test_mutants.py` is separate because it is slow: 19 runs of about 12 minutes each on our busy 8-core server, about four hours in a row. Run it after `run_tests.sh`, which builds the programs and creates `runs/task1.strategy`.
The lines below create the second file it needs, `runs/test6.strategy`, which uses one 6-piece table:

```sh
mkdir -p runs/box6/tables6 && ln -sfn ../../tables runs/box6/tables && ln -sf ../../../tables6/KkBRbr runs/box6/tables6/
(cd runs/box6 && EXPORT=../test6.strategy ../../bin/solve 1r1k1/1p1b1/1P1PK/5/1RB2 w)
python3 test_mutants.py    # or with numbers, for example: python3 test_mutants.py 14
```
