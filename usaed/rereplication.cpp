// rereplication.cpp - when a peer leaves, copy its chunks so every chunk has 2 alive copies again (Usaed)
#include "rereplication.h"
#include "file_store.h"
#include "log.h"
#include <algorithm>
#include <thread>

namespace {

// runs on its own thread because the membership callback must not block
void repair(PeerId gone) {
    PeerId self = rel_my_id();
    std::vector<PeerId> alive = mem_group_ids();
    size_t fixed = 0, lost = 0;
    for (const Manifest& m : fs_list()) {
        for (uint32_t c = 0; c < m.chunk_count; c++) {
            std::vector<PeerId> holders = fs_holders(m.id, c);
            if (holders.size() >= 2) continue;
            if (holders.empty()) { lost++; ULOG("[rereplicate] chunk " << c << " of '" << m.name << "' has NO alive copy"); continue; }
            if (holders.front() != self) continue;                      // only the lowest-id holder copies
            std::vector<PeerId> candidates;
            for (PeerId p : alive) if (std::find(holders.begin(), holders.end(), p) == holders.end()) candidates.push_back(p);
            if (candidates.empty()) continue;
            PeerId target = candidates[c % candidates.size()];
            if (fs_send_chunk(target, m.id, c, CD_REPLICATE)) {
                fs_add_holder(m.id, c, target);
                fs_announce_holders(m.id, c);
                fixed++;
                ULOG("[rereplicate] chunk " << c << " of '" << m.name << "' copied to peer " << target);
            } else {
                ULOG("[rereplicate] could not copy chunk " << c << " of '" << m.name << "' to peer " << target);
            }
        }
    }
    if (fixed || lost) ULOG("[rereplicate] after peer " << gone << " left: " << fixed << " chunk(s) re-copied, " << lost << " lost");
}

} // namespace

void rr_start() {
    mem_add_on_peer_left([](const PeerInfo& p, bool) { PeerId gone = p.id; std::thread(repair, gone).detach(); });
}
