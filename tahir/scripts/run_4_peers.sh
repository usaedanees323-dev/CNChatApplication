#!/bin/bash
# Starts 4 peers in 4 panes of one tmux window (ports 5001-5004).
#   ./tahir/scripts/run_4_peers.sh          no packet loss
#   ./tahir/scripts/run_4_peers.sh 0.2      every peer throws away 20 % of received packets
#   ./tahir/scripts/run_4_peers.sh 0 400    slow peers (400 ms per chunk served): lets you kill a peer in the middle of a download
# Leave tmux with  Ctrl+b  then  d.   Stop everything with:  tmux kill-session -t p2p
# No tmux? It only prints the 4 commands, then open 4 terminals and paste one in each.
cd "$(dirname "$0")/../.." || exit 1
LOSS=${1:-0}
DELAY=${2:-0}
[ -x ./peer ] || make || exit 1

CMD1="./peer --id 1 --port 5001 --loss $LOSS --serve-delay $DELAY"
CMD2="./peer --id 2 --port 5002 --bootstrap 127.0.0.1:5001 --loss $LOSS --serve-delay $DELAY"
CMD3="./peer --id 3 --port 5003 --bootstrap 127.0.0.1:5001 --loss $LOSS --serve-delay $DELAY"
CMD4="./peer --id 4 --port 5004 --bootstrap 127.0.0.1:5002 --loss $LOSS --serve-delay $DELAY"

if ! command -v tmux >/dev/null; then
  echo "tmux is not installed. Open 4 terminals in this folder and run one command in each:"
  echo "  $CMD1"; echo "  $CMD2"; echo "  $CMD3"; echo "  $CMD4"
  exit 0
fi

tmux kill-session -t p2p 2>/dev/null
tmux new-session -d -s p2p -x 200 -y 50 "$CMD1"          # peer 1 first: the others join through it
sleep 1
tmux split-window -t p2p "$CMD2"
tmux split-window -t p2p "$CMD3"
tmux split-window -t p2p "$CMD4"
tmux select-layout -t p2p tiled
if [ -t 1 ]; then tmux attach -t p2p; else echo "started tmux session p2p (attach with: tmux attach -t p2p)"; fi
