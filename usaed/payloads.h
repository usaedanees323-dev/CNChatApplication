// payloads.h - shared types, big-endian helpers and the payload layouts of every message (Usaed)
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include "protocol.h"

using PeerId = uint32_t;
using FileId = uint32_t;                 // first 4 bytes of the file's SHA-256
using Addr   = sockaddr_in;
using Sha256Digest = std::array<uint8_t, 32>;

constexpr size_t CHUNK_SIZE = 256 * 1024;
constexpr size_t PIECE_SIZE = 1000;         // data bytes per CHUNK_DATA packet

inline Addr make_addr(const char* ip, uint16_t port) {
    Addr a{}; a.sin_family = AF_INET; a.sin_port = htons(port); inet_pton(AF_INET, ip, &a.sin_addr); return a;
}

// ByteWriter / ByteReader: write and read big-endian numbers
class ByteWriter {
public:
    std::vector<uint8_t> buf;
    void u8(uint8_t v)  { buf.push_back(v); }
    void u16(uint16_t v){ buf.push_back(v >> 8); buf.push_back(v & 0xFF); }
    void u32(uint32_t v){ for (int s = 24; s >= 0; s -= 8) buf.push_back((v >> s) & 0xFF); }
    void u64(uint64_t v){ for (int s = 56; s >= 0; s -= 8) buf.push_back((v >> s) & 0xFF); }
    void bytes(const void* p, size_t n) { auto* b = (const uint8_t*)p; buf.insert(buf.end(), b, b + n); }
    const uint8_t* data() const { return buf.data(); }
    size_t size() const { return buf.size(); }
};

class ByteReader {
public:
    ByteReader(const uint8_t* p, size_t n) : p_(p), n_(n) {}
    bool ok() const { return ok_; }                    // false after a read ran past the end
    size_t remaining() const { return n_ - pos_; }
    const uint8_t* cur() const { return p_ + pos_; }
    uint8_t  u8()  { return need(1) ? p_[pos_++] : 0; }
    uint16_t u16() { if (!need(2)) return 0; uint16_t v = (p_[pos_] << 8) | p_[pos_+1]; pos_ += 2; return v; }
    uint32_t u32() { if (!need(4)) return 0; uint32_t v = 0; for (int i = 0; i < 4; i++) v = (v << 8) | p_[pos_+i]; pos_ += 4; return v; }
    uint64_t u64() { if (!need(8)) return 0; uint64_t v = 0; for (int i = 0; i < 8; i++) v = (v << 8) | p_[pos_+i]; pos_ += 8; return v; }
    bool bytes(void* out, size_t n) { if (!need(n)) return false; memcpy(out, p_ + pos_, n); pos_ += n; return true; }
    std::string rest_string() { std::string s((const char*)cur(), remaining()); pos_ = n_; return s; }
private:
    bool need(size_t k) { if (!ok_ || n_ - pos_ < k) { ok_ = false; return false; } return true; }
    const uint8_t* p_; size_t n_; size_t pos_ = 0; bool ok_ = true;
};

// Payload layouts (the header fields are in protocol.h)
// JOIN          (unreliable, repeated every 1 s until JOIN_ACK arrives)   empty payload
// JOIN_ACK      (reliable)   u8 count | count * PeerEntry         (see membership.cpp)
// PEER_LIST     (unreliable, gossip every 2 s)   same body as JOIN_ACK
//     PeerEntry = u32 peer_id | u32 ipv4 (network order) | u16 port        (10 bytes)
// LEAVE         (reliable)   empty payload
// HEARTBEAT     (unreliable) empty payload
// ACK           (unreliable) empty payload; header.ack = the seq being acknowledged
// CHAT          (reliable)   u8 kind (0 group, 1 private) | u32 msg_id | text (max 1019 bytes)
// CHUNK_REQUEST (reliable)   u32 file_id | u32 chunk_id
// CHUNK_DATA    (reliable)   u8 purpose | u32 file_id | u32 chunk_id | u16 piece_index | u16 piece_count | data (max 1000 bytes)
//                            FLAG_FIN is set on the last piece. CD_NOT_FOUND has piece_count 0 and no data.
// FILE_LIST     (reliable)   first byte = kind (FileListKind); big lists are split over several packets

enum PeerListConst { PEER_ENTRY_SIZE = 10 };

enum ChunkPurpose : uint8_t {
    CD_REPLY     = 0,   // answer to a CHUNK_REQUEST (downloader)
    CD_STORE     = 1,   // owner pushes a chunk at share time (file store)
    CD_REPLICATE = 2,   // repair copy (file store)
    CD_NOT_FOUND = 3    // "I do not have that chunk" (downloader)
};

enum FileListKind : uint8_t {
    FL_MANIFEST  = 1,   // u8 kind | u32 file_id | u64 size | u32 chunk_count | u8[32] file_hash | u8 name_len | name
    FL_HASHES    = 2,   // u8 kind | u32 file_id | u32 first_chunk | u16 count | count * u8[32]   (count <= 30)
    FL_LOCATIONS = 3,   // u8 kind | u32 file_id | u32 first_chunk | u16 count | count * (u8 n | n * u32 peer_id)
                        //   merged into the receiver's holder list
    FL_REQUEST   = 4    // u8 kind only: "send me everything you know about your files" (sent when a peer starts)
};

inline void put_peer_entry(ByteWriter& w, PeerId id, const Addr& a) {
    w.u32(id); w.u32(ntohl(a.sin_addr.s_addr)); w.u16(ntohs(a.sin_port));
}
inline bool get_peer_entry(ByteReader& r, PeerId& id, Addr& a) {
    id = r.u32(); uint32_t ip = r.u32(); uint16_t port = r.u16();
    if (!r.ok()) return false;
    a = Addr{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(ip); a.sin_port = htons(port);
    return true;
}
