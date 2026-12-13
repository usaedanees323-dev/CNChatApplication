#!/bin/bash
# Runs the reliable-layer test with 0%, 10%, 20% and 30% fake loss (both sides lose packets,
# so data AND ACKs get lost). Every run must print PASS.
cd "$(dirname "$0")/../.." || exit 1
make -s tests || exit 1
COUNT=${1:-1000}
PLEN=${2:-1000}
fail=0
for loss in 0 0.1 0.2 0.3; do
  ./bin/test_reliable recv 2 7102 $loss $COUNT > logs_recv.tmp &
  RP=$!
  ./bin/test_reliable send 1 7101 2 7102 $loss $COUNT $PLEN > logs_send.tmp
  wait $RP
  echo "== loss=$loss =="; cat logs_send.tmp logs_recv.tmp
  grep -q PASS logs_recv.tmp || fail=1
done
rm -f logs_recv.tmp logs_send.tmp
[ $fail = 0 ] && echo "ALL PASS" || { echo "SOME FAILED"; exit 1; }
