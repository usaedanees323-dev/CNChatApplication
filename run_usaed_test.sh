#!/bin/bash
# End-to-end test of M5/M6/M7 on the stub network. Run from the repo root: bash scripts/run_usaed_test.sh
set -u
cd "$(dirname "$0")/.."
rm -rf run out; mkdir -p run out
head -c 2621440 /dev/urandom > run/f1.bin       # 2.5 MB = 10 chunks
head -c 3145728 /dev/urandom > run/f2.bin       # 3 MB   = 12 chunks
ALL="1:6001,2:6002,3:6003,4:6004"
PIDS=()
start() { # id port delay peers
  mkfifo run/in$1; ./fsdemo --id $1 --port $2 --delay $3 --peers $4 --store run/store < run/in$1 > run/log$1 2>&1 &
  PIDS[$1]=$!; eval "exec 1$1>run/in$1"; }
cmd() { eval "echo \"$2\" >&1$1"; }
others() { local r=""; for p in 1 2 3 4; do [ $p -ne $1 ] && r="$r,$p:600$p"; done; echo ${r#,}; }

start 1 6001 0   "$(others 1)"
for i in 2 3 4; do start $i 600$i 700 "$(others $i)"; done
sleep 1.5
cmd 1 "share run/f1.bin"; cmd 1 "share run/f2.bin"
sleep 7
for i in 1 2 3 4; do cmd $i "chunks"; done; sleep 1
python3 scripts/check_chunks.py "after sharing 2 files with 4 peers" exact 1 2 3 4 || echo "RESULT: STORAGE FAIL"

F1=$(grep -o 'SHARED id=[0-9]*' run/log1 | sed -n 1p | cut -d= -f2)
F2=$(grep -o 'SHARED id=[0-9]*' run/log1 | sed -n 2p | cut -d= -f2)
for i in 2 3 4; do cmd $i "list"; done; sleep 0.5
echo "--- peers 2,3,4 know the files: $(grep -c '^FILE' run/log2) $(grep -c '^FILE' run/log3) $(grep -c '^FILE' run/log4) (expect 2 2 2)"

echo "=== TEST A: download f2 on peer 2 (no failure)"
cmd 2 "download $F2 out/a.bin"; sleep 9
cmp run/f2.bin out/a.bin && echo "RESULT A: downloaded file identical -> PASS" || echo "RESULT A: FAIL"

echo "=== TEST B: download f1 on peer 1, KILL source peer 3 during the download"
cmd 1 "download $F1 out/b.bin"
sleep 0.9; kill -9 ${PIDS[3]}; echo "(killed peer 3 mid-download)"
sleep 14
cmp run/f1.bin out/b.bin && echo "RESULT B: download survived the crash, file identical -> PASS" || echo "RESULT B: FAIL"

echo "=== TEST C: re-replication after peer 3 died"
sleep 3
for i in 1 2 4; do cmd $i "chunks"; done; sleep 1
python3 scripts/check_chunks.py "after killing peer 3 (alive: 1 2 4)" atleast 1 2 4 || echo "RESULT C: FAIL"

echo "=== TEST D: new peer 5 joins late"
start 5 6005 0 "1:6001,2:6002,4:6004"
sleep 9
cmd 5 "list"; cmd 5 "chunks"; sleep 1
grep -h 'FILE\|takeover\|sent file list' run/log5 run/log1 | head -12
python3 scripts/check_chunks.py "after peer 5 joined (alive: 1 2 4 5)" atleast 1 2 4 5 || echo "RESULT D: FAIL"
cmd 5 "download $F2 out/d.bin"; sleep 8
cmp run/f2.bin out/d.bin && echo "RESULT D2: new peer downloaded f2, identical -> PASS" || echo "RESULT D2: FAIL"

for p in "${PIDS[@]}"; do kill -9 $p 2>/dev/null; done
exit 0
