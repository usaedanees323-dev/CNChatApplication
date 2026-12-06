// membership.h - M3 peer discovery and membership (owner: Ayaan)
//  * mem_alive_peers() INCLUDES this peer itself and is sorted by id ascending, so every peer
//    computes the same list (file placement depends on this). For "everybody else", skip mem_self().
//  * Callbacks run on a membership thread; they must not block. They fire once per peer per event.
//  * mem_on_peer_joined / mem_on_peer_left ADD a callback: several modules register their own, all are called.
//  * Before a joined-callback fires, the peer's address is already registered with rel_add_peer().
//  * Before a left-callback fires, mem_is_alive(peer) already returns false.
//  * A peer reported unreachable by M2 is treated exactly like a peer that left.
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "reliable.h"

struct PeerInfo { PeerId id; Addr addr; std::string name; bool alive; };

bool                  mem_start(PeerId self, uint16_t port, const Addr* bootstrap, const std::string& name);
                      // bootstrap == nullptr: first peer of the group (or wait for others to JOIN)
PeerId                mem_self();
std::vector<PeerId>   mem_alive_peers();          // incl. self, sorted ascending
std::vector<PeerInfo> mem_peer_table();           // incl. self
bool                  mem_is_alive(PeerId id);
std::string           mem_name(PeerId id);        // for chat output; "peer<id>" if unknown
void                  mem_on_peer_joined(std::function<void(PeerId)> cb);
void                  mem_on_peer_left(std::function<void(PeerId)> cb);   // leave, crash or unreachable
void                  mem_leave();                // send LEAVE, stop threads
