#!/bin/bash
# Crashes one peer the hard way (kill -9): it cannot say goodbye, so the others only
# notice after about 5 seconds without a heartbeat. This is what we do in the demo.
#   ./tahir/scripts/kill_peer.sh 3      crash peer 3
if [ -z "$1" ]; then echo "usage: $0 <peer id>"; exit 1; fi
if pkill -9 -f "peer --id $1 --port"; then echo "peer $1 killed"; else echo "peer $1 is not running"; fi
