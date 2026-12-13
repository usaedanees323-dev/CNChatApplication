#!/bin/bash
# Group test for M2 + M3 + M4 with 4 peers on this computer.
#  Test A: 4 peers, each with fake loss, each sends N chat messages. Every peer must receive
#          every other peer's N messages exactly once and in order.
#  Test B: 4 peers, one is killed with kill -9. The others must notice it within ~7 seconds.
# Usage: ./run_group_test.sh [loss] [messages]
cd "$(dirname "$0")/../.." || exit 1
make -s tests || exit 1
LOSS=${1:-0.2}
N=${2:-50}
mkdir -p logs; rm -f logs/*.log
BASE=7200
fail=0

echo "=== Test A: 4 peers, loss=$LOSS, $N messages each ==="
./bin/demo_peer --id 1 --port $((BASE+1)) --loss $LOSS --auto $N --expect 3 --linger 8 > logs/a1.log 2>&1 &
sleep 0.5
for i in 2 3 4; do
  ./bin/demo_peer --id $i --port $((BASE+i)) --bootstrap 127.0.0.1:$((BASE+1)) --loss $LOSS --auto $N --expect 3 --linger 8 > logs/a$i.log 2>&1 &
done
wait
for me in 1 2 3 4; do
  joined=$(grep -c "EVENT joined" logs/a$me.log)
  line="peer $me: joined-events=$joined"
  ok=1
  [ "$joined" = 3 ] || ok=0
  for other in 1 2 3 4; do
    [ $other = $me ] && continue
    got=$(grep "^CHAT $other " logs/a$me.log | awk '{print $3}')
    want=$(for k in $(seq 1 $N); do echo "m$other-$k"; done)
    if [ "$got" = "$want" ]; then line="$line from$other=OK"; else line="$line from$other=BAD($(echo "$got" | wc -l)/$N)"; ok=0; fi
  done
  echo "$line  $(grep STATS logs/a$me.log)"
  [ $ok = 1 ] || fail=1
done

echo "=== Test B: crash detection (kill -9 one of 4 peers) ==="
pids=()
./bin/demo_peer --id 1 --port $((BASE+11)) --loss $LOSS < <(sleep 25) > logs/b1.log 2>&1 & pids[1]=$!
sleep 0.5
for i in 2 3 4; do
  ./bin/demo_peer --id $i --port $((BASE+10+i)) --bootstrap 127.0.0.1:$((BASE+11)) --loss $LOSS < <(sleep 25) > logs/b$i.log 2>&1 & pids[$i]=$!
done
sleep 6
echo "before crash, peer counts:" $(for i in 1 2 3 4; do echo -n "b$i=$(grep -c 'EVENT joined' logs/b$i.log) "; done)
kill -9 ${pids[3]}
T0=$(date +%s.%N)
for t in $(seq 1 100); do
  sleep 0.1
  c=0; for i in 1 2 4; do grep -q "EVENT left 3 crashed" logs/b$i.log && c=$((c+1)); done
  [ $c = 3 ] && break
done
T1=$(date +%s.%N)
if [ $c = 3 ]; then printf "all 3 survivors noticed the crash after %.1f s\n" $(echo "$T1 - $T0" | bc); else echo "NOT all survivors noticed ($c/3)"; fail=1; fi
kill ${pids[1]} ${pids[2]} ${pids[4]} 2>/dev/null; wait 2>/dev/null

[ $fail = 0 ] && echo "ALL PASS" || { echo "SOME FAILED"; exit 1; }
