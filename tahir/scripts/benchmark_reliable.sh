#!/bin/bash
# Measures the reliable layer (M2) on its own: how long does it take to send 1000 packets of
# 1000 bytes (about 1 MB) when the network loses 0, 5, 10, 20 and 30 % of the packets?
# Both sides throw away that percentage of what they receive, so data AND ACKs get lost.
#   ./tahir/scripts/benchmark_reliable.sh [trials]       (default 3 trials per loss rate, takes ~2 minutes)
# Writes tahir/results/reliable_vs_loss.csv:  loss_percent, trial, time_s, retransmissions, packets_sent
cd "$(dirname "$0")/../.." || exit 1
make -s tests || exit 1
TRIALS=${1:-3}
COUNT=1000
PLEN=1000
mkdir -p tahir/results/tmp
OUT=tahir/results/reliable_vs_loss.csv
echo "loss_percent,trial,time_s,retransmissions,packets_sent" > "$OUT"

for loss in 0 0.05 0.1 0.2 0.3; do
  for t in $(seq 1 "$TRIALS"); do
    ./bin/test_reliable recv 2 7202 "$loss" "$COUNT" > tahir/results/tmp/recv.txt &
    RP=$!
    ./bin/test_reliable send 1 7201 2 7202 "$loss" "$COUNT" "$PLEN" > tahir/results/tmp/send.txt
    wait $RP
    grep -q PASS tahir/results/tmp/recv.txt || echo "WARNING: transfer failed at loss $loss (trial $t)"
    secs=$(sed -n 's/.* time=\([0-9.e-]*\)s.*/\1/p' tahir/results/tmp/send.txt)
    retx=$(sed -n 's/.*retransmissions=\([0-9]*\).*/\1/p' tahir/results/tmp/send.txt)
    sent=$(sed -n 's/.*packets_sent=\([0-9]*\).*/\1/p' tahir/results/tmp/send.txt)
    pct=$(awk "BEGIN{print $loss*100}")
    echo "$pct,$t,$secs,$retx,$sent" | tee -a "$OUT"
  done
done
rm -rf tahir/results/tmp
echo "saved $OUT"
