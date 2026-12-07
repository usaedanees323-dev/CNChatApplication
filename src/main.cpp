// main.cpp - M8: the peer program (owner: Tahir)
//
// Usage:  ./peer --id 1 --port 5001                                   (first peer)
//         ./peer --id 2 --port 5002 --bootstrap 127.0.0.1:5001        (join through peer 1)
//         ./peer --id 3 --port 5003 --broadcast 5000                  (join by LAN broadcast)
//         add  --loss 0.2  to throw away 20 % of received packets (testing)
//
// What it does, step by step:
//   1. read the command line options
//   2. start the reliable UDP layer (M2) and set the fake packet loss (M9)
//   3. start membership (M3) and join the group
//   4. start chat (M4) and, if they exist, the file modules (M5, M6)
//   5. read commands from the keyboard until /leave
//
// ---- What the file commands need from Usaed's modules --------------------------------
// The commands /share, /files and /download only work if src/file_store.h and
// src/downloader.h exist (checked with __has_include below). They must provide:
//     bool fs_start();                       // register message handlers, make the store folder
//     bool dl_start();                       // register the download message handlers
//     bool fs_share(const std::string& path);   // cut a local file into chunks and spread them
//     void fs_print_files();                 // print shared files and who holds each chunk
//     bool dl_download(const std::string& name, const std::string& out_path, int max_sources);
//                                            // max_sources 0 = use every peer that has chunks
// --------------------------------------------------------------------------------------
#include "chat.h"
#include "loss_sim.h"
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <sys/stat.h>

#if __has_include("file_store.h") && __has_include("downloader.h")
#include "file_store.h"
#include "downloader.h"
#define HAVE_FILES 1
#else
#define HAVE_FILES 0
#endif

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
         << "  /download <name> [sources]  download a shared file (sources 0 or empty = all)\n"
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

int main(int argc, char** argv) {
    // 1. options
    uint32_t id   = atoi(opt(argc, argv, "--id", "0").c_str());
    uint16_t port = atoi(opt(argc, argv, "--port", "5001").c_str());
    string boot   = opt(argc, argv, "--bootstrap");
    int bport     = atoi(opt(argc, argv, "--broadcast", "0").c_str());
    double loss   = atof(opt(argc, argv, "--loss", "0").c_str());
    if (id == 0) { cerr << "Usage: ./peer --id N --port P [--bootstrap ip:port | --broadcast port] [--loss 0.2]\n"; return 1; }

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
    mem_set_on_peer_joined([](const PeerInfo& p) { cout << "[group] peer " << p.id << " joined" << endl; });
    mem_set_on_peer_left([](const PeerInfo& p, bool crashed) {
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
#if HAVE_FILES
    fs_start();
    dl_start();
#endif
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
#if HAVE_FILES
        else if (cmd == "/files") fs_print_files();
        else if (cmd == "/share") {
            string path;
            in >> path;
            if (path.empty()) cout << "usage: /share <path>" << endl;
            else if (!fs_share(path)) cout << "could not share " << path << endl;
        } else if (cmd == "/download") {
            string name;
            int sources = 0;
            in >> name >> sources;
            if (name.empty()) { cout << "usage: /download <name> [sources]" << endl; continue; }
            mkdir("downloads", 0755);
            auto t0 = chrono::steady_clock::now();
            bool ok = dl_download(name, "downloads/" + name, sources);
            double secs = chrono::duration<double>(chrono::steady_clock::now() - t0).count();
            if (ok) cout << "DOWNLOAD_OK " << name << " " << secs << endl;      // the benchmark scripts read these two lines
            else    cout << "DOWNLOAD_FAILED " << name << " " << secs << endl;
        }
#else
        else if (cmd == "/files" || cmd == "/share" || cmd == "/download")
            cout << "file sharing is not built in (src/file_store.h and src/downloader.h are missing)" << endl;
#endif
        else cout << "unknown command, type /help" << endl;
    }

    mem_leave();      // tell the others, then stop
    rel_stop();
    return 0;
}
