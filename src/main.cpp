// main.cpp - M8: the peer program (owner: Tahir)
//
// Usage:  ./peer --id 1 --port 5001                                   (first peer)
//         ./peer --id 2 --port 5002 --bootstrap 127.0.0.1:5001        (join through peer 1)
//         ./peer --id 3 --port 5003 --broadcast 5000                  (join by LAN broadcast)
//         add  --loss 0.2  to throw away 20 % of received packets (testing)
//         add  --serve-delay 300  to make this peer slow (300 ms per chunk it serves): a download
//              then lasts long enough to kill a source peer in the middle of it (demo)
//
// What it does, step by step:
//   1. read the command line options
//   2. start the reliable UDP layer (M2) and set the fake packet loss (M9)
//   3. start membership (M3) and join the group
//   4. start chat (M4) and the file modules (M5 store, M6 downloader, M7 re-replication)
//   5. read commands from the keyboard until /leave
//
//
#include "chat.h"
#include "downloader.h"
#include "file_store.h"
#include "glue.h"
#include "loss_sim.h"
#include "rereplication.h"
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

using namespace std;

static string opt(int argc, char** argv, const char* name, const char* def = "") {
    for (int i = 1; i + 1 < argc; i++)
        if (!strcmp(argv[i], name)) return argv[i + 1];
    return def;
}

static void help() {
    cout << "Commands:\n"
         << "  <text>                      send a chat message to everybody\n"
         << "  /msg <id> <text>            private message to one peer\n"
         << "  /peers                      list the peers that are alive\n"
         << "  /files                      list the shared files and chunk holders\n"
         << "  /share <path>               share a local file with the group\n"
         << "  /download <name>            download a shared file\n"
         << "  /stats                      packet counters of the reliable layer\n"
         << "  /leave                      leave the group and quit\n" << endl;
}

static void print_stats() {
    RelStats s = rel_stats();
    cout << "STATS packets_sent=" << s.packets_sent << " reliable_sent=" << s.reliable_sent
         << " retransmissions=" << s.retransmissions << " acks_received=" << s.acks_received
         << " packets_received=" << s.packets_received << " duplicates_dropped=" << s.duplicates_dropped
         << " sim_dropped=" << s.sim_dropped << endl;
}

static void print_files() {
    vector<Manifest> files = fs_list();
    for (auto& m : files) {
        cout << "  " << m.name << "  " << m.size << " bytes  " << m.chunk_count << " chunks  id " << m.id << endl;
        for (uint32_t c = 0; c < m.chunk_count; c++) {
            cout << "      chunk " << c << ":";
            for (PeerId p : fs_holders(m.id, c)) cout << " " << p;
            cout << endl;
        }
    }
    cout << "FILES " << files.size() << endl;
}

int main(int argc, char** argv) {
    // 1. options
    uint32_t id   = atoi(opt(argc, argv, "--id", "0").c_str());
    uint16_t port = atoi(opt(argc, argv, "--port", "5001").c_str());
    string boot   = opt(argc, argv, "--bootstrap");
    int bport     = atoi(opt(argc, argv, "--broadcast", "0").c_str());
    double loss   = atof(opt(argc, argv, "--loss", "0").c_str());
    int serve_delay = atoi(opt(argc, argv, "--serve-delay", "0").c_str());
    if (id == 0) { cerr << "Usage: ./peer --id N --port P [--bootstrap ip:port | --broadcast port] [--loss 0.2] [--serve-delay ms]\n"; return 1; }

    // 2. reliable layer + fake loss
    sim_set_loss(loss);
    if (!rel_start(id, port)) return 1;

    // 3. membership: print an event whenever somebody joins or leaves
    MemConfig cfg;
    if (!boot.empty()) {
        size_t c = boot.find(':');
        if (c == string::npos || !mem_make_addr(boot.substr(0, c).c_str(), atoi(boot.substr(c + 1).c_str()), cfg.bootstrap)) {
            cerr << "bad --bootstrap, use ip:port (example 127.0.0.1:5001)\n";
            return 1;
        }
        cfg.use_bootstrap = true;
    } else if (bport > 0) {
        cfg.use_broadcast = true;
        cfg.broadcast_port = bport;
    }
    glue_init();      // lets chat, files and re-replication all listen for "peer left"
    mem_set_on_peer_joined([](const PeerInfo& p) { cout << "[group] peer " << p.id << " joined" << endl; });
    glue_on_peer_left([](const PeerInfo& p, bool crashed) {
        cout << "[group] peer " << p.id << (crashed ? " crashed (no heartbeat)" : " left") << endl;
    });
    mem_start(cfg);
    if (!mem_wait_joined(15000)) {
        cerr << "Could not join the group (is the bootstrap peer running?)\n";
        rel_stop();
        return 1;
    }

    // 4. chat (and files)
    chat_start();
    fs_set_serve_delay_ms(serve_delay);
    if (!fs_start("store")) return 1;     // M5: file store (chunks are kept in store/<id>/)
    dl_start();                           // M6: downloader
    rr_start();                           // M7: keep every chunk on at least 2 alive peers
    cout << "peer " << id << " ready on port " << rel_local_port() << " (loss " << loss * 100 << "%). Type /help" << endl;

    // 5. command loop
    string line;
    while (getline(cin, line)) {
        if (line.empty()) continue;
        if (line[0] != '/') { chat_send(line); continue; }

        istringstream in(line);
        string cmd;
        in >> cmd;
        if (cmd == "/leave" || cmd == "/quit") break;
        else if (cmd == "/help") help();
        else if (cmd == "/stats") print_stats();
        else if (cmd == "/peers") {
            for (auto& p : mem_alive_peers())
                cout << "  peer " << p.id << "  " << inet_ntoa(p.addr.sin_addr) << ":" << ntohs(p.addr.sin_port) << endl;
            cout << "PEERS " << mem_peer_count() << endl;
        } else if (cmd == "/msg") {
            uint32_t to = 0;
            string text;
            in >> to;
            getline(in, text);
            if (!text.empty() && text[0] == ' ') text.erase(0, 1);
            if (!chat_send_private(to, text)) cout << "no such peer: " << to << endl;
        }
        else if (cmd == "/files") print_files();
        else if (cmd == "/share") {
            string path;
            in >> path;
            if (path.empty()) cout << "usage: /share <path>" << endl;
            else if (!fs_share(path)) cout << "could not share " << path << endl;
        } else if (cmd == "/download") {
            string name;
            in >> name;
            if (name.empty()) { cout << "usage: /download <name>" << endl; continue; }
            FileId fid = 0;
            for (auto& m : fs_list()) if (m.name == name) fid = m.id;
            if (fid == 0) { cout << "no such shared file: " << name << " (see /files)" << endl; continue; }
            mkdir("downloads", 0755);
            auto t0 = chrono::steady_clock::now();
            bool ok = dl_download(fid, "downloads/" + name);
            double secs = chrono::duration<double>(chrono::steady_clock::now() - t0).count();
            if (ok) cout << "DOWNLOAD_OK " << name << " " << secs << endl;      // the benchmark scripts read these two lines
            else    cout << "DOWNLOAD_FAILED " << name << " " << secs << endl;
        }
        else cout << "unknown command, type /help" << endl;
    }

    mem_leave();      // tell the others, then stop
    rel_stop();
    cout.flush();
    _exit(0);         // the file store has background threads; leave at once instead of tearing down their data
}
