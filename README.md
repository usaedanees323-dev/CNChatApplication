# P2P Group Chat + File Sharing over UDP (EC-330)

A serverless peer-to-peer program in C++17. Peers find each other, chat as a group, and share files
in chunks. Everything runs on raw UDP sockets; reliability (ACKs, retransmission) is our own code.

## Build
    make              # builds ./peer (plus udp_send/udp_recv/pkt_send/pkt_recv)
    make clean

## Run
First peer:   ./peer --id 1 --port 5001
Next peers:   ./peer --id 2 --port 5002 --bootstrap 127.0.0.1:5001
Options: --id N  --port P  --bootstrap ip:port  --broadcast port  --loss 0.1 (drop 10% of received packets)
         --serve-delay 300 (this peer answers chunk requests slowly; used to demo a crash during a download)

## Commands inside a peer
    /peers                  list alive peers
    /chat <text>  or plain text    message to the whole group
    /msg <id> <text>        private message
    /share <path>           share a file (cut into 256 KB chunks, 2 copies of each chunk)
    /files                  list shared files
    /download <name>        download a shared file from the peers that hold its chunks
    /stats                  packet counters
    /leave                  leave the group
    /help

## Layout
    protocol.h          packet format (M1)             src/reliable.*     reliable UDP (M2)
    src/membership.*    join/leave/heartbeat (M3)      src/chat.*         group chat (M4)
    src/file_store.*    chunks, SHA-256, placement (M5) src/downloader.*   multi-source download (M6)
    src/rereplication.* keep 2 copies of every chunk (M7)  src/payloads.h  payload layouts of the file messages
    src/sha256.h        hand-written SHA-256           src/glue.*         lets several modules share a handler
    src/main.cpp        the program + commands         src/loss_sim.h     packet-loss simulator
    tests/              unit tests                     scripts/           demo, tests, benchmarks, graphs
    docs/               protocol spec, demo guide, diagrams   results/     benchmark CSVs and graphs

## Tests
    make -C tests                 # builds the tests
    ./tests/bin/test_protocol     # packet format (expects: PASS)
    ./tests/run_reliable_test.sh  # reliable layer under 0/10/30% loss
    ./tests/run_group_test.sh     # join/chat/leave/crash with several peers
    ./tests/bin/test_sha256       # SHA-256 against known values (expects: SHA256_OK)
    ./scripts/test_files.sh       # 4 real peers: share, download, crash during download, 10% loss
    ./scripts/run_4_peers.sh      # 4 peers in tmux for a live demo

## Benchmarks and graphs
    ./scripts/benchmark_reliable.sh   # time vs loss for the reliable layer
    ./scripts/benchmark_download.sh   # download time vs loss, and with a source peer killed
    python3 scripts/plot_graphs.py    # makes the PNG graphs in results/

See docs/DEMO.md for the demo steps and docs/protocol_spec.md for the protocol.
