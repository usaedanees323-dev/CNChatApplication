#!/bin/bash
# End-to-end test of the file modules (file store, downloader, re-replication) with 4 real peers on this computer.
#   ./tahir/scripts/test_files.sh            (takes about 1 minute, prints PASS or FAIL for each test)
#   Test A: share a file on peer 1, download it on peer 4, the copy must be identical
#   Test B: same, but a source peer is killed while the download is running
#   Test C: same with 10% packet loss
cd "$(dirname "$0")/../.." || exit 1
[ -x ./peer ] || make || exit 1
BASE=6200
T=tahir/results/tmp
FILE=test_big.bin
rm -rf "$T" store downloads; mkdir -p "$T" downloads shared_files
head -c 6000000 /dev/urandom > shared_files/$FILE      # 6 MB = 23 chunks
declare -A fds
fails=0

start_peers() {      # $1 = loss, $2 = serve delay in ms (optional)
  rm -rf "$T" store downloads; mkdir -p "$T" downloads
  for i in 1 2 3 4; do
    mkfifo "$T/in$i"
    boot=""; [ $i != 1 ] && boot="--bootstrap 127.0.0.1:$((BASE+1))"
    ./peer --id $i --port $((BASE+i)) $boot --loss "$1" --serve-delay "${2:-0}" < "$T/in$i" > "$T/log$i" 2>&1 &
    exec {fd}>"$T/in$i"; fds[$i]=$fd
    sleep 0.4
  done
  sleep 2
}
stop_peers() {
  for i in 1 2 3 4; do exec {fds[$i]}>&-; done
  pkill -9 -f "peer --id [0-9]* --port 62" 2>/dev/null; wait 2>/dev/null
}
wait_for() {         # $1 = log file, $2 = pattern, $3 = max seconds
  for _ in $(seq 1 $(( $3 * 2 ))); do grep -qE "$2" "$1" && return 0; sleep 0.5; done; return 1
}
check() {            # $1 = name
  if wait_for "$T/log4" "DOWNLOAD_(OK|FAILED)" 120 && grep -q DOWNLOAD_OK "$T/log4" && cmp -s shared_files/$FILE downloads/$FILE; then
    echo "PASS  $1  ($(grep -o 'DOWNLOAD_OK.*' "$T/log4"))"
  else
    echo "FAIL  $1"; fails=$((fails+1))
  fi
}
share_and_wait() {
  echo "/share shared_files/$FILE" >&"${fds[1]}"
  wait_for "$T/log1" "shared, file id" 60 || echo "(share did not finish)"
  for _ in $(seq 1 60); do                      # wait until peer 4 knows the file (needs more time with packet loss)
    echo "/files" >&"${fds[4]}"; sleep 0.5
    grep -q "^FILES 1" "$T/log4" && break
  done
  sleep 3                                        # let the last chunks arrive
}

echo "== Test A: normal download"
start_peers 0; share_and_wait
echo "/download $FILE" >&"${fds[4]}"; check "A normal download"
stop_peers

echo "== Test B: a source peer is killed during the download"
start_peers 0 400; share_and_wait             # peers answer slowly, so the download takes a few seconds
echo "/download $FILE" >&"${fds[4]}"; sleep 1
pkill -9 -f "peer --id 2 --port"
grep -q "DOWNLOAD_" "$T/log4" && echo "(note: the download was already finished before the kill)"
check "B download survives a crashed source"
stop_peers

echo "== Test C: 10% packet loss"
start_peers 0.1; share_and_wait
echo "/download $FILE" >&"${fds[4]}"; check "C download with 10% loss"
stop_peers

rm -rf "$T" store downloads shared_files/$FILE
[ $fails = 0 ] && echo "ALL PASS" || { echo "$fails TEST(S) FAILED"; exit 1; }
