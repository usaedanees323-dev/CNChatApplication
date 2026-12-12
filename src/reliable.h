// reliable.h - M2: reliable UDP layer (owner: Ayaan)
//
// Gives the upper layers TCP-like behaviour on top of UDP:
//   * every reliable packet has a sequence number and must be ACKed
//   * lost packets are resent after a timeout (timeout follows the measured RTT)
//   * duplicates are removed, and packets are handed up IN ORDER per sender
//   * a sliding window limits how many packets are in flight (no congestion control)
//
// Method used: "selective repeat" - the receiver ACKs every packet one by one and
// keeps early packets in a buffer until the gap before them is filled.
//
// Handlers run on the receive thread. Keep them short; do not block in them.
#pragma once
#include "protocol.h"
#include <functional>
#include <netinet/in.h>

struct RelStats {
    uint64_t packets_sent = 0;        // every UDP packet we sent (data, ACK, resend, heartbeat...)
    uint64_t reliable_sent = 0;       // reliable data packets sent for the first time
    uint64_t retransmissions = 0;     // resends after a timeout
    uint64_t acks_sent = 0;
    uint64_t acks_received = 0;
    uint64_t packets_received = 0;    // valid packets that were not thrown away by the loss simulator
    uint64_t duplicates_dropped = 0;
    uint64_t out_of_order_buffered = 0;
    uint64_t bad_packets = 0;         // failed parse_packet (bad checksum, length, version)
    uint64_t sim_dropped = 0;         // thrown away by sim_drop()
    uint64_t unreachable_events = 0;
};

// from = address the packet came from. payload is only valid during the call.
using PacketHandler      = std::function<void(const Header& h, const uint8_t* payload, const sockaddr_in& from)>;
using UnreachableHandler = std::function<void(uint32_t peer_id)>;

// Open the UDP socket and start the receive + timer threads. port 0 = pick a free port.
bool     rel_start(uint32_t my_id, uint16_t port);
void     rel_stop();
uint32_t rel_my_id();
uint16_t rel_local_port();

// Tell the layer where a peer lives. (Packets from unknown peers are also learned automatically.)
void rel_add_peer(uint32_t id, const sockaddr_in& addr);
// Forget a peer: its unsent/unACKed packets and all sequence state are dropped.
void rel_remove_peer(uint32_t id);

// Send to a known peer. reliable=true -> sequence number + ACK + resend.
// reliable=false -> one plain UDP packet (heartbeats). Returns false if the peer is unknown,
// the payload is too big (> MAX_PAYLOAD) or too many packets are already queued.
// flags: extra header flags for a reliable packet (for example FLAG_FIN = last piece of a chunk).
bool rel_send(uint32_t peer_id, uint8_t type, const void* payload, size_t len, bool reliable = true, uint8_t flags = 0);

// One unreliable packet to any address (JOIN to a bootstrap peer, LAN broadcast).
bool rel_send_to(const sockaddr_in& addr, uint8_t type, const void* payload, size_t len);

// One handler per message type. ACK packets are handled inside this layer and never delivered.
void rel_set_handler(uint8_t type, PacketHandler h);

// Called when a peer has not answered for a long time (resends failed and it sent nothing for 4 s).
void rel_set_unreachable_handler(UnreachableHandler h);

// Milliseconds since ANY packet was last received from this peer. -1 = peer unknown.
int64_t  rel_ms_since_heard(uint32_t peer_id);

// Number of reliable packets that are still waiting for an ACK (in flight or queued).
size_t   rel_pending_count();
// Same, for one peer.
size_t   rel_pending_count(uint32_t peer_id);

RelStats rel_stats();
