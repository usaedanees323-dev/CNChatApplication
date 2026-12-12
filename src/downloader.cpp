// downloader.cpp - M6 multi-source download with fault tolerance (owner: Usaed)
#include "downloader.h"
#include "log.h"
#include "sha256.h"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <tuple>

namespace fsys = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {

constexpr int IDLE_TIMEOUT_MS = 6000;      // no new piece for this long => try another peer

bool peer_alive(PeerId p) { return p == glue_self() || glue_is_alive(p); }
uint32_t pieces_for(uint32_t len) { return (len + PIECE_SIZE - 1) / PIECE_SIZE; }

// ---------------------------------------------------------------- reply collection
struct Pending {
    uint16_t count = 0, have = 0;
    std::vector<std::vector<uint8_t>> pieces;
    std::vector<bool> got;
    bool done = false, not_found = false;
    Clock::time_point last = Clock::now();
};
using Key = std::tuple<PeerId, FileId, uint32_t>;
std::mutex g_pm;
std::condition_variable g_pcv;
std::map<Key, Pending> g_pending;

void on_chunk_data(const Header& h, const uint8_t* p, const Addr&) {
    ByteReader r(p, h.payload_len);
    uint8_t purpose = r.u8(); FileId f = r.u32(); uint32_t c = r.u32();
    uint16_t idx = r.u16(), cnt = r.u16();
    if (!r.ok()) return;
    if (purpose != CD_REPLY && purpose != CD_NOT_FOUND) return;      // store/replicate pushes belong to M5
    std::lock_guard<std::mutex> lk(g_pm);
    auto it = g_pending.find(std::make_tuple((PeerId)h.sender_id, f, c));
    if (it == g_pending.end()) return;                               // late or unwanted
    Pending& pd = it->second;
    if (purpose == CD_NOT_FOUND) {
        pd.not_found = true;
    } else {
        if (cnt == 0 || idx >= cnt) return;
        if (pd.count == 0) { pd.count = cnt; pd.pieces.resize(cnt); pd.got.assign(cnt, false); }
        if (cnt != pd.count) return;
        if (!pd.got[idx]) {
            pd.pieces[idx].assign(r.cur(), r.cur() + r.remaining());
            pd.got[idx] = true; pd.have++; pd.last = Clock::now();
        }
        if (pd.have == pd.count) pd.done = true;
    }
    g_pcv.notify_all();
}

enum class Res { OK, NOT_FOUND, TIMEOUT, DEAD };

Res request_chunk(PeerId peer, FileId f, uint32_t c, uint32_t expect_len, std::vector<uint8_t>& out) {
    Key k = std::make_tuple(peer, f, c);
    { std::lock_guard<std::mutex> lk(g_pm); g_pending[k] = Pending(); }
    ByteWriter w; w.u32(f); w.u32(c);
    if (!rel_send(peer, MSG_CHUNK_REQUEST, w.data(), w.size(), true)) {
        std::lock_guard<std::mutex> lk(g_pm);
        g_pending.erase(k);
        return peer_alive(peer) ? Res::TIMEOUT : Res::DEAD;
    }
    Res res;
    std::unique_lock<std::mutex> lk(g_pm);
    while (true) {
        Pending& pd = g_pending[k];
        if (pd.done) {
            out.clear();
            for (auto& pc : pd.pieces) out.insert(out.end(), pc.begin(), pc.end());
            res = (out.size() == expect_len && pd.count == pieces_for(expect_len)) ? Res::OK : Res::TIMEOUT;
            break;
        }
        if (pd.not_found) { res = Res::NOT_FOUND; break; }
        if (!peer_alive(peer)) { res = Res::DEAD; break; }
        if (Clock::now() - pd.last > std::chrono::milliseconds(IDLE_TIMEOUT_MS)) { res = Res::TIMEOUT; break; }
        g_pcv.wait_for(lk, std::chrono::milliseconds(100));
    }
    g_pending.erase(k);
    return res;
}

// ---------------------------------------------------------------- parallel fetch of a set of chunks
struct Job {
    FileId file = 0;
    Manifest man;
    std::string tag;
    std::function<void(uint32_t, const std::vector<uint8_t>&)> on_chunk;
    std::mutex m;
    std::condition_variable cv;
    std::deque<uint32_t> queue;
    std::map<uint32_t, std::set<PeerId>> excluded;     // peers that failed for a chunk
    std::map<PeerId, int> served;
    int inflight = 0;
    size_t done = 0, total = 0;
};

void worker(Job& j, PeerId peer) {
    while (true) {
        uint32_t chunk = 0;
        {
            std::unique_lock<std::mutex> lk(j.m);
            bool picked = false;
            while (true) {
                if (j.done == j.total || !peer_alive(peer)) return;
                for (auto it = j.queue.begin(); it != j.queue.end(); ++it) {
                    if (j.excluded[*it].count(peer)) continue;
                    auto hs = fs_holders(j.file, *it);
                    if (std::find(hs.begin(), hs.end(), peer) == hs.end()) continue;
                    chunk = *it; j.queue.erase(it); j.inflight++; picked = true; break;
                }
                if (picked) break;
                if (j.inflight == 0) return;                 // nothing left that I could ever serve
                j.cv.wait_for(lk, std::chrono::milliseconds(100));
            }
        }
        std::vector<uint8_t> data;
        Res res = request_chunk(peer, j.file, chunk, fs_chunk_len(j.man, chunk), data);
        bool ok = false;
        if (res == Res::OK) {
            if (sha256(data.data(), data.size()) == j.man.chunk_hashes[chunk]) ok = true;
            else ULOG("[" << j.tag << "] chunk " << chunk << " from peer " << peer << " has a BAD HASH, trying another peer");
        } else if (res == Res::NOT_FOUND) {
            ULOG("[" << j.tag << "] peer " << peer << " does not have chunk " << chunk << ", trying another peer");
        } else if (res == Res::TIMEOUT) {
            ULOG("[" << j.tag << "] peer " << peer << " timed out on chunk " << chunk << ", trying another peer");
        }
        if (ok) j.on_chunk(chunk, data);                      // outside the lock; counted as done only afterwards
        {
            std::lock_guard<std::mutex> lk(j.m);
            j.inflight--;
            if (ok) {
                j.done++; j.served[peer]++;
                ULOG("[" << j.tag << "] chunk " << chunk << " <- peer " << peer << "  (" << j.done << "/" << j.total << ")");
            } else {
                j.queue.push_front(chunk);
                if (res != Res::DEAD) j.excluded[chunk].insert(peer);
                if (res == Res::DEAD)
                    ULOG("[" << j.tag << "] peer " << peer << " is gone, chunk " << chunk << " goes back to the queue");
            }
        }
        j.cv.notify_all();
        if (res == Res::DEAD) return;
    }
}

bool fetch_chunks(FileId f, const Manifest& man, const std::vector<uint32_t>& chunks, const std::string& tag,
                  std::function<void(uint32_t, const std::vector<uint8_t>&)> on_chunk,
                  std::map<PeerId, int>* served_out = nullptr) {
    if (chunks.empty()) return true;
    Job j;
    j.file = f; j.man = man; j.tag = tag; j.on_chunk = std::move(on_chunk);
    j.queue.assign(chunks.begin(), chunks.end());
    j.total = chunks.size();

    std::set<PeerId> sources;
    PeerId self = glue_self();
    for (uint32_t c : chunks)
        for (PeerId p : fs_holders(f, c)) if (p != self) sources.insert(p);
    if (sources.empty()) { ULOG("[" << tag << "] no alive peer holds the missing chunks"); return false; }
    ULOG("[" << tag << "] fetching " << chunks.size() << " chunks in parallel from " << sources.size() << " peer(s)");

    std::vector<std::thread> ts;
    for (PeerId p : sources) ts.emplace_back(worker, std::ref(j), p);
    for (auto& t : ts) t.join();
    if (served_out) *served_out = j.served;
    if (j.done != j.total)
        ULOG("[" << tag << "] FAILED: " << (j.total - j.done) << " chunk(s) have no reachable copy");
    return j.done == j.total;
}

// ---------------------------------------------------------------- takeover: a new peer takes its share
void takeover(FileId f) {
    Manifest m;
    if (!fs_get_manifest(f, m)) return;
    PeerId self = glue_self();
    std::vector<PeerId> peers = glue_alive_ids();
    std::vector<uint32_t> want;
    for (uint32_t c = 0; c < m.chunk_count; c++) {
        auto place = fs_place(c, peers);
        if (std::find(place.begin(), place.end(), self) == place.end()) continue;
        auto hs = fs_holders(f, c);
        if (std::find(hs.begin(), hs.end(), self) != hs.end() || fs_has_chunk(f, c)) continue;   // already mine
        want.push_back(c);
    }
    if (want.empty()) return;
    ULOG("[takeover] '" << m.name << "': taking over " << want.size() << " of " << m.chunk_count << " chunks");
    fetch_chunks(f, m, want, "takeover", [f](uint32_t c, const std::vector<uint8_t>& d) {
        if (fs_write_chunk(f, c, d)) fs_announce_holders(f, c);
    });
}

} // namespace

void dl_start() {
    glue_add_handler(MSG_CHUNK_DATA, on_chunk_data);
    fs_on_file_ready([](FileId f) { std::thread(takeover, f).detach(); });   // callback must not block
}

bool dl_download(FileId id, const std::string& out_path) {
    Manifest m;
    if (!fs_get_manifest(id, m)) { ULOG("[download] unknown file id " << id << " (no complete manifest yet)"); return false; }
    auto t0 = Clock::now();
    ULOG("[download] '" << m.name << "' (" << m.size << " bytes, " << m.chunk_count << " chunks) -> " << out_path);

    std::error_code ec;
    fsys::path outp(out_path);
    if (outp.has_parent_path()) fsys::create_directories(outp.parent_path(), ec);
    std::string part = out_path + ".part";
    { std::ofstream create(part, std::ios::binary | std::ios::trunc); }
    fsys::resize_file(part, m.size, ec);
    if (ec) { ULOG("[download] cannot create " << part); return false; }

    std::fstream out(part, std::ios::in | std::ios::out | std::ios::binary);
    std::mutex out_mx;
    // chunks this peer already holds are copied from the local store; the rest are fetched
    std::set<uint32_t> got;                      // chunks already written into the .part file
    std::mutex got_mx;
    auto write_at = [&](uint32_t c, const std::vector<uint8_t>& d) {
        std::lock_guard<std::mutex> lk(out_mx);
        out.seekp((std::streamoff)((uint64_t)c * CHUNK_SIZE));
        out.write((const char*)d.data(), (std::streamsize)d.size());
        std::lock_guard<std::mutex> lk2(got_mx);
        got.insert(c);
    };
    size_t local = 0;
    for (uint32_t c = 0; c < m.chunk_count; c++) {
        std::vector<uint8_t> d;
        if (fs_has_chunk(id, c) && fs_read_chunk(id, c, d)) { write_at(c, d); local++; }
    }
    ULOG("[download] " << local << " chunks are local, " << (m.chunk_count - local) << " to fetch");

    // Up to 4 attempts: a holder may still be receiving its copy of a chunk (right after /share),
    // or the only copy may be on a peer that just came back. Each attempt fetches what is still missing.
    std::map<PeerId, int> served;
    bool ok = false;
    for (int attempt = 1; attempt <= 4 && !ok; attempt++) {
        std::vector<uint32_t> missing;
        for (uint32_t c = 0; c < m.chunk_count; c++) if (!got.count(c)) missing.push_back(c);
        if (missing.empty()) { ok = true; break; }
        if (attempt > 1) {
            ULOG("[download] attempt " << attempt << ": " << missing.size() << " chunk(s) still missing, waiting 3 s");
            std::this_thread::sleep_for(std::chrono::seconds(3));
        }
        ok = fetch_chunks(id, m, missing, "download", write_at, &served);
    }
    out.flush(); out.close();
    if (!ok) { ULOG("[download] FAILED, partial data left in " << part); return false; }

    // verify the whole file
    Sha256 h;
    { std::ifstream in(part, std::ios::binary); std::vector<char> b(1 << 16);
      while (in) { in.read(b.data(), b.size()); h.update(b.data(), (size_t)in.gcount()); } }
    if (h.finish() != m.file_hash) { ULOG("[download] FAILED: final file hash does not match"); return false; }
    fsys::rename(part, out_path, ec);
    double secs = std::chrono::duration<double>(Clock::now() - t0).count();
    std::string by;
    for (auto& kv : served) by += " peer" + std::to_string(kv.first) + "=" + std::to_string(kv.second);
    ULOG("[download] DONE '" << m.name << "' in " << secs << " s, hash OK. chunks served by:" << by);
    return true;
}
