// membership.h - M3: peer discovery and membership (Ayaan)
// No server. Join: send JOIN to a bootstrap peer (or broadcast), get the peer list back in JOIN_ACK and
// JOIN every peer on it. Alive: HEARTBEAT every second. Crash: 5 s without any packet. Leave: LEAVE message.
// PEER_LIST gossip every 2 s repairs missed joins. Call rel_start() first, then mem_start().
#pragma once
#include "reliable.h"
#include <functional>
#include <vector>

struct PeerInfo {
    uint32_t    id = 0;
    sockaddr_in addr{};
    int64_t     since_ms = 0;     // when we added it
};

struct MemConfig {
    bool        use_bootstrap = false;     // join through one known peer
    sockaddr_in bootstrap{};
    bool        use_broadcast = false;     // join by LAN broadcast to broadcast_port
    uint16_t    broadcast_port = 5000;
    int         heartbeat_ms = 1000;
    int         dead_after_ms = 5000;
    int         gossip_ms = 2000;
};

bool mem_make_addr(const char* ip, uint16_t port, sockaddr_in& out);

// Set the callbacks before mem_start. set replaces, add appends (several modules want "peer left").
void mem_set_on_peer_joined(std::function<void(const PeerInfo&)> cb);
void mem_set_on_peer_left(std::function<void(const PeerInfo&, bool crashed)> cb);
void mem_add_on_peer_left(std::function<void(const PeerInfo&, bool crashed)> cb);

bool mem_start(const MemConfig& cfg);

// Waits for the join handshake. The first peer returns true at once, false = nobody answered.
bool mem_wait_joined(int timeout_ms);

std::vector<PeerInfo> mem_alive_peers();          // all alive peers, without ourselves
bool                  mem_get_peer(uint32_t id, PeerInfo& out);
bool                  mem_is_alive(uint32_t id);           // false for ourselves
std::vector<uint32_t> mem_group_ids();                     // alive peers including ourselves, sorted
size_t                mem_peer_count();

void mem_leave();     // tell everybody (LEAVE), then stop
void mem_stop();      // stop without telling anybody (looks like a crash)
