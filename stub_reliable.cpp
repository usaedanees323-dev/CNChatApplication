// stub_reliable.cpp - TEST ONLY stand-in for M2: plain UDP, no ACKs/retransmission. Use --loss 0.
#include "reliable.h"
#include "loss_sim.h"
#include <atomic>
#include <map>
#include <mutex>
#include <thread>
#include <unistd.h>

static std::mutex g_m, g_send_m;
static std::map<PeerId, Addr> g_peers;
static std::map<PeerId, uint32_t> g_seq;
static std::multimap<uint8_t, RecvHandler> g_handlers;
static PeerId g_self = 0;
static int g_fd = -1;
static std::atomic<bool> g_run{false};
static RelStats g_stats;

static void recv_loop() {
    uint8_t buf[MAX_PACKET + 100];
    while (g_run) {
        sockaddr_in from{}; socklen_t fl = sizeof(from);
        int n = recvfrom(g_fd, buf, sizeof(buf), 0, (sockaddr*)&from, &fl);
        if (n < 0) continue;                                  // timeout
        Header h; const uint8_t* p = nullptr;
        if (parse_packet(buf, n, h, &p) != PARSE_OK) { g_stats.bad_packets++; continue; }
        if (sim_drop()) { g_stats.sim_dropped++; continue; }
        g_stats.packets_received++;
        std::vector<RecvHandler> hs;
        { std::lock_guard<std::mutex> l(g_m);
          auto r = g_handlers.equal_range(h.type); for (auto i = r.first; i != r.second; ++i) hs.push_back(i->second); }
        for (auto& f : hs) f(h, p, from);
    }
}

bool rel_start(PeerId self, uint16_t port) {
    g_self = self;
    g_fd = socket(AF_INET, SOCK_DGRAM, 0);
    int sz = 8 << 20; setsockopt(g_fd, SOL_SOCKET, SO_RCVBUF, &sz, sizeof(sz));
    timeval tv{0, 200000}; setsockopt(g_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    Addr a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = INADDR_ANY; a.sin_port = htons(port);
    if (bind(g_fd, (sockaddr*)&a, sizeof(a)) < 0) { perror("bind"); return false; }
    g_run = true; std::thread(recv_loop).detach();
    return true;
}
void rel_stop() { g_run = false; }
PeerId rel_self() { return g_self; }
void rel_add_peer(PeerId id, const Addr& a) { std::lock_guard<std::mutex> l(g_m); g_peers[id] = a; }
void rel_remove_peer(PeerId id) { std::lock_guard<std::mutex> l(g_m); g_peers.erase(id); }
void rel_reset_peer(PeerId) {}

static bool raw_send(const Addr& to, MsgType type, const void* pl, size_t len, uint8_t flags, uint32_t seq) {
    if (len > MAX_PAYLOAD) return false;
    Header h; h.type = type; h.flags = flags; h.sender_id = g_self; h.seq = seq;
    uint8_t pkt[MAX_PACKET]; size_t n = build_packet(pkt, h, pl, len);
    std::lock_guard<std::mutex> l(g_send_m);
    g_stats.packets_sent++;
    if (!sim_drop()) sendto(g_fd, pkt, n, 0, (const sockaddr*)&to, sizeof(to));
    else g_stats.sim_dropped++;
    usleep(120);                                              // pace the sender so the socket buffer does not overflow
    return true;
}
bool rel_send(PeerId to, MsgType type, const void* pl, size_t len, bool reliable, uint8_t flags) {
    Addr a; uint32_t seq = 0;
    { std::lock_guard<std::mutex> l(g_m); auto it = g_peers.find(to); if (it == g_peers.end()) return false;
      a = it->second; if (reliable) seq = ++g_seq[to]; }
    return raw_send(a, type, pl, len, flags | (reliable ? FLAG_RELIABLE : 0), seq);
}
bool rel_send_to_addr(const Addr& to, MsgType type, const void* pl, size_t len) { return raw_send(to, type, pl, len, 0, 0); }
void rel_add_handler(MsgType type, RecvHandler h) { std::lock_guard<std::mutex> l(g_m); g_handlers.emplace(type, h); }
void rel_set_unreachable_handler(PeerEventHandler) {}
RelStats rel_stats() { return g_stats; }
