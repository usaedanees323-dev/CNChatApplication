// glue.h - small helpers that connect the file modules (M5-M7) to reliable (M2) and membership (M3)
// (owner: Ayaan)
//
//   * reliable.h allows ONE handler per message type. CHUNK_DATA is needed by both the file store
//     and the downloader, so glue_add_handler() keeps a list of handlers and calls all of them.
//   * membership.h has ONE "peer left" callback. main, the file store and re-replication all want it,
//     so glue_on_peer_left() keeps a list. Call glue_init() once, BEFORE mem_start().
//   * the file modules think in plain peer ids and count themselves as a peer, so glue_alive_ids()
//     returns all alive peers INCLUDING ourselves, sorted.
#pragma once
#include "membership.h"
#include "payloads.h"
#include <functional>
#include <vector>

void                glue_init();
void                glue_add_handler(uint8_t type, PacketHandler h);
void                glue_on_peer_left(std::function<void(const PeerInfo&, bool crashed)> cb);
PeerId              glue_self();
std::vector<PeerId> glue_alive_ids();
bool                glue_is_alive(PeerId p);        // true for ourselves too
