// rereplication.cpp - M7 (bonus) keep every chunk at >= 2 alive copies (owner: Usaed)
#include "rereplication.h"
#include "file_store.h"
#include "log.h"
#include <algorithm>
#include <thread>

namespace {

// Runs on its own thread (the membership callback must not block).
void repair(PeerId gone) {
    PeerId self = glue_self();
    std::vector<PeerId> alive = glue_alive_ids();
    size_t fixed = 0, lost = 0;
    for (const Manifest& m : fs_list()) {
        for (uint32_t c = 0; c < m.chunk_count; c++) {
            std::vector<PeerId> holders = fs_holders(m.id, c);          // alive holders, sorted
            if (holders.size() >= 2) continue;
            if (holders.empty()) { lost++; ULOG("[rereplicate] chunk " << c << " of '" << m.name << "' has NO alive copy"); continue; }
            if (holders.front() != self) continue;                      // the lowest-id holder does the copying
            std::vector<PeerId> candidates;
            for (PeerId p : alive) if (std::find(holders.begin(), holders.end(), p) == holders.end()) candidates.push_back(p);
            if (candidates.empty()) continue;
            PeerId target = candidates[c % candidates.size()];           // spread the new copies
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
    glue_on_peer_left([](const PeerInfo& p, bool) { PeerId gone = p.id; std::thread(repair, gone).detach(); });
}
