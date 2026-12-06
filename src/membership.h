// membership.h - M3: peer discovery and membership (owner: Ayaan)
//
// Keeps the list of alive peers with no central server.
//   Join:       new peer sends JOIN to a bootstrap peer (or broadcasts it on the LAN).
//               The answer (JOIN_ACK) carries the peer list; the newcomer then sends JOIN
//               to every peer it did not know. After that the bootstrap peer is not needed.
//   Alive:      every peer sends HEARTBEAT to all peers every second (any packet counts).
//   Crash:      no packet from a peer for dead_after_ms (5 s) -> it is removed.
//   Leave:      LEAVE message, peer is removed at once.
//   Repair:     every 2 s peers send PEER_LIST to each other, so a missed join is repaired.
//
// Call rel_start() first, then mem_start().
#pragma once
#include "reliable.h"
#include <functional>
#include <vector>

struct PeerInfo {
    uint32_t    id = 0;
    sockaddr_in addr{};
    int64_t     since_ms = 0;     // when we added it (steady clock)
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

// Convenience: fill sockaddr_in from "a.b.c.d" and port. Returns false if ip is bad.
bool mem_make_addr(const char* ip, uint16_t port, sockaddr_in& out);

// Set callbacks BEFORE mem_start. They are called from internal threads, outside any lock.
void mem_set_on_peer_joined(std::function<void(const PeerInfo&)> cb);
void mem_set_on_peer_left(std::function<void(const PeerInfo&, bool crashed)> cb);

bool mem_start(const MemConfig& cfg);

// Wait until the join handshake is done (first peer: true at once). false = no answer in time.
bool mem_wait_joined(int timeout_ms);

std::vector<PeerInfo> mem_alive_peers();          // all alive peers, without ourselves
bool                  mem_get_peer(uint32_t id, PeerInfo& out);
size_t                mem_peer_count();

// Graceful exit: tell everybody (LEAVE), wait a moment for ACKs, stop the threads.
void mem_leave();
// Stop the threads without telling anybody (acts like a crash).
void mem_stop();
