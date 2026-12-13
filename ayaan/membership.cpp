// membership.cpp - M3: membership (Ayaan). See membership.h.
#include "membership.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
#include <arpa/inet.h>

using namespace std;

namespace {

mutex                 g_m;
map<uint32_t, PeerInfo> g_table;          // alive peers, not ourselves
map<uint32_t, int64_t>  g_left_until;     // peers that sent LEAVE: ignore their late packets for 3 s
MemConfig             g_cfg;
atomic<bool>          g_run{false};
atomic<bool>          g_joined{false};
thread                g_th;
function<void(const PeerInfo&)>       g_on_join;
function<void(const PeerInfo&, bool)> g_on_left;

int64_t now_ms() {
    return chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
}

// PEER_LIST payload: count u8, then count * (id u32, ip 4 bytes, port u16), big-endian
constexpr size_t ENTRY_SIZE = 10;
constexpr size_t MAX_LIST = (MAX_PAYLOAD - 1) / ENTRY_SIZE;

vector<uint8_t> encode_list(uint32_t skip_id) {
    vector<uint8_t> out(1, 0);
    lock_guard<mutex> lk(g_m);
    for (auto& kv : g_table) {
        if (kv.first == skip_id || out[0] >= MAX_LIST) continue;
        uint8_t e[ENTRY_SIZE];
        uint32_t id = htonl(kv.first);
        memcpy(e, &id, 4);
        memcpy(e + 4, &kv.second.addr.sin_addr.s_addr, 4);     // already in network order
        memcpy(e + 8, &kv.second.addr.sin_port, 2);            // already in network order
        out.insert(out.end(), e, e + ENTRY_SIZE);
        out[0]++;
    }
    return out;
}

struct Entry { uint32_t id; sockaddr_in addr; };
vector<Entry> decode_list(const uint8_t* pl, size_t len) {
    vector<Entry> v;
    if (len < 1) return v;
    size_t count = pl[0];
    for (size_t i = 0; i < count && 1 + (i + 1) * ENTRY_SIZE <= len; i++) {
        const uint8_t* e = pl + 1 + i * ENTRY_SIZE;
        Entry en{};
        uint32_t id; memcpy(&id, e, 4);
        en.id = ntohl(id);
        en.addr.sin_family = AF_INET;
        memcpy(&en.addr.sin_addr.s_addr, e + 4, 4);
        memcpy(&en.addr.sin_port, e + 8, 2);
        v.push_back(en);
    }
    return v;
}

// adds a peer or refreshes its address, returns true if it is new
bool add_or_refresh(uint32_t id, const sockaddr_in& addr) {
    rel_add_peer(id, addr);
    PeerInfo info;
    bool added = false;
    {
        lock_guard<mutex> lk(g_m);
        auto it = g_table.find(id);
        if (it == g_table.end()) {
            info.id = id; info.addr = addr; info.since_ms = now_ms();
            g_table[id] = info;
            added = true;
        } else {
            it->second.addr = addr;
        }
    }
    if (added && g_on_join) g_on_join(info);
    return added;
}

void remove_peer(uint32_t id, bool crashed) {
    PeerInfo info;
    function<void(const PeerInfo&, bool)> cb;
    {
        lock_guard<mutex> lk(g_m);
        auto it = g_table.find(id);
        if (it == g_table.end()) return;
        info = it->second;
        g_table.erase(it);
        if (!crashed) g_left_until[id] = now_ms() + 3000;
        cb = g_on_left;
    }
    rel_remove_peer(id);
    if (cb) cb(info, crashed);
}

bool recently_left(uint32_t id) {
    lock_guard<mutex> lk(g_m);
    auto it = g_left_until.find(id);
    return it != g_left_until.end() && it->second > now_ms();
}

bool is_known(uint32_t id) {
    lock_guard<mutex> lk(g_m);
    return g_table.count(id) > 0;
}

void send_join(const sockaddr_in& to) { rel_send_to(to, MSG_JOIN, nullptr, 0); }

// JOIN every unknown peer on the list. It becomes a member only when it answers,
// so dead peers on a stale list stay out.
void merge_list(const vector<Entry>& list) {
    for (auto& e : list) {
        if (e.id == rel_my_id() || is_known(e.id) || recently_left(e.id)) continue;
        send_join(e.addr);
    }
}

void send_join_ack(uint32_t to_id) {
    vector<uint8_t> pl = encode_list(to_id);
    rel_send(to_id, MSG_JOIN_ACK, pl.data(), pl.size(), true);
}

// message handlers
void on_join(const Header& h, const uint8_t*, const sockaddr_in& from) {
    if (h.sender_id == rel_my_id()) return;
    add_or_refresh(h.sender_id, from);
    send_join_ack(h.sender_id);          // a repeated JOIN just gets another answer
}

void on_join_ack(const Header& h, const uint8_t* pl, const sockaddr_in& from) {
    add_or_refresh(h.sender_id, from);
    g_joined = true;
    merge_list(decode_list(pl, h.payload_len));
}

void on_peer_list(const Header& h, const uint8_t* pl, const sockaddr_in& from) {
    if (!is_known(h.sender_id) && !recently_left(h.sender_id)) send_join(from);
    merge_list(decode_list(pl, h.payload_len));
}

void on_heartbeat(const Header& h, const uint8_t*, const sockaddr_in& from) {
    // the reliable layer already notes that the peer is alive; a heartbeat from an unknown peer restarts the join
    if (!is_known(h.sender_id) && !recently_left(h.sender_id)) send_join(from);
}

void on_leave(const Header& h, const uint8_t*, const sockaddr_in&) {
    remove_peer(h.sender_id, false);
}

// background thread
void worker() {
    int64_t last_hb = 0, last_gossip = 0, last_join = 0;
    int join_tries = 0;
    while (g_run) {
        this_thread::sleep_for(chrono::milliseconds(50));
        int64_t now = now_ms();

        // 1. join attempts (JOIN is unreliable, so repeat it every second)
        if (!g_joined && now - last_join >= 1000) {
            last_join = now;
            join_tries++;
            if (g_cfg.use_bootstrap) {
                send_join(g_cfg.bootstrap);
                if (join_tries > 15) { fprintf(stderr, "membership: bootstrap peer did not answer\n"); g_run = false; break; }
            } else if (g_cfg.use_broadcast) {
                sockaddr_in b{};
                b.sin_family = AF_INET; b.sin_port = htons(g_cfg.broadcast_port);
                b.sin_addr.s_addr = htonl(INADDR_BROADCAST);
                send_join(b);
                if (join_tries >= 3) g_joined = true;      // nobody answered: we are the first peer
            }
        }

        // 2. heartbeats
        if (now - last_hb >= g_cfg.heartbeat_ms) {
            last_hb = now;
            for (auto& p : mem_alive_peers()) rel_send(p.id, MSG_HEARTBEAT, nullptr, 0, false);
        }

        // 3. peer-list gossip
        if (now - last_gossip >= g_cfg.gossip_ms) {
            last_gossip = now;
            for (auto& p : mem_alive_peers()) {
                vector<uint8_t> pl = encode_list(p.id);
                rel_send(p.id, MSG_PEER_LIST, pl.data(), pl.size(), false);
            }
        }

        // 4. failure detector: silent for too long = crashed
        for (auto& p : mem_alive_peers()) {
            int64_t silent = rel_ms_since_heard(p.id);
            if (silent > g_cfg.dead_after_ms) remove_peer(p.id, true);
        }
    }
}

}  // namespace

bool mem_make_addr(const char* ip, uint16_t port, sockaddr_in& out) {
    memset(&out, 0, sizeof(out));
    out.sin_family = AF_INET;
    out.sin_port = htons(port);
    return inet_pton(AF_INET, ip, &out.sin_addr) == 1;
}

void mem_set_on_peer_joined(function<void(const PeerInfo&)> cb) { g_on_join = move(cb); }
void mem_set_on_peer_left(function<void(const PeerInfo&, bool)> cb) {
    lock_guard<mutex> lk(g_m);
    g_on_left = move(cb);
}

void mem_add_on_peer_left(function<void(const PeerInfo&, bool)> cb) {
    lock_guard<mutex> lk(g_m);
    if (!g_on_left) { g_on_left = move(cb); return; }
    auto old = g_on_left;
    g_on_left = [old, cb](const PeerInfo& p, bool crashed) { old(p, crashed); cb(p, crashed); };
}

bool mem_start(const MemConfig& cfg) {
    if (g_run) return false;
    g_cfg = cfg;
    { lock_guard<mutex> lk(g_m); g_table.clear(); g_left_until.clear(); }
    g_joined = !(cfg.use_bootstrap || cfg.use_broadcast);     // nobody to ask: we are the first peer
    rel_set_handler(MSG_JOIN, on_join);
    rel_set_handler(MSG_JOIN_ACK, on_join_ack);
    rel_set_handler(MSG_PEER_LIST, on_peer_list);
    rel_set_handler(MSG_HEARTBEAT, on_heartbeat);
    rel_set_handler(MSG_LEAVE, on_leave);
    rel_set_unreachable_handler([](uint32_t id) { remove_peer(id, true); });
    g_run = true;
    g_th = thread(worker);
    return true;
}

bool mem_wait_joined(int timeout_ms) {
    int64_t end = now_ms() + timeout_ms;
    while (!g_joined && g_run && now_ms() < end) this_thread::sleep_for(chrono::milliseconds(20));
    return g_joined;
}

vector<PeerInfo> mem_alive_peers() {
    lock_guard<mutex> lk(g_m);
    vector<PeerInfo> v;
    for (auto& kv : g_table) v.push_back(kv.second);
    return v;
}

bool mem_get_peer(uint32_t id, PeerInfo& out) {
    lock_guard<mutex> lk(g_m);
    auto it = g_table.find(id);
    if (it == g_table.end()) return false;
    out = it->second;
    return true;
}

bool mem_is_alive(uint32_t id) {
    lock_guard<mutex> lk(g_m);
    return g_table.count(id) > 0;
}

vector<uint32_t> mem_group_ids() {
    vector<uint32_t> v;
    {
        lock_guard<mutex> lk(g_m);
        for (auto& kv : g_table) v.push_back(kv.first);     // map is already sorted by id
    }
    v.push_back(rel_my_id());
    sort(v.begin(), v.end());
    return v;
}

size_t mem_peer_count() {
    lock_guard<mutex> lk(g_m);
    return g_table.size();
}

void mem_stop() {
    if (!g_run && !g_th.joinable()) return;
    g_run = false;
    if (g_th.joinable()) g_th.join();
}

void mem_leave() {
    for (auto& p : mem_alive_peers()) rel_send(p.id, MSG_LEAVE, nullptr, 0, true);
    int64_t end = now_ms() + 600;                      // give the LEAVE packets time to be ACKed
    while (rel_pending_count() > 0 && now_ms() < end) this_thread::sleep_for(chrono::milliseconds(10));
    mem_stop();
}
