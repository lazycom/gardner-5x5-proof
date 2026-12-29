#!/bin/sh
# Runs all tests (80 minutes on 2 cores). Needs the tables, testlibs (python-chess 1.11.2) and a compiler, see README.md.
cd "$(dirname "$0")"
bad=0
run() { echo "== $(date -u +%H:%M:%S) $*"; "$@" > runs/test.log 2>&1; c=$?; tail -2 runs/test.log; [ $c = 0 ] || { echo "FAILED, exit code $c"; bad=1; }; }
for p in verify5_english perft perft_verify5 probe check_tables solve; do ./build.sh $p || exit 1; done
# a small test strategy found without the 6-piece tables, otherwise test_verify5.py takes hours
mkdir -p runs/box; ln -sfn ../../tables runs/box/tables
(cd runs/box && EXPORT=../task1.strategy ../../bin/solve 1rk2/ppp2/5/PPP2/1RK2 w) | tail -1
# two small reference proofs for test.py
[ -s krk8.proof ] || python3 make.py 8 8 8/8/8/8/8/2k5/1R6/K7 w krk8.proof > /dev/null
[ -s kpk_b.proof.black ] || python3 make.py 5 5 k4/5/P4/K4/5 w kpk_b.proof > /dev/null
for t in compare_english.py count_small.py test.py test_cpp.py test_tables.py test_check_tables.py test_check2.py; do run python3 $t; done
run python3 test_verify5.py runs/task1.strategy
[ $bad = 0 ] && echo "ALL TESTS PASSED"
exit $bad
