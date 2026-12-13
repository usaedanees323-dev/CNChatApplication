// reliable.h - M2: reliable UDP (Ayaan)
// TCP-like behaviour on top of UDP: sequence numbers, ACKs, resend after a timeout,
// no duplicates, in-order delivery and a sliding window. Method: selective repeat.
// Handlers run on the receive thread, so keep them short.
#pragma once
#include "protocol.h"
#include <functional>
#include <netinet/in.h>

struct RelStats {
    uint64_t packets_sent = 0;
    uint64_t reliable_sent = 0;        // reliable packets, first transmission only
    uint64_t retransmissions = 0;
    uint64_t acks_sent = 0;
    uint64_t acks_received = 0;
    uint64_t packets_received = 0;
    uint64_t duplicates_dropped = 0;
    uint64_t out_of_order_buffered = 0;
    uint64_t bad_packets = 0;          // wrong checksum, length or version
    uint64_t sim_dropped = 0;          // thrown away by the loss simulator
    uint64_t unreachable_events = 0;
};

using PacketHandler      = std::function<void(const Header& h, const uint8_t* payload, const sockaddr_in& from)>;
using UnreachableHandler = std::function<void(uint32_t peer_id)>;

bool     rel_start(uint32_t my_id, uint16_t port);     // port 0 = any free port
void     rel_stop();
uint32_t rel_my_id();
uint16_t rel_local_port();

void rel_add_peer(uint32_t id, const sockaddr_in& addr);
void rel_remove_peer(uint32_t id);                     // forgets its queued packets and sequence numbers

// reliable = true: sequence number, ACK and resend. false: one plain UDP packet (heartbeats).
// Returns false if the peer is unknown, the payload is too big or too many packets are queued.
bool rel_send(uint32_t peer_id, uint8_t type, const void* payload, size_t len, bool reliable = true, uint8_t flags = 0);
bool rel_send_to(const sockaddr_in& addr, uint8_t type, const void* payload, size_t len);   // unreliable, any address

// One handler list per message type. set replaces it, add appends (all handlers are called).
void rel_set_handler(uint8_t type, PacketHandler h);
void rel_add_handler(uint8_t type, PacketHandler h);

// Called when a peer stops answering (8 resends and 4 s of silence).
void rel_set_unreachable_handler(UnreachableHandler h);

int64_t  rel_ms_since_heard(uint32_t peer_id);         // -1 = unknown peer
size_t   rel_pending_count();                          // packets still waiting for an ACK
size_t   rel_pending_count(uint32_t peer_id);
RelStats rel_stats();
