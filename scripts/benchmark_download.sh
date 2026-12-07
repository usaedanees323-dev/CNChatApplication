#!/bin/bash
# Measures the whole system: a file is shared by peer 1 and downloaded by the last peer.
# Needs the file modules (M5, M6) to be merged, because it uses /share and /download.
#   ./scripts/benchmark_download.sh [trials]       (default 3 trials, takes several minutes)
# Writes three files in results/:
#   download_vs_loss.csv     download time against packet loss        (4 peers)
#   download_vs_sources.csv  download time using 1, 2 and 3 sources   (no loss)
#   download_crash.csv       download with and without a source peer being killed halfway
# Settings you can change:  FILE=big.bin  SHARE_WAIT=6  TIMEOUT=180  LOSSES="0 0.05 0.1 0.2"
#                           KILL_AFTER=0.5  CRASH_LOSS=0.1
cd "$(dirname "$0")/.." || exit 1
[ -x ./peer ] || make || exit 1
./scripts/make_test_files.sh > /dev/null
FILE=${FILE:-big.bin}
PEERS=4
BASE=6000
TRIALS=${1:-3}
SHARE_WAIT=${SHARE_WAIT:-6}
TIMEOUT=${TIMEOUT:-180}
LOSSES=${LOSSES:-"0 0.05 0.1 0.2"}
KILL_AFTER=${KILL_AFTER:-0.5}
CRASH_LOSS=${CRASH_LOSS:-0.1}
T=results/tmp
mkdir -p results "$T"

# run_one <loss> <max_sources> <kill_after>
#   starts the peers, shares FILE on peer 1, downloads it on the last peer and prints
#   "<seconds> <status>"   (status: ok, fail or corrupt). kill_after 0 = nobody is killed.
run_one() {
  local loss=$1 sources=$2 killafter=$3 i fd boot
  rm -rf "$T" store downloads; mkdir -p "$T" downloads
  declare -A fds
  for i in $(seq 1 $PEERS); do                      # 1. start the peers; each reads commands from a pipe
    mkfifo "$T/in$i"
    boot=""; [ "$i" != 1 ] && boot="--bootstrap 127.0.0.1:$((BASE+1))"
    ./peer --id "$i" --port $((BASE+i)) $boot --loss "$loss" < "$T/in$i" > "$T/log$i" 2>&1 &
    exec {fd}>"$T/in$i"
    fds[$i]=$fd
    sleep 0.4
  done
  sleep 2                                           # 2. let everybody find each other
  echo "/share shared_files/$FILE" >&"${fds[1]}"    # 3. peer 1 shares the file
  sleep "$SHARE_WAIT"                               #    and the chunks spread over the peers
  echo "/download $FILE $sources" >&"${fds[$PEERS]}"   # 4. the last peer downloads it
  if [ "$killafter" != 0 ]; then                    # 5. optional: crash a source peer halfway
    sleep "$killafter"
    pkill -9 -f "peer --id 2 --port"
  fi
  local waited=0                                    # 6. wait for the DOWNLOAD_OK / DOWNLOAD_FAILED line
  while ! grep -qE "DOWNLOAD_(OK|FAILED)" "$T/log$PEERS" && [ $waited -lt $((TIMEOUT*2)) ]; do
    sleep 0.5; waited=$((waited+1))
  done
  local line secs status
  line=$(grep -E "DOWNLOAD_(OK|FAILED)" "$T/log$PEERS" | head -1)
  secs=$(echo "$line" | awk '{print $3}'); [ -z "$secs" ] && secs=$TIMEOUT
  if echo "$line" | grep -q DOWNLOAD_OK; then status=ok; else status=fail; fi
  if [ "$status" = ok ] && ! cmp -s "shared_files/$FILE" "downloads/$FILE"; then status=corrupt; fi
  for i in $(seq 1 $PEERS); do exec {fds[$i]}>&-; done     # 7. stop everything
  pkill -9 -f "peer --id [0-9]* --port 60" 2>/dev/null
  wait 2>/dev/null
  echo "$secs $status"
}

echo "loss_percent,trial,time_s,status" > results/download_vs_loss.csv
for loss in $LOSSES; do
  for t in $(seq 1 "$TRIALS"); do
    r=$(run_one "$loss" 0 0)
    echo "$(awk "BEGIN{print $loss*100}"),$t,${r% *},${r#* }" | tee -a results/download_vs_loss.csv
  done
done

echo "sources,trial,time_s,status" > results/download_vs_sources.csv
for s in 1 2 3; do
  for t in $(seq 1 "$TRIALS"); do
    r=$(run_one 0 "$s" 0)
    echo "$s,$t,${r% *},${r#* }" | tee -a results/download_vs_sources.csv
  done
done

echo "scenario,trial,time_s,status" > results/download_crash.csv
for t in $(seq 1 "$TRIALS"); do
  r=$(run_one "$CRASH_LOSS" 0 0);            echo "no crash,$t,${r% *},${r#* }" | tee -a results/download_crash.csv
  r=$(run_one "$CRASH_LOSS" 0 "$KILL_AFTER"); echo "source killed,$t,${r% *},${r#* }" | tee -a results/download_crash.csv
done
rm -rf results/tmp store downloads
echo "saved results/download_vs_loss.csv, download_vs_sources.csv, download_crash.csv"
