# CN Sem Project - Serverless P2P Group Chat and File Sharing over UDP

EC-330 Computer Networks. A peer-to-peer program in C++17 using only raw UDP sockets (no networking libraries).
Peers find each other without a server, chat as a group, and share files in chunks that are spread over several peers.
A download still works if a source peer crashes in the middle of it.

## Folders

| Folder | Owner | Contents |
| --- | --- | --- |
| `ayaan/` | Ayaan | M2 reliable UDP (`reliable.*`), M3 membership (`membership.*`), M4 group chat (`chat.*`), and their tests in `ayaan/tests/` |
| `usaed/` | Usaed | M5 file store (`file_store.*`), M6 downloader (`downloader.*`), re-replication (`rereplication.*`), `sha256.h`, `payloads.h`, `log.h`, SHA-256 test |
| `tahir/` | Tahir | M8 main program (`main.cpp`), packet-loss simulator (`loss_sim.h`), packet-format test, `scripts/` (demo, tests, benchmarks, graphs), `docs/` (protocol spec, demo guide, diagrams), `results/` |

`protocol.h` (the 20-byte packet header, checksum, message types) is shared by everybody. `udp_send`, `udp_recv`, `pkt_send` and `pkt_recv` are the small test tools the project started with.

## How it fits together

    main.cpp (commands)
      chat (M4)      file store (M5) + downloader (M6) + re-replication
      membership (M3): join, leave, heartbeat, crash detection
      reliable UDP (M2): sequence numbers, ACKs, resend, in-order delivery
      protocol.h: packet format + checksum
      UDP socket

## Build and run

    make                       # builds ./peer
    ./peer --id 1 --port 5001
    ./peer --id 2 --port 5002 --bootstrap 127.0.0.1:5001

Options: `--id`, `--port`, `--bootstrap ip:port`, `--broadcast port`, `--loss 0.1` (drop 10% of received packets),
`--serve-delay 300` (slow peer, used to demo a crash during a download).

Commands inside a peer: `/peers`, `/msg <id> <text>`, `/share <path>`, `/files`, `/download <name>`, `/stats`, `/leave`, `/help`.
Plain text is sent to the whole group.

## Tests

    make tests                              # builds the test programs into bin/
    ./bin/test_protocol                     # packet format        (expects PASS)
    ./bin/test_sha256                       # SHA-256              (expects SHA256_OK)
    ./ayaan/tests/run_reliable_test.sh      # reliable layer with 0/10/20/30% loss
    ./ayaan/tests/run_group_test.sh         # join, chat, crash detection with 4 peers
    ./tahir/scripts/test_files.sh           # real peers: share, download, crash during download, 10% loss

## Demo, benchmarks, graphs

    ./tahir/scripts/run_4_peers.sh          # 4 peers in tmux (needs tmux); see tahir/docs/DEMO.md
    ./tahir/scripts/benchmark_reliable.sh   # reliable layer: time vs packet loss
    ./tahir/scripts/benchmark_download.sh   # download time vs loss, and with a source peer killed
    python3 tahir/scripts/plot_graphs.py    # graphs in tahir/results/ (needs matplotlib)

The packet formats and all message layouts are in `tahir/docs/protocol_spec.md`.
