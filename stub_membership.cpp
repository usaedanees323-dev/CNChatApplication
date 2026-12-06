// stub_membership.cpp - TEST ONLY stand-in for M3: static peer list + heartbeats (500 ms) + 3 s failure detector.
// A heartbeat from an unknown or dead peer (re)joins it, so a late 5th peer is discovered automatically.
#include "stub_net.h"
#include <algorithm>
#include <chrono>
#include <map>
#include <mutex>
#include <thread>

using Clock = std::chrono::steady_clock;
struct Rec { Addr a; std::string name; bool alive; Clock::time_point last; };
static std::mutex g_m;
static std::map<PeerId, Rec> g_tab;
static PeerId g_self = 0; static uint16_t g_port = 0;
static std::vector<std::function<void(PeerId)>> g_joined, g_left;

void stub_mem_add_static(PeerId id, const Addr& a) {
    std::lock_guard<std::mutex> l(g_m);
    g_tab[id] = Rec{a, "peer" + std::to_string(id), true, Clock::now()};
}

static void on_hb(const Header& h, const uint8_t* p, const Addr& from) {
    if (h.sender_id == g_self) return;
    ByteReader r(p, h.payload_len); uint16_t port = r.u16(); if (!r.ok()) return;
    Addr a = from; a.sin_port = htons(port);
    bool joined = false;
    { std::lock_guard<std::mutex> l(g_m);
      auto it = g_tab.find(h.sender_id);
      if (it == g_tab.end()) { g_tab[h.sender_id] = Rec{a, "peer" + std::to_string(h.sender_id), true, Clock::now()}; joined = true; }
      else { if (!it->second.alive) { it->second.alive = true; joined = true; } it->second.a = a; it->second.last = Clock::now(); } }
    if (joined) {
        rel_add_peer(h.sender_id, a);
        for (auto& cb : g_joined) cb(h.sender_id);
    }
}

bool mem_start(PeerId self, uint16_t port, const Addr*, const std::string& name) {
    g_self = self; g_port = port;
    { std::lock_guard<std::mutex> l(g_m); g_tab[self] = Rec{make_addr("127.0.0.1", port), name, true, Clock::now()};
      for (auto& kv : g_tab) if (kv.first != self) { kv.second.last = Clock::now(); rel_add_peer(kv.first, kv.second.a); } }
    rel_add_handler(MSG_HEARTBEAT, on_hb);
    std::thread([] {   // heartbeats
        while (true) {
            ByteWriter w; w.u16(g_port);
            std::vector<Addr> to;
            { std::lock_guard<std::mutex> l(g_m); for (auto& kv : g_tab) if (kv.first != g_self) to.push_back(kv.second.a); }
            for (auto& a : to) rel_send_to_addr(a, MSG_HEARTBEAT, w.data(), w.size());
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        } }).detach();
    std::thread([] {   // failure detector
        while (true) {
            std::vector<PeerId> dead;
            { std::lock_guard<std::mutex> l(g_m);
              for (auto& kv : g_tab) if (kv.first != g_self && kv.second.alive &&
                  Clock::now() - kv.second.last > std::chrono::milliseconds(3000)) { kv.second.alive = false; dead.push_back(kv.first); } }
            for (PeerId d : dead) { rel_remove_peer(d); for (auto& cb : g_left) cb(d); }
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        } }).detach();
    return true;
}
PeerId mem_self() { return g_self; }
std::vector<PeerId> mem_alive_peers() {
    std::lock_guard<std::mutex> l(g_m); std::vector<PeerId> v;
    for (auto& kv : g_tab) if (kv.second.alive) v.push_back(kv.first);   // std::map => sorted
    return v;
}
std::vector<PeerInfo> mem_peer_table() {
    std::lock_guard<std::mutex> l(g_m); std::vector<PeerInfo> v;
    for (auto& kv : g_tab) v.push_back({kv.first, kv.second.a, kv.second.name, kv.second.alive});
    return v;
}
bool mem_is_alive(PeerId id) {
    if (id == g_self) return true;
    std::lock_guard<std::mutex> l(g_m); auto it = g_tab.find(id); return it != g_tab.end() && it->second.alive;
}
std::string mem_name(PeerId id) { return "peer" + std::to_string(id); }
void mem_on_peer_joined(std::function<void(PeerId)> cb) { g_joined.push_back(cb); }
void mem_on_peer_left(std::function<void(PeerId)> cb)   { g_left.push_back(cb); }
void mem_leave() {}
