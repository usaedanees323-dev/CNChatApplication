// demo_peer.cpp - small peer program to try reliable UDP, membership and chat without the file modules (Ayaan)
// Usage: ./demo_peer --id 1 --port 7001 [--bootstrap 127.0.0.1:7001] [--loss 0.2]
//                    [--auto N --expect K --linger S]
// Interactive commands: plain text = group chat, /peers, /msg <id> <text>, /stats, /quit
// --auto N : wait until K peers are alive, send N numbered messages, wait S seconds, print stats, leave.
#include "chat.h"
#include "loss_sim.h"
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <thread>
using namespace std;

static string arg(int argc, char** argv, const char* name, const char* def = "") {
    for (int i = 1; i + 1 < argc; i++) if (!strcmp(argv[i], name)) return argv[i + 1];
    return def;
}

static void print_stats() {
    RelStats s = rel_stats();
    cout << "STATS packets_sent=" << s.packets_sent << " retransmissions=" << s.retransmissions
         << " acks_received=" << s.acks_received << " duplicates_dropped=" << s.duplicates_dropped
         << " sim_dropped=" << s.sim_dropped << endl;
}

int main(int argc, char** argv) {
    uint32_t id = atoi(arg(argc, argv, "--id", "1").c_str());
    uint16_t port = atoi(arg(argc, argv, "--port", "7001").c_str());
    string boot = arg(argc, argv, "--bootstrap");
    sim_set_loss(atof(arg(argc, argv, "--loss", "0").c_str()));
    int autoN = atoi(arg(argc, argv, "--auto", "0").c_str());
    int expect = atoi(arg(argc, argv, "--expect", "0").c_str());
    int linger = atoi(arg(argc, argv, "--linger", "5").c_str());

    if (!rel_start(id, port)) return 1;
    MemConfig cfg;
    if (!boot.empty()) {
        size_t c = boot.find(':');
        if (c == string::npos || !mem_make_addr(boot.substr(0, c).c_str(), atoi(boot.substr(c + 1).c_str()), cfg.bootstrap)) {
            cerr << "bad --bootstrap, use ip:port\n"; return 1;
        }
        cfg.use_bootstrap = true;
    }
    mem_set_on_peer_joined([](const PeerInfo& p) { cout << "EVENT joined " << p.id << endl; });
    mem_set_on_peer_left([](const PeerInfo& p, bool crashed) { cout << "EVENT left " << p.id << (crashed ? " crashed" : " left") << endl; });
    mem_start(cfg);
    chat_start();
    chat_set_callback([](uint32_t from, const string& text, bool priv) {
        cout << (priv ? "PRIVATE " : "CHAT ") << from << " " << text << endl;
    });
    cout << "READY id=" << id << " port=" << rel_local_port() << endl;

    if (autoN > 0) {
        if (!mem_wait_joined(20000)) { cout << "JOIN_FAILED" << endl; return 1; }
        auto t0 = chrono::steady_clock::now();
        while ((int)mem_peer_count() < expect && chrono::steady_clock::now() - t0 < chrono::seconds(20))
            this_thread::sleep_for(chrono::milliseconds(50));
        this_thread::sleep_for(chrono::milliseconds(500));
        cout << "SENDING peers=" << mem_peer_count() << endl;
        for (int i = 1; i <= autoN; i++) {
            chat_send("m" + to_string(id) + "-" + to_string(i));
            this_thread::sleep_for(chrono::milliseconds(10));
        }
        this_thread::sleep_for(chrono::seconds(linger));
        print_stats();
        mem_leave();
        rel_stop();
        return 0;
    }

    string line;
    while (getline(cin, line)) {
        if (line == "/quit") break;
        else if (line == "/peers") { for (auto& p : mem_alive_peers()) cout << "PEER " << p.id << " " << inet_ntoa(p.addr.sin_addr) << ":" << ntohs(p.addr.sin_port) << endl; cout << "PEERS " << mem_peer_count() << endl; }
        else if (line == "/stats") print_stats();
        else if (line.rfind("/msg ", 0) == 0) {
            istringstream ss(line.substr(5)); uint32_t to; ss >> to; string rest; getline(ss, rest);
            if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
            if (!chat_send_private(to, rest)) cout << "no such peer" << endl;
        }
        else if (!line.empty()) chat_send(line);
    }
    mem_leave();
    rel_stop();
    return 0;
}
