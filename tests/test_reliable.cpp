// test_reliable.cpp - tests M2 (reliable layer) with two processes and fake packet loss.
// Usage:
//   ./test_reliable recv <my_id> <my_port> <loss>  <count>
//   ./test_reliable send <my_id> <my_port> <peer_id> <peer_port> <loss> <count> [payload_bytes]
// The sender sends <count> numbered reliable packets; the receiver checks that every number
// arrives exactly once and in order, then prints PASS or FAIL.
#include "reliable.h"
#include "loss_sim.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <thread>
using namespace std;

int main(int argc, char** argv) {
    if (argc < 6) { cerr << "see usage at top of test_reliable.cpp\n"; return 2; }
    string role = argv[1];
    uint32_t id = atoi(argv[2]);
    uint16_t port = atoi(argv[3]);
    if (!rel_start(id, port)) return 2;

    if (role == "recv") {
        double loss = atof(argv[4]); int count = atoi(argv[5]);
        sim_set_loss(loss);
        static int expected = 0, errors = 0, got = 0;
        rel_set_handler(MSG_CHAT, [&](const Header&, const uint8_t* pl, const sockaddr_in&) {
            uint32_t v; memcpy(&v, pl, 4); v = ntohl(v);
            if ((int)v != expected) { errors++; cout << "ERROR: expected " << expected << " got " << v << endl; }
            expected = (int)v + 1; got++;
        });
        auto t0 = chrono::steady_clock::now();
        while (got < count && chrono::steady_clock::now() - t0 < chrono::seconds(60)) this_thread::sleep_for(chrono::milliseconds(20));
        this_thread::sleep_for(chrono::milliseconds(800));       // let duplicates (if any) arrive
        RelStats s = rel_stats();
        double secs = chrono::duration<double>(chrono::steady_clock::now() - t0).count();
        cout << "RECV got=" << got << "/" << count << " errors=" << errors << " dup_dropped=" << s.duplicates_dropped
             << " ooo_buffered=" << s.out_of_order_buffered << " sim_dropped=" << s.sim_dropped
             << " time=" << secs << "s" << endl;
        cout << ((got == count && errors == 0) ? "PASS" : "FAIL") << endl;
        rel_stop();
        return (got == count && errors == 0) ? 0 : 1;
    }

    // sender
    if (argc < 8) return 2;
    uint32_t pid = atoi(argv[4]); uint16_t pport = atoi(argv[5]);
    double loss = atof(argv[6]); int count = atoi(argv[7]);
    int plen = argc > 8 ? atoi(argv[8]) : 4;
    if (plen < 4) plen = 4;
    sim_set_loss(loss);
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(pport); inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    rel_add_peer(pid, a);
    this_thread::sleep_for(chrono::milliseconds(500));           // let the receiver start
    auto t0 = chrono::steady_clock::now();
    vector<uint8_t> buf(plen, 0xAB);
    for (int i = 0; i < count; i++) {
        uint32_t v = htonl(i); memcpy(buf.data(), &v, 4);
        while (!rel_send(pid, MSG_CHAT, buf.data(), buf.size())) this_thread::sleep_for(chrono::milliseconds(1));
        if (rel_pending_count() > 2000) this_thread::sleep_for(chrono::milliseconds(2));
    }
    while (rel_pending_count() > 0 && chrono::steady_clock::now() - t0 < chrono::seconds(60)) this_thread::sleep_for(chrono::milliseconds(10));
    double secs = chrono::duration<double>(chrono::steady_clock::now() - t0).count();
    RelStats s = rel_stats();
    cout << "SEND count=" << count << " retransmissions=" << s.retransmissions << " packets_sent=" << s.packets_sent
         << " acks_received=" << s.acks_received << " unreachable=" << s.unreachable_events
         << " pending_at_end=" << rel_pending_count() << " time=" << secs << "s" << endl;
    rel_stop();
    return 0;
}
