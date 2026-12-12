// glue.cpp - see glue.h (owner: Ayaan)
#include "glue.h"
#include <algorithm>
#include <mutex>

using namespace std;

namespace {
mutex g_m;
vector<PacketHandler> g_handlers[256];
bool g_installed[256] = {false};
vector<function<void(const PeerInfo&, bool)>> g_left;

void dispatch(const Header& h, const uint8_t* pl, const sockaddr_in& from) {
    vector<PacketHandler> copy;
    { lock_guard<mutex> lk(g_m); copy = g_handlers[h.type]; }
    for (auto& f : copy) f(h, pl, from);
}

void left_dispatch(const PeerInfo& p, bool crashed) {
    vector<function<void(const PeerInfo&, bool)>> copy;
    { lock_guard<mutex> lk(g_m); copy = g_left; }
    for (auto& f : copy) f(p, crashed);
}
}  // namespace

void glue_init() {
    {
        lock_guard<mutex> lk(g_m);
        g_left.clear();
        for (int i = 0; i < 256; i++) { g_handlers[i].clear(); g_installed[i] = false; }
    }
    mem_set_on_peer_left(left_dispatch);
}

void glue_add_handler(uint8_t type, PacketHandler h) {
    bool first;
    {
        lock_guard<mutex> lk(g_m);
        g_handlers[type].push_back(move(h));
        first = !g_installed[type];
        g_installed[type] = true;
    }
    if (first) rel_set_handler(type, dispatch);
}

void glue_on_peer_left(function<void(const PeerInfo&, bool)> cb) {
    lock_guard<mutex> lk(g_m);
    g_left.push_back(move(cb));
}

PeerId glue_self() { return rel_my_id(); }

vector<PeerId> glue_alive_ids() {
    vector<PeerId> v;
    for (auto& p : mem_alive_peers()) v.push_back(p.id);
    v.push_back(rel_my_id());
    sort(v.begin(), v.end());
    return v;
}

bool glue_is_alive(PeerId p) {
    if (p == rel_my_id()) return true;
    PeerInfo info;
    return mem_get_peer(p, info);
}
