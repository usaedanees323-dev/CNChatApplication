// file_store.cpp - M5 distributed file storage (owner: Usaed)
#include "file_store.h"
#include "log.h"
#include "sha256.h"
#include <algorithm>
#include <atomic>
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

namespace {

// ---------------------------------------------------------------- state
struct FileEntry {
    Manifest m;
    std::vector<bool> hash_known;  uint32_t hashes_have = 0;
    std::vector<std::vector<PeerId>> holders;
    std::vector<bool> loc_known;   uint32_t loc_have = 0;
    bool ready_fired = false;
    bool complete() const { return m.chunk_count > 0 && hashes_have == m.chunk_count; }
    bool located()  const { return m.chunk_count > 0 && loc_have == m.chunk_count; }
};

std::mutex g_mx;                                   // protects g_files, g_local
std::map<FileId, FileEntry> g_files;
std::set<std::pair<FileId, uint32_t>> g_local;
std::string g_dir;                                 // <store_root>/<peer_id>
PeerId g_self = 0;
std::vector<std::function<void(FileId)>> g_ready_cbs;
std::atomic<int> g_delay_ms{0};

constexpr size_t MAX_HOLDERS = 16;

bool peer_alive(PeerId p) { return p == g_self || glue_is_alive(p); }
uint32_t pieces_for(uint32_t len) { return (len + PIECE_SIZE - 1) / PIECE_SIZE; }
std::string chunk_dir(FileId f)  { return g_dir + "/" + std::to_string(f); }
std::string chunk_path(FileId f, uint32_t c) { return chunk_dir(f) + "/" + std::to_string(c); }
FileId id_from_hash(const Sha256Digest& d) {
    return ((uint32_t)d[0] << 24) | ((uint32_t)d[1] << 16) | ((uint32_t)d[2] << 8) | d[3];
}
std::vector<PeerId> others_alive() {
    std::vector<PeerId> v;
    for (PeerId p : glue_alive_ids()) if (p != g_self) v.push_back(p);
    return v;
}

// ---------------------------------------------------------------- sending helpers
bool send_retry(PeerId to, MsgType type, const ByteWriter& w, uint8_t flags = 0) {
    for (int t = 0; t < 3; t++) {
        if (!peer_alive(to)) return false;
        if (rel_send(to, type, w.data(), w.size(), true, flags)) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return false;
}

bool send_chunk_data(PeerId to, FileId f, uint32_t c, ChunkPurpose purpose, const uint8_t* data, uint32_t len) {
    uint32_t count = pieces_for(len);
    for (uint32_t i = 0; i < count; i++) {
        uint32_t off = i * PIECE_SIZE;
        uint32_t n = std::min<uint32_t>(PIECE_SIZE, len - off);
        ByteWriter w;
        w.u8(purpose); w.u32(f); w.u32(c); w.u16((uint16_t)i); w.u16((uint16_t)count);
        w.bytes(data + off, n);
        if (!send_retry(to, MSG_CHUNK_DATA, w, i + 1 == count ? FLAG_FIN : 0)) return false;
    }
    return true;
}

void send_not_found(PeerId to, FileId f, uint32_t c) {
    ByteWriter w;
    w.u8(CD_NOT_FOUND); w.u32(f); w.u32(c); w.u16(0); w.u16(0);
    send_retry(to, MSG_CHUNK_DATA, w, FLAG_FIN);
}

// holders[i] belongs to chunk first+i
void send_locations(const std::vector<PeerId>& targets, FileId f, uint32_t first,
                    const std::vector<std::vector<PeerId>>& hs) {
    size_t i = 0;
    while (i < hs.size()) {
        ByteWriter body; uint16_t cnt = 0; size_t sz = 11, j = i;
        while (j < hs.size()) {
            size_t n = std::min(hs[j].size(), MAX_HOLDERS);
            size_t need = 1 + 4 * n;
            if (sz + need > MAX_PAYLOAD) break;
            body.u8((uint8_t)n);
            for (size_t k = 0; k < n; k++) body.u32(hs[j][k]);
            sz += need; j++; cnt++;
        }
        ByteWriter w;
        w.u8(FL_LOCATIONS); w.u32(f); w.u32(first + (uint32_t)i); w.u16(cnt);
        w.bytes(body.data(), body.size());
        for (PeerId t : targets) send_retry(t, MSG_FILE_LIST, w);
        i = j;
    }
}

// manifest, hashes and locations of one file to the given peers (always in this order)
void send_file_info(const std::vector<PeerId>& targets, const FileEntry& e) {
    const Manifest& m = e.m;
    {
        ByteWriter w;
        std::string name = m.name.substr(0, 200);
        w.u8(FL_MANIFEST); w.u32(m.id); w.u64(m.size); w.u32(m.chunk_count);
        w.bytes(m.file_hash.data(), 32); w.u8((uint8_t)name.size()); w.bytes(name.data(), name.size());
        for (PeerId t : targets) send_retry(t, MSG_FILE_LIST, w);
    }
    for (uint32_t first = 0; first < m.chunk_count; first += 30) {
        uint16_t cnt = (uint16_t)std::min<uint32_t>(30, m.chunk_count - first);
        ByteWriter w;
        w.u8(FL_HASHES); w.u32(m.id); w.u32(first); w.u16(cnt);
        for (uint16_t i = 0; i < cnt; i++) w.bytes(m.chunk_hashes[first + i].data(), 32);
        for (PeerId t : targets) send_retry(t, MSG_FILE_LIST, w);
    }
    std::vector<std::vector<PeerId>> hs(m.chunk_count);
    for (uint32_t c = 0; c < m.chunk_count; c++)
        for (PeerId p : e.holders[c]) if (peer_alive(p)) hs[c].push_back(p);
    send_locations(targets, m.id, 0, hs);
}

void on_file_request(PeerId from);

// ---------------------------------------------------------------- FILE_LIST receiver
// returns true when the file just became complete + located (so the caller fires the ready callbacks)
bool check_ready_locked(FileEntry& e) {
    if (e.ready_fired || !e.complete() || !e.located()) return false;
    e.ready_fired = true;
    return true;
}

void on_file_list(const Header& h, const uint8_t* p, const Addr&) {
    ByteReader r(p, h.payload_len);
    uint8_t kind = r.u8();
    if (kind == FL_REQUEST) { on_file_request(h.sender_id); return; }
    FileId fire = 0; bool do_fire = false;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        if (kind == FL_MANIFEST) {
            FileId f = r.u32(); uint64_t size = r.u64(); uint32_t cc = r.u32();
            Sha256Digest fh{}; r.bytes(fh.data(), 32);
            uint8_t nl = r.u8(); std::string name(nl, '\0');
            if (nl) r.bytes(&name[0], nl);
            if (!r.ok() || size == 0 || cc == 0 || cc > 100000 ||
                cc != (size + CHUNK_SIZE - 1) / CHUNK_SIZE) return;
            if (g_files.count(f)) return;                       // already known
            FileEntry e;
            e.m.id = f; e.m.name = name; e.m.size = size; e.m.chunk_count = cc; e.m.file_hash = fh;
            e.m.chunk_hashes.assign(cc, Sha256Digest{});
            e.hash_known.assign(cc, false); e.holders.assign(cc, {}); e.loc_known.assign(cc, false);
            g_files[f] = std::move(e);
        } else if (kind == FL_HASHES) {
            FileId f = r.u32(); uint32_t first = r.u32(); uint16_t cnt = r.u16();
            auto it = g_files.find(f);
            if (!r.ok() || it == g_files.end()) return;
            FileEntry& e = it->second;
            for (uint16_t i = 0; i < cnt; i++) {
                Sha256Digest d{}; if (!r.bytes(d.data(), 32)) return;
                uint32_t c = first + i;
                if (c >= e.m.chunk_count) return;
                e.m.chunk_hashes[c] = d;
                if (!e.hash_known[c]) { e.hash_known[c] = true; e.hashes_have++; }
            }
            if (check_ready_locked(e)) { fire = f; do_fire = true; }
        } else if (kind == FL_LOCATIONS) {
            FileId f = r.u32(); uint32_t first = r.u32(); uint16_t cnt = r.u16();
            auto it = g_files.find(f);
            if (!r.ok() || it == g_files.end()) return;
            FileEntry& e = it->second;
            for (uint16_t i = 0; i < cnt; i++) {
                uint8_t n = r.u8();
                if (!r.ok() || n > MAX_HOLDERS) return;
                uint32_t c = first + i;
                for (uint8_t k = 0; k < n; k++) {
                    PeerId pid = r.u32();
                    if (!r.ok()) return;
                    if (c < e.m.chunk_count &&
                        std::find(e.holders[c].begin(), e.holders[c].end(), pid) == e.holders[c].end())
                        e.holders[c].push_back(pid);
                }
                if (c < e.m.chunk_count && !e.loc_known[c]) { e.loc_known[c] = true; e.loc_have++; }
            }
            if (check_ready_locked(e)) { fire = f; do_fire = true; }
        }
    }
    if (do_fire) for (auto& cb : g_ready_cbs) cb(fire);
}

// ---------------------------------------------------------------- CHUNK_DATA receiver (store / replicate pushes)
struct Asm {
    uint16_t count = 0, have = 0;
    std::vector<std::vector<uint8_t>> pieces;
    std::vector<bool> got;
};
std::mutex g_asm_mx;
std::map<std::tuple<PeerId, FileId, uint32_t>, Asm> g_asm;

void on_chunk_data(const Header& h, const uint8_t* p, const Addr&) {
    ByteReader r(p, h.payload_len);
    uint8_t purpose = r.u8(); FileId f = r.u32(); uint32_t c = r.u32();
    uint16_t idx = r.u16(), cnt = r.u16();
    if (!r.ok()) return;
    if (purpose != CD_STORE && purpose != CD_REPLICATE) return;     // CD_REPLY / CD_NOT_FOUND belong to M6

    Manifest m;
    if (!fs_get_manifest(f, m) || c >= m.chunk_count) {
        ULOG("[store] chunk " << c << " of unknown file " << f << " from peer " << h.sender_id << " dropped");
        return;
    }
    if (fs_has_chunk(f, c)) return;
    uint32_t len = fs_chunk_len(m, c), expect_cnt = pieces_for(len);
    if (cnt != expect_cnt || idx >= cnt) return;
    size_t expect_piece = (idx + 1 < cnt) ? PIECE_SIZE : len - (size_t)idx * PIECE_SIZE;
    if (r.remaining() != expect_piece) return;

    std::vector<uint8_t> whole;
    {
        std::lock_guard<std::mutex> lk(g_asm_mx);
        Asm& a = g_asm[std::make_tuple((PeerId)h.sender_id, f, c)];
        if (a.count == 0) { a.count = cnt; a.pieces.resize(cnt); a.got.assign(cnt, false); }
        if (!a.got[idx]) { a.pieces[idx].assign(r.cur(), r.cur() + r.remaining()); a.got[idx] = true; a.have++; }
        if (a.have != a.count) return;
        whole.reserve(len);
        for (auto& pc : a.pieces) whole.insert(whole.end(), pc.begin(), pc.end());
        g_asm.erase(std::make_tuple((PeerId)h.sender_id, f, c));
    }
    if (fs_write_chunk(f, c, whole))
        ULOG("[store] chunk " << c << " of '" << m.name << "' stored (" << (purpose == CD_STORE ? "share" : "replica")
             << " from peer " << h.sender_id << ")");
    else
        ULOG("[store] chunk " << c << " of '" << m.name << "' REJECTED (hash mismatch)");
}

// ---------------------------------------------------------------- serving CHUNK_REQUEST
struct Req { PeerId to; FileId f; uint32_t c; };
std::mutex g_qm;
std::condition_variable g_qcv;
std::deque<Req> g_queue;

void serve_loop() {
    while (true) {
        Req q;
        {
            std::unique_lock<std::mutex> lk(g_qm);
            g_qcv.wait(lk, [] { return !g_queue.empty(); });
            q = g_queue.front(); g_queue.pop_front();
        }
        int d = g_delay_ms.load();
        if (d > 0) std::this_thread::sleep_for(std::chrono::milliseconds(d));
        if (!peer_alive(q.to)) continue;
        if (!fs_has_chunk(q.f, q.c)) { send_not_found(q.to, q.f, q.c); continue; }
        if (!fs_send_chunk(q.to, q.f, q.c, CD_REPLY))
            ULOG("[serve] could not send chunk " << q.c << " to peer " << q.to);
    }
}

void on_chunk_request(const Header& h, const uint8_t* p, const Addr&) {
    ByteReader r(p, h.payload_len);
    FileId f = r.u32(); uint32_t c = r.u32();
    if (!r.ok()) return;
    { std::lock_guard<std::mutex> lk(g_qm); g_queue.push_back({h.sender_id, f, c}); }
    g_qcv.notify_one();
}

// ---------------------------------------------------------------- membership events
// A newcomer PULLS the file list (FL_REQUEST) once its handlers exist. A push on "peer joined" could
// arrive before the newcomer has called fs_start() and would be lost.
void send_all_files_to(PeerId to) {
    std::vector<FileEntry> copy;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        for (auto& kv : g_files) if (kv.second.complete()) copy.push_back(kv.second);
    }
    if (copy.empty()) return;
    for (auto& e : copy) send_file_info({to}, e);
    ULOG("[store] sent file list (" << copy.size() << " files) to peer " << to);
}

void on_file_request(PeerId from) {
    std::thread([from] { send_all_files_to(from); }).detach();
}

void request_file_list() {
    std::thread([] {
        for (int attempt = 0; attempt < 3; attempt++) {
            std::vector<PeerId> o = others_alive();
            if (o.empty()) return;
            PeerId target = o[attempt % o.size()];                  // lowest first, then try the next peer
            ByteWriter w; w.u8(FL_REQUEST);
            send_retry(target, MSG_FILE_LIST, w);
            for (int i = 0; i < 30; i++) {                          // wait up to 3 s for any file to arrive
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                std::lock_guard<std::mutex> lk(g_mx);
                if (!g_files.empty()) return;
            }
        }
    }).detach();
}

void on_peer_left(PeerId gone) {
    {
        std::lock_guard<std::mutex> lk(g_mx);
        for (auto& kv : g_files)
            for (auto& hv : kv.second.holders)
                hv.erase(std::remove(hv.begin(), hv.end(), gone), hv.end());
    }
    std::lock_guard<std::mutex> lk(g_asm_mx);
    for (auto it = g_asm.begin(); it != g_asm.end();)
        it = (std::get<0>(it->first) == gone) ? g_asm.erase(it) : std::next(it);
}

} // namespace

// ================================================================= public API
uint32_t fs_chunk_len(const Manifest& m, uint32_t chunk) {
    uint64_t off = (uint64_t)chunk * CHUNK_SIZE;
    if (off >= m.size) return 0;
    return (uint32_t)std::min<uint64_t>(CHUNK_SIZE, m.size - off);
}

std::vector<PeerId> fs_place(uint32_t chunk, const std::vector<PeerId>& peers) {
    size_t n = peers.size();
    if (n == 0) return {};
    if (n == 1) return {peers[0]};
    return {peers[chunk % n], peers[(chunk + 1) % n]};
}

bool fs_start(const std::string& store_root) {
    g_self = glue_self();
    g_dir = store_root + "/" + std::to_string(g_self);
    std::error_code ec;
    fsys::remove_all(g_dir, ec);
    fsys::create_directories(g_dir, ec);
    if (ec) { ULOG("[store] cannot create " << g_dir << ": " << ec.message()); return false; }
    glue_add_handler(MSG_FILE_LIST, on_file_list);
    glue_add_handler(MSG_CHUNK_DATA, on_chunk_data);
    glue_add_handler(MSG_CHUNK_REQUEST, on_chunk_request);
    glue_on_peer_left([](const PeerInfo& p, bool) { on_peer_left(p.id); });
    for (int i = 0; i < 2; i++) std::thread(serve_loop).detach();
    request_file_list();
    return true;
}

void fs_set_serve_delay_ms(int ms) { g_delay_ms = ms; }
void fs_on_file_ready(std::function<void(FileId)> cb) { g_ready_cbs.push_back(std::move(cb)); }

bool fs_get_manifest(FileId id, Manifest& out) {
    std::lock_guard<std::mutex> lk(g_mx);
    auto it = g_files.find(id);
    if (it == g_files.end() || !it->second.complete()) return false;
    out = it->second.m;
    return true;
}

std::vector<Manifest> fs_list() {
    std::vector<Manifest> v;
    std::lock_guard<std::mutex> lk(g_mx);
    for (auto& kv : g_files) if (kv.second.complete()) v.push_back(kv.second.m);
    return v;
}

std::vector<PeerId> fs_holders(FileId id, uint32_t chunk) {
    std::vector<PeerId> raw;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        auto it = g_files.find(id);
        if (it == g_files.end() || chunk >= it->second.holders.size()) return {};
        raw = it->second.holders[chunk];
    }
    std::vector<PeerId> out;
    for (PeerId p : raw) if (peer_alive(p)) out.push_back(p);
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

bool fs_has_chunk(FileId id, uint32_t chunk) {
    std::lock_guard<std::mutex> lk(g_mx);
    return g_local.count({id, chunk}) > 0;
}

std::vector<std::pair<FileId, uint32_t>> fs_local_chunks() {
    std::lock_guard<std::mutex> lk(g_mx);
    return std::vector<std::pair<FileId, uint32_t>>(g_local.begin(), g_local.end());
}

void fs_add_holder(FileId id, uint32_t chunk, PeerId peer) {
    std::lock_guard<std::mutex> lk(g_mx);
    auto it = g_files.find(id);
    if (it == g_files.end() || chunk >= it->second.holders.size()) return;
    auto& hv = it->second.holders[chunk];
    if (std::find(hv.begin(), hv.end(), peer) == hv.end()) hv.push_back(peer);
}

void fs_set_holders(FileId id, uint32_t chunk, const std::vector<PeerId>& holders) {
    std::lock_guard<std::mutex> lk(g_mx);
    auto it = g_files.find(id);
    if (it == g_files.end() || chunk >= it->second.holders.size()) return;
    it->second.holders[chunk] = holders;
}

bool fs_read_chunk(FileId id, uint32_t chunk, std::vector<uint8_t>& out) {
    Manifest m;
    if (!fs_get_manifest(id, m) || chunk >= m.chunk_count || !fs_has_chunk(id, chunk)) return false;
    uint32_t len = fs_chunk_len(m, chunk);
    std::ifstream in(chunk_path(id, chunk), std::ios::binary);
    if (!in) return false;
    out.resize(len);
    in.read((char*)out.data(), len);
    return (uint32_t)in.gcount() == len;
}

bool fs_write_chunk(FileId id, uint32_t chunk, const std::vector<uint8_t>& data) {
    Manifest m;
    if (!fs_get_manifest(id, m) || chunk >= m.chunk_count) return false;
    if (data.size() != fs_chunk_len(m, chunk)) return false;
    if (sha256(data.data(), data.size()) != m.chunk_hashes[chunk]) return false;
    std::error_code ec;
    fsys::create_directories(chunk_dir(id), ec);
    {
        std::ofstream out(chunk_path(id, chunk), std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write((const char*)data.data(), (std::streamsize)data.size());
        if (!out) return false;
    }
    std::lock_guard<std::mutex> lk(g_mx);
    g_local.insert({id, chunk});
    auto& hv = g_files[id].holders[chunk];
    if (std::find(hv.begin(), hv.end(), g_self) == hv.end()) hv.push_back(g_self);
    return true;
}

bool fs_send_chunk(PeerId to, FileId id, uint32_t chunk, ChunkPurpose purpose) {
    std::vector<uint8_t> data;
    if (!fs_read_chunk(id, chunk, data)) return false;
    return send_chunk_data(to, id, chunk, purpose, data.data(), (uint32_t)data.size());
}

void fs_announce_holders(FileId id, uint32_t chunk) {
    std::vector<PeerId> hs = fs_holders(id, chunk);
    if (hs.empty()) return;
    send_locations(others_alive(), id, chunk, {hs});
}

bool fs_share(const std::string& path, FileId* out_id) {
    std::error_code ec;
    uint64_t size = fsys::file_size(path, ec);
    if (ec || size == 0) { ULOG("[share] cannot share '" << path << "' (missing or empty)"); return false; }
    std::ifstream in(path, std::ios::binary);
    if (!in) { ULOG("[share] cannot open '" << path << "'"); return false; }

    // 1. chunk hashes + whole-file hash
    FileEntry e;
    e.m.name = fsys::path(path).filename().string();
    e.m.size = size;
    e.m.chunk_count = (uint32_t)((size + CHUNK_SIZE - 1) / CHUNK_SIZE);
    Sha256 whole;
    std::vector<uint8_t> buf(CHUNK_SIZE);
    for (uint32_t c = 0; c < e.m.chunk_count; c++) {
        uint32_t len = fs_chunk_len(e.m, c);
        in.read((char*)buf.data(), len);
        if ((uint32_t)in.gcount() != len) { ULOG("[share] read error on '" << path << "'"); return false; }
        whole.update(buf.data(), len);
        e.m.chunk_hashes.push_back(sha256(buf.data(), len));
    }
    e.m.file_hash = whole.finish();
    e.m.id = id_from_hash(e.m.file_hash);
    if (out_id) *out_id = e.m.id;

    // 2. placement: 2 copies of every chunk over the sorted alive peers
    std::vector<PeerId> peers = glue_alive_ids();
    if (peers.empty()) peers.push_back(g_self);
    if (peers.size() < 2) ULOG("[share] WARNING: only one peer alive, chunks will have a single copy");
    e.holders.resize(e.m.chunk_count);
    for (uint32_t c = 0; c < e.m.chunk_count; c++) e.holders[c] = fs_place(c, peers);
    e.hash_known.assign(e.m.chunk_count, true); e.hashes_have = e.m.chunk_count;
    e.loc_known.assign(e.m.chunk_count, true);  e.loc_have = e.m.chunk_count;
    e.ready_fired = true;                       // the owner needs no takeover

    {
        std::lock_guard<std::mutex> lk(g_mx);
        if (g_files.count(e.m.id)) { ULOG("[share] '" << e.m.name << "' is already shared"); return true; }
        g_files[e.m.id] = e;
    }

    // 3. tell everybody about the file FIRST, so chunks never arrive before their manifest
    std::vector<PeerId> others = others_alive();
    send_file_info(others, e);

    // 4. push every chunk to its holders; keep only the ones assigned to this peer
    in.clear(); in.seekg(0);
    bool ok = true;
    for (uint32_t c = 0; c < e.m.chunk_count; c++) {
        uint32_t len = fs_chunk_len(e.m, c);
        in.read((char*)buf.data(), len);
        std::vector<uint8_t> data(buf.begin(), buf.begin() + len);
        std::string where;
        for (PeerId h : e.holders[c]) {
            where += " " + std::to_string(h);
            if (h == g_self) { if (!fs_write_chunk(e.m.id, c, data)) ok = false; }
            else if (!send_chunk_data(h, e.m.id, c, CD_STORE, data.data(), len)) {
                ULOG("[share] could not send chunk " << c << " to peer " << h); ok = false;
            }
        }
        ULOG("[share] '" << e.m.name << "' chunk " << (c + 1) << "/" << e.m.chunk_count << " -> peers" << where);
    }
    ULOG("[share] '" << e.m.name << "' shared, file id " << e.m.id << ", " << e.m.chunk_count
         << " chunks, sha256 " << sha256_hex(e.m.file_hash).substr(0, 16) << "...");
    return ok;
}
