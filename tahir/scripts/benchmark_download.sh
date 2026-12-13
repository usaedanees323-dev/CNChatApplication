#!/bin/bash
# Measures the whole system: a file is shared by peer 1 and downloaded by the last peer.
# Needs the file modules (M5, M6) to be merged, because it uses /share and /download.
#   ./tahir/scripts/benchmark_download.sh [trials]       (default 3 trials, takes several minutes)
# Writes two files in tahir/results/:
#   download_vs_loss.csv     download time against packet loss        (4 peers)
#   download_crash.csv       download with and without a source peer being killed halfway
# Settings you can change:  FILE=big.bin  TIMEOUT=180  LOSSES="0 0.05 0.1 0.2"
#                           KILL_AFTER=1  CRASH_LOSS=0.1  CRASH_DELAY=400
cd "$(dirname "$0")/../.." || exit 1
[ -x ./peer ] || make || exit 1
./tahir/scripts/make_test_files.sh > /dev/null
FILE=${FILE:-big.bin}
PEERS=4
BASE=6000
TRIALS=${1:-3}
TIMEOUT=${TIMEOUT:-180}
LOSSES=${LOSSES:-"0 0.05 0.1 0.2"}
KILL_AFTER=${KILL_AFTER:-1}
CRASH_DELAY=${CRASH_DELAY:-400}      # ms every peer waits before serving a chunk, so the download lasts a few seconds
CRASH_LOSS=${CRASH_LOSS:-0.1}
T=tahir/results/tmp
mkdir -p results "$T"

# run_one <loss> <serve_delay_ms> <kill_after>
#   starts the peers, shares FILE on peer 1, downloads it on the last peer and prints
#   "<seconds> <status>"   (status: ok, fail or corrupt). kill_after 0 = nobody is killed.
run_one() {
  local loss=$1 delay=$2 killafter=$3 i fd boot
  rm -rf "$T" store downloads; mkdir -p "$T" downloads
  declare -A fds
  for i in $(seq 1 $PEERS); do                      # 1. start the peers; each reads commands from a pipe
    mkfifo "$T/in$i"
    boot=""; [ "$i" != 1 ] && boot="--bootstrap 127.0.0.1:$((BASE+1))"
    ./peer --id "$i" --port $((BASE+i)) $boot --loss "$loss" --serve-delay "$delay" < "$T/in$i" > "$T/log$i" 2>&1 &
    exec {fd}>"$T/in$i"
    fds[$i]=$fd
    sleep 0.4
  done
  sleep 2                                           # 2. let everybody find each other
  echo "/share shared_files/$FILE" >&"${fds[1]}"    # 3. peer 1 shares the file
  for _ in $(seq 1 120); do                         #    wait until the last peer knows the file
    echo "/files" >&"${fds[$PEERS]}"; sleep 0.5
    grep -q "^FILES 1" "$T/log$PEERS" && break
  done
  sleep 4                                           #    and the chunks have spread over the peers
  echo "/download $FILE" >&"${fds[$PEERS]}"         # 4. the last peer downloads it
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

echo "loss_percent,trial,time_s,status" > tahir/results/download_vs_loss.csv
for loss in $LOSSES; do
  for t in $(seq 1 "$TRIALS"); do
    r=$(run_one "$loss" 0 0)
    echo "$(awk "BEGIN{print $loss*100}"),$t,${r% *},${r#* }" | tee -a tahir/results/download_vs_loss.csv
  done
done

echo "scenario,trial,time_s,status" > tahir/results/download_crash.csv
for t in $(seq 1 "$TRIALS"); do
  r=$(run_one "$CRASH_LOSS" "$CRASH_DELAY" 0);            echo "no crash,$t,${r% *},${r#* }" | tee -a tahir/results/download_crash.csv
  r=$(run_one "$CRASH_LOSS" "$CRASH_DELAY" "$KILL_AFTER"); echo "source killed,$t,${r% *},${r#* }" | tee -a tahir/results/download_crash.csv
done
rm -rf tahir/results/tmp store downloads
echo "saved tahir/results/download_vs_loss.csv and tahir/results/download_crash.csv"
