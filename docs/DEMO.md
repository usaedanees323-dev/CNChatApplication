# Demo steps (Viva)

Prepare: `make`, then `./scripts/make_test_files.sh` (creates files in shared_files/).

## 1. Packet format (1 min)
Show docs/diagrams/packet.png. Run `./tests/bin/test_protocol` -> PASS. Say: 20-byte header,
big-endian, checksum catches any single corrupted byte.

## 2. Group + chat (3 min)
`./scripts/run_4_peers.sh` opens 4 peers in tmux. Type in peer 1: `hello`. All others print `[peer 1] hello`.
`/msg 2 secret` in peer 1: only peer 2 prints `[private from peer 1] secret`.
`/peers` shows who is alive.

## 3. Leave and crash (2 min)
In peer 2 type `/leave` -> others print `[group] peer 2 left`.
In another terminal: `./scripts/kill_peer.sh 3` -> others print `[group] peer 3 crashed (no heartbeat)`
after about 5 seconds (no heartbeat).

## 4. Packet loss (2 min)
`./scripts/run_4_peers.sh 0.2` (20% loss). Chat still arrives, in order, once each. `/stats` shows
`retransmissions` and `duplicates_dropped` rising: that is the reliable layer working.

## 5. File sharing (3 min, after M5/M6 are merged)
In peer 1: `/share shared_files/big.bin`. In peer 4: `/download big.bin`.
Prints `DOWNLOAD_OK big.bin <seconds>`; the copy is in downloads/. Compare: `cmp shared_files/big.bin downloads/big.bin`.
Kill a source peer during a download: it still finishes from the other peers.

## 6. Graphs (1 min)
Show results/graph_*.png from the benchmark scripts.
