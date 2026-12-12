// reliable.cpp - M2: reliable UDP layer (owner: Ayaan). See reliable.h for the idea.
#include "reliable.h"
#include "loss_sim.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <map>
#include <mutex>
#include <random>
#include <thread>
#include <vector>
#include <sys/socket.h>
#include <unistd.h>

using namespace std;

namespace {

// ---- tuning numbers ----
constexpr uint32_t WINDOW       = 32;     // sender: max sequence range in flight per peer
constexpr uint32_t RECV_WINDOW  = 128;    // receiver: how far ahead we are willing to buffer
constexpr int      MAX_TRIES    = 8;      // after this many resends AND silence, give up
constexpr int64_t  INIT_RTO     = 200;    // ms, before we have measured any RTT
constexpr int64_t  MIN_RTO      = 40;     // ms
constexpr int64_t  MAX_RTO      = 300;    // ms, upper limit for the resend timer (no congestion control, so keep it small)
constexpr int      FAST_RETX    = 3;      // resend at once when this many LATER packets were ACKed first (like TCP fast retransmit)
constexpr int64_t  SILENCE_MS   = 4000;   // peer silent this long + MAX_TRIES resends = unreachable
constexpr size_t   MAX_QUEUE    = 100000; // packets waiting for window space, per peer

int64_t now_ms() {
    return chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
}

struct Out {                    // a reliable packet we sent (or want to send)
    Header h;
    vector<uint8_t> payload;
    int64_t sent_at = 0;
    int tries = 0;              // number of resends so far
    int skips = 0;              // how many later packets were ACKed while this one is still missing
    int64_t rto = INIT_RTO;
};
struct Held {                   // a packet that arrived early and waits for the gap to be filled
    Header h;
    vector<uint8_t> payload;
};
struct Peer {
    sockaddr_in addr{};
    int64_t last_heard = 0;
    // ---- sender side ----
    uint32_t next_seq = 1;
    map<uint32_t, Out> inflight;     // sent, waiting for ACK
    deque<Out> queue;                // not sent yet because the window is full
    double srtt = -1, rttvar = 0;    // RTT estimate (like TCP, RFC 6298)
    int64_t rto = INIT_RTO;
    // ---- receiver side ----
    uint8_t session = 0;             // session number of the remote peer (0 = not seen yet)
    uint32_t expected = 1;           // next sequence number we can deliver
    map<uint32_t, Held> held;
};
struct Delivery {
    Header h;
    vector<uint8_t> payload;
    sockaddr_in from;
    PacketHandler fn;
};

mutex                g_m;
map<uint32_t, Peer>  g_peers;
PacketHandler        g_handlers[256];
UnreachableHandler   g_unreach;
RelStats             g_st;
int                  g_fd = -1;
uint32_t             g_id = 0;
uint8_t              g_session = 1;
uint16_t             g_port = 0;
atomic<bool>         g_run{false};
thread               g_rx, g_tm;

void reset_peer(Peer& p) {
    p.next_seq = 1;
    p.inflight.clear();
    p.queue.clear();
    p.srtt = -1; p.rttvar = 0; p.rto = INIT_RTO;
    p.expected = 1;
    p.held.clear();
}

void raw_send(const sockaddr_in& to, const Header& h, const void* payload, size_t len) {
    uint8_t buf[MAX_PACKET];
    size_t n = build_packet(buf, h, payload, len);
    sendto(g_fd, buf, n, 0, (const sockaddr*)&to, sizeof(to));
    g_st.packets_sent++;
}

Header make_header(uint8_t type, uint8_t flags, uint32_t seq, uint32_t ack) {
    Header h;
    h.type = type; h.flags = flags; h.session = g_session;
    h.sender_id = g_id; h.seq = seq; h.ack = ack;
    return h;
}

void xmit(Peer& p, Out& o) {            // (re)send one reliable packet
    Header h = o.h;
    if (o.tries > 0) h.flags |= FLAG_RETRANS;
    raw_send(p.addr, h, o.payload.data(), o.payload.size());
}

bool can_send(const Peer& p, uint32_t seq) {
    return p.inflight.empty() || seq < p.inflight.begin()->first + WINDOW;
}

void pump(Peer& p) {                    // move queued packets into the window while there is room
    while (!p.queue.empty() && can_send(p, p.queue.front().h.seq)) {
        Out o = move(p.queue.front());
        p.queue.pop_front();
        o.sent_at = now_ms();
        o.rto = p.rto;
        o.tries = 0;
        xmit(p, o);
        uint32_t seq = o.h.seq;
        p.inflight.emplace(seq, move(o));
    }
}

void rtt_sample(Peer& p, double r) {
    if (p.srtt < 0) { p.srtt = r; p.rttvar = r / 2; }
    else { p.rttvar = 0.75 * p.rttvar + 0.25 * fabs(p.srtt - r); p.srtt = 0.875 * p.srtt + 0.125 * r; }
    int64_t rto = (int64_t)(p.srtt + max(4 * p.rttvar, 10.0));
    p.rto = min(max(rto, MIN_RTO), MAX_RTO);
}

// ---------------- receive thread ----------------
void rx_loop() {
    uint8_t buf[MAX_PACKET + 64];
    while (g_run) {
        sockaddr_in from{};
        socklen_t fl = sizeof(from);
        ssize_t n = recvfrom(g_fd, buf, sizeof(buf), 0, (sockaddr*)&from, &fl);
        if (n < 0) continue;                                   // timeout (so we can check g_run)

        if (sim_drop()) { lock_guard<mutex> lk(g_m); g_st.sim_dropped++; continue; }

        Header h; const uint8_t* pl = nullptr;
        if (parse_packet(buf, (size_t)n, h, &pl) != PARSE_OK) {
            lock_guard<mutex> lk(g_m); g_st.bad_packets++; continue;
        }
        if (h.sender_id == g_id) continue;                     // our own broadcast

        vector<Delivery> out;
        {
            lock_guard<mutex> lk(g_m);
            int64_t now = now_ms();
            Peer& p = g_peers[h.sender_id];
            p.addr = from;
            p.last_heard = now;
            // New session = the peer restarted. Forget all old sequence numbers.
            if (p.session != 0 && p.session != h.session) reset_peer(p);
            p.session = h.session;
            g_st.packets_received++;

            if (h.type == MSG_ACK) {                           // ---- ACK for something we sent ----
                g_st.acks_received++;
                auto it = p.inflight.find(h.ack);
                if (it != p.inflight.end()) {
                    if (it->second.tries == 0) rtt_sample(p, (double)(now - it->second.sent_at));   // Karn's rule
                    p.inflight.erase(it);
                    // Packets sent BEFORE the one just ACKed and still missing are probably lost.
                    for (auto& io : p.inflight) {
                        if (io.first >= h.ack) break;
                        Out& o = io.second;
                        if (++o.skips >= FAST_RETX && now - o.sent_at >= 5) {
                            o.tries++; o.skips = 0; o.sent_at = now;
                            g_st.retransmissions++;
                            xmit(p, o);
                        }
                    }
                    pump(p);
                }
                continue;
            }

            if (!(h.flags & FLAG_RELIABLE)) {                  // ---- unreliable: deliver at once ----
                out.push_back({h, vector<uint8_t>(pl, pl + h.payload_len), from, g_handlers[h.type]});
            } else {                                           // ---- reliable ----
                bool ack = false;
                if (h.seq < p.expected) {                      // already delivered: duplicate (our ACK was lost)
                    g_st.duplicates_dropped++;
                    ack = true;
                } else if (h.seq < p.expected + RECV_WINDOW) {
                    ack = true;
                    if (h.seq == p.expected) {
                        out.push_back({h, vector<uint8_t>(pl, pl + h.payload_len), from, g_handlers[h.type]});
                        p.expected++;
                        for (auto it = p.held.begin(); it != p.held.end() && it->first == p.expected; it = p.held.erase(it)) {
                            out.push_back({it->second.h, move(it->second.payload), from, g_handlers[it->second.h.type]});
                            p.expected++;
                        }
                    } else if (p.held.count(h.seq)) {
                        g_st.duplicates_dropped++;
                    } else {
                        p.held[h.seq] = {h, vector<uint8_t>(pl, pl + h.payload_len)};
                        g_st.out_of_order_buffered++;
                    }
                }                                              // else: too far ahead, ignore (no ACK)
                if (ack) {
                    raw_send(from, make_header(MSG_ACK, 0, 0, h.seq), nullptr, 0);
                    g_st.acks_sent++;
                }
            }
        }
        for (auto& d : out) if (d.fn) d.fn(d.h, d.payload.data(), d.from);
    }
}

// ---------------- timer thread: resend lost packets ----------------
void timer_loop() {
    while (g_run) {
        this_thread::sleep_for(chrono::milliseconds(10));
        vector<uint32_t> dead;
        UnreachableHandler cb;
        {
            lock_guard<mutex> lk(g_m);
            int64_t now = now_ms();
            for (auto& kv : g_peers) {
                Peer& p = kv.second;
                bool give_up = false;
                for (auto& io : p.inflight) {
                    Out& o = io.second;
                    if (now - o.sent_at < o.rto) continue;
                    if (o.tries >= MAX_TRIES && now - p.last_heard > SILENCE_MS) { give_up = true; break; }
                    o.tries++;
                    o.rto = min((int64_t)(o.rto * 1.5) + 1, MAX_RTO);   // gentle back-off
                    o.sent_at = now;
                    g_st.retransmissions++;
                    xmit(p, o);
                }
                if (give_up) {
                    p.inflight.clear(); p.queue.clear();
                    g_st.unreachable_events++;
                    dead.push_back(kv.first);
                }
            }
            cb = g_unreach;
        }
        if (cb) for (uint32_t id : dead) cb(id);
    }
}

}  // namespace

// ================= public API =================

bool rel_start(uint32_t my_id, uint16_t port) {
    if (g_run) return false;
    g_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (g_fd < 0) { perror("socket"); return false; }
    int on = 1;
    setsockopt(g_fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    setsockopt(g_fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on));
    timeval tv{0, 50000};                                      // 50 ms receive timeout
    setsockopt(g_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    sockaddr_in a{};
    a.sin_family = AF_INET; a.sin_addr.s_addr = INADDR_ANY; a.sin_port = htons(port);
    if (bind(g_fd, (sockaddr*)&a, sizeof(a)) < 0) { perror("bind"); close(g_fd); g_fd = -1; return false; }
    socklen_t al = sizeof(a);
    getsockname(g_fd, (sockaddr*)&a, &al);
    g_port = ntohs(a.sin_port);

    g_id = my_id;
    random_device rd;
    g_session = (uint8_t)(1 + rd() % 255);                     // 1..255, never 0
    { lock_guard<mutex> lk(g_m); g_peers.clear(); g_st = RelStats(); }
    g_run = true;
    g_rx = thread(rx_loop);
    g_tm = thread(timer_loop);
    return true;
}

void rel_stop() {
    if (!g_run) return;
    g_run = false;
    if (g_rx.joinable()) g_rx.join();
    if (g_tm.joinable()) g_tm.join();
    close(g_fd); g_fd = -1;
    lock_guard<mutex> lk(g_m);
    g_peers.clear();
    for (auto& h : g_handlers) h = nullptr;
    g_unreach = nullptr;
}

uint32_t rel_my_id()      { return g_id; }
uint16_t rel_local_port() { return g_port; }

void rel_add_peer(uint32_t id, const sockaddr_in& addr) {
    lock_guard<mutex> lk(g_m);
    auto it = g_peers.find(id);
    if (it == g_peers.end()) {
        Peer& p = g_peers[id];
        p.addr = addr;
        p.last_heard = now_ms();
    } else {
        it->second.addr = addr;
    }
}

void rel_remove_peer(uint32_t id) {
    lock_guard<mutex> lk(g_m);
    g_peers.erase(id);
}

bool rel_send(uint32_t peer_id, uint8_t type, const void* payload, size_t len, bool reliable, uint8_t flags) {
    if (len > MAX_PAYLOAD || (len && !payload)) return false;
    lock_guard<mutex> lk(g_m);
    auto it = g_peers.find(peer_id);
    if (it == g_peers.end()) return false;
    Peer& p = it->second;
    if (!reliable) {
        raw_send(p.addr, make_header(type, 0, 0, 0), payload, len);
        return true;
    }
    if (p.queue.size() >= MAX_QUEUE) return false;
    Out o;
    o.h = make_header(type, FLAG_RELIABLE | flags, p.next_seq++, 0);
    if (len) o.payload.assign((const uint8_t*)payload, (const uint8_t*)payload + len);
    p.queue.push_back(move(o));
    g_st.reliable_sent++;
    pump(p);
    return true;
}

bool rel_send_to(const sockaddr_in& addr, uint8_t type, const void* payload, size_t len) {
    if (len > MAX_PAYLOAD || (len && !payload) || g_fd < 0) return false;
    lock_guard<mutex> lk(g_m);
    raw_send(addr, make_header(type, 0, 0, 0), payload, len);
    return true;
}

void rel_set_handler(uint8_t type, PacketHandler h) {
    lock_guard<mutex> lk(g_m);
    g_handlers[type] = move(h);
}

void rel_set_unreachable_handler(UnreachableHandler h) {
    lock_guard<mutex> lk(g_m);
    g_unreach = move(h);
}

int64_t rel_ms_since_heard(uint32_t peer_id) {
    lock_guard<mutex> lk(g_m);
    auto it = g_peers.find(peer_id);
    if (it == g_peers.end()) return -1;
    return now_ms() - it->second.last_heard;
}

size_t rel_pending_count() {
    lock_guard<mutex> lk(g_m);
    size_t n = 0;
    for (auto& kv : g_peers) n += kv.second.inflight.size() + kv.second.queue.size();
    return n;
}

size_t rel_pending_count(uint32_t peer_id) {
    lock_guard<mutex> lk(g_m);
    auto it = g_peers.find(peer_id);
    return it == g_peers.end() ? 0 : it->second.inflight.size() + it->second.queue.size();
}

RelStats rel_stats() {
    lock_guard<mutex> lk(g_m);
    return g_st;
}
