#!/bin/sh
# Rebuilds the endgame tables, unpacks both proofs and runs both checkers on them.
# Every step must succeed; the script stops at the first failure. THREADS6 = threads for 6-piece tables (about 1.7 GB of memory each).
set -e
cd "$(dirname "$0")"
step() { echo "== $(date -u +%H:%M:%S) $*"; }
# accepted "last line that must be printed" command...: another verdict, another starting position or a crash is a failure
accepted() {
  want=$1; shift
  "$@" | tee proofs/last.log
  [ "$(tail -n 1 proofs/last.log)" = "$want" ] || { echo "FAILED, expected: $want"; exit 1; }
}
START=rnbqk/ppppp/5/PPPPP/RNBQK
step build
for p in tables verify5_english; do ./build.sh $p; done
step "tables up to 5 pieces"
bin/tables
step "27 table sets with 6 pieces"
bin/tables KBRknr KNRknr KBRQkn KBRknn KBRkpn KRkbrq KBRkpr KQkbrq KBQknq KRkpbr KNRkpr KNkpbr KRQknq KRQknr KBQknr
step "table checksums"
sha256sum --quiet -c SHA256SUMS.tables
step "unpack the proofs"
mkdir -p proofs
for f in white_holds black_holds; do [ -s proofs/$f.strategy ] || xz -dk proofs/$f.strategy.xz; done
sha256sum -c SHA256SUMS.proofs
# w: White moves first. b: the second file, where the defender (really Black) is written as White, so the other side moves first.
for x in "white_holds w 3579994" "black_holds b 35869732"; do
  set -- $x
  step "checker 1 (C++): $1"
  accepted "PROVEN: White does not lose from position $START $2 (lines: $3)" bin/verify5_english proofs/$1.strategy tables tables6
  step "checker 2 (Node.js): $1"
  accepted "ACCEPTED: White does not lose from position $START $2" node check2_english.mjs proofs/$1.strategy
done
step "ALL ACCEPTED"
