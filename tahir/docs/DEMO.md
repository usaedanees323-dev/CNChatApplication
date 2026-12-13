# Demo steps (Viva)

Prepare: `make`, then `./tahir/scripts/make_test_files.sh` (creates files in shared_files/).

## 1. Packet format (1 min)
Show tahir/docs/diagrams/packet.png. Run `./bin/test_protocol` -> PASS. Say: 20-byte header,
big-endian, checksum catches any single corrupted byte.

## 2. Group + chat (3 min)
`./tahir/scripts/run_4_peers.sh` opens 4 peers in tmux. Type in peer 1: `hello`. All others print `[peer 1] hello`.
`/msg 2 secret` in peer 1: only peer 2 prints `[private from peer 1] secret`.
`/peers` shows who is alive.

## 3. Leave and crash (2 min)
In peer 2 type `/leave` -> others print `[group] peer 2 left`.
In another terminal: `./tahir/scripts/kill_peer.sh 3` -> others print `[group] peer 3 crashed (no heartbeat)`
after about 5 seconds (no heartbeat).

## 4. Packet loss (2 min)
`./tahir/scripts/run_4_peers.sh 0.2` (20% loss). Chat still arrives, in order, once each. `/stats` shows
`retransmissions` and `duplicates_dropped` rising: that is the reliable layer working.

## 5. File sharing (3 min)
Peers started with `./tahir/scripts/run_4_peers.sh` already know each other. In peer 1: `/share shared_files/file1.bin`
(run `./tahir/scripts/make_test_files.sh` first). It is cut into 256 KB chunks, each chunk goes to 2 peers.
In peer 4: `/files` shows every chunk and the peers that hold it. Then `/download file1.bin`.
It prints `DOWNLOAD_OK file1.bin <seconds>`; the copy is in downloads/.
Compare: `cmp shared_files/file1.bin downloads/file1.bin` (no output = identical).

## 5b. Crash during a download (2 min)
Start the peers slow so the download lasts a few seconds: `./tahir/scripts/run_4_peers.sh 0 400`
(or run `./tahir/scripts/test_files.sh`, test B). Start `/download` in peer 4, then kill a source with
`./tahir/scripts/kill_peer.sh 2`. The log shows `peer 2 is gone, chunk N goes back to the queue` and the
download still ends with `DOWNLOAD_OK`. The other peers then copy the lost chunks so every chunk has 2 copies again
(`[rereplicate] ...` lines).

## 6. Graphs (1 min)
Show tahir/results/graph_*.png from the benchmark scripts.
