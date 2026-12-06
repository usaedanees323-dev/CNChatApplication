// reliable.h - M2 reliable UDP layer (owner: Ayaan)
// Contract used by everyone else. Rules:
//  * Only packets sent with reliable=true consume a sequence number (per destination, starting at 1)
//    and are ACKed, de-duplicated, and delivered to handlers in seq order, once.
//  * Unreliable packets (HEARTBEAT, ACK, JOIN, JOIN_ACK) carry seq=0, are never ACKed, and are
//    delivered immediately. They may be lost.
//  * A reliable packet from a sender that was not registered with rel_add_peer() is dropped (no ACK).
//    Unreliable packets from unknown senders ARE delivered (needed for JOIN / JOIN_ACK).
//  * Handlers run on the receive thread: they must return quickly and never block. Queue work instead.
//  * Calls to rel_send() from handlers are allowed. If the 16-packet window to a peer is full,
//    rel_send() waits up to 2 s for space, then returns false.
//  * rel_remove_peer() deletes all state (seq counters, window, reorder buffer) for that peer, so a
//    peer that rejoins starts fresh. rel_reset_peer() does the same but keeps the address.
#pragma once
#include <cstdint>
#include <functional>
#include "payloads.h"

using RecvHandler = std::function<void(const Header& h, const uint8_t* payload, const Addr& from)>;
using PeerEventHandler = std::function<void(PeerId)>;

struct RelStats {
    uint64_t packets_sent = 0;      // every datagram handed to the socket (incl. retransmissions, ACKs)
    uint64_t data_sent = 0;         // first transmissions of packets that carry data
    uint64_t retransmissions = 0;
    uint64_t acks_sent = 0;
    uint64_t acks_received = 0;
    uint64_t packets_received = 0;  // valid packets accepted
    uint64_t duplicates_dropped = 0;
    uint64_t bad_packets = 0;       // failed parse_packet()
    uint64_t sim_dropped = 0;       // dropped by sim_drop()
};

bool     rel_start(PeerId self, uint16_t port);   // open + bind socket, start receive and timer threads
void     rel_stop();
PeerId   rel_self();

void     rel_add_peer(PeerId id, const Addr& addr);
void     rel_remove_peer(PeerId id);
void     rel_reset_peer(PeerId id);

// Send to a registered peer. 'flags' may contain FLAG_FIN; FLAG_RELIABLE/RETRANS are managed here.
// payload_len must be <= MAX_PAYLOAD. Returns false if the peer is unknown or the window stayed full.
bool     rel_send(PeerId to, MsgType type, const void* payload, size_t len, bool reliable, uint8_t flags = 0);

// One-shot unreliable send to a raw address (for JOIN to a bootstrap peer, JOIN_ACK to a newcomer).
bool     rel_send_to_addr(const Addr& to, MsgType type, const void* payload, size_t len);

// Several handlers may be registered for the same type; each is called, so a handler must
// ignore payloads that are not for it (e.g. CHUNK_DATA purpose).
void     rel_add_handler(MsgType type, RecvHandler handler);

// Called once when a reliable packet to 'peer' failed after 5 retries. Membership/downloader react.
void     rel_set_unreachable_handler(PeerEventHandler handler);

RelStats rel_stats();
