// protocol.h - packet format for our UDP P2P application (Protocol v1)
//
// Every UDP datagram = 20-byte header + payload (0..MAX_PAYLOAD bytes).
// All multi-byte fields are in NETWORK byte order (big-endian) on the wire.
//
// session (byte 3): random non-zero number chosen when a peer program starts. If a peer
// restarts, its session changes, so receivers know to forget the old sequence numbers.
// seq: 0 for unreliable packets; reliable packets use 1,2,3,... per (sender -> receiver) stream.
// ack: used by MSG_ACK only = the seq number being acknowledged (one ACK per packet).
//
//  0       1       2       3
//  +-------+-------+-------+-------+
//  |version| type  | flags |session|   bytes 0-3
//  +-------+-------+-------+-------+
//  |          sender_id            |   bytes 4-7    (32-bit)
//  +-------+-------+-------+-------+
//  |             seq               |   bytes 8-11   (32-bit)
//  +-------+-------+-------+-------+
//  |             ack               |   bytes 12-15  (32-bit)
//  +-------+-------+-------+-------+
//  |  payload_len  |   checksum    |   bytes 16-19  (16-bit each)
//  +-------+-------+-------+-------+
//  |         payload ...           |
//
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <arpa/inet.h>

constexpr uint8_t  PROTO_VERSION = 1;
constexpr size_t   HEADER_SIZE   = 20;
constexpr size_t   MAX_PAYLOAD   = 1024;               // keeps packets well below the ~1500B MTU
constexpr size_t   MAX_PACKET    = HEADER_SIZE + MAX_PAYLOAD;

// ---- Message types ----
enum MsgType : uint8_t {
    MSG_JOIN          = 1,   // new peer announces itself
    MSG_JOIN_ACK      = 2,   // reply with peer list / file list
    MSG_LEAVE         = 3,   // peer leaves gracefully
    MSG_HEARTBEAT     = 4,   // "I'm alive"
    MSG_CHAT          = 5,   // group chat message
    MSG_ACK           = 6,   // acknowledgement of seq
    MSG_CHUNK_REQUEST = 7,   // ask a peer for a chunk
    MSG_CHUNK_DATA    = 8,   // chunk bytes
    MSG_FILE_LIST     = 9,   // list of shared files + chunk locations
    MSG_PEER_LIST     = 10   // list of active peers
};

// ---- Flags (bit field) ----
constexpr uint8_t FLAG_RELIABLE = 0x01;   // sender expects an ACK
constexpr uint8_t FLAG_RETRANS  = 0x02;   // this is a retransmission
constexpr uint8_t FLAG_FIN      = 0x04;   // last packet of a stream (e.g. last chunk piece)

// ---- In-memory header (NOT sent directly; we serialize field by field) ----
struct Header {
    uint8_t  version = PROTO_VERSION;
    uint8_t  type    = 0;
    uint8_t  flags   = 0;
    uint8_t  session = 0;
    uint32_t sender_id = 0;
    uint32_t seq = 0;
    uint32_t ack = 0;
    uint16_t payload_len = 0;
    uint16_t checksum = 0;
};

// Internet checksum (RFC 1071), same idea as in Lec 3: 16-bit one's complement sum.
inline uint16_t inet_checksum(const uint8_t* data, size_t len) {
    uint32_t sum = 0;
    for (size_t i = 0; i + 1 < len; i += 2) sum += (uint32_t)((data[i] << 8) | data[i + 1]);
    if (len & 1) sum += (uint32_t)(data[len - 1] << 8);
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (uint16_t)(~sum);
}

// Build a packet (header + payload) ready for sendto(). Returns total length.
inline size_t build_packet(uint8_t* out, const Header& h, const void* payload, size_t plen) {
    if (plen > MAX_PAYLOAD) plen = MAX_PAYLOAD;
    out[0] = h.version; out[1] = h.type; out[2] = h.flags; out[3] = h.session;
    uint32_t v;
    v = htonl(h.sender_id); memcpy(out + 4,  &v, 4);
    v = htonl(h.seq);       memcpy(out + 8,  &v, 4);
    v = htonl(h.ack);       memcpy(out + 12, &v, 4);
    uint16_t s = htons((uint16_t)plen); memcpy(out + 16, &s, 2);
    out[18] = 0; out[19] = 0;                          // checksum = 0 while computing
    if (plen) memcpy(out + HEADER_SIZE, payload, plen);
    uint16_t c = inet_checksum(out, HEADER_SIZE + plen);
    s = htons(c); memcpy(out + 18, &s, 2);
    return HEADER_SIZE + plen;
}

enum ParseResult { PARSE_OK = 0, PARSE_TOO_SHORT, PARSE_BAD_VERSION, PARSE_BAD_LENGTH, PARSE_BAD_CHECKSUM };

inline const char* parse_error_str(ParseResult r) {
    switch (r) {
        case PARSE_OK: return "ok";
        case PARSE_TOO_SHORT: return "packet too short";
        case PARSE_BAD_VERSION: return "unsupported version";
        case PARSE_BAD_LENGTH: return "length mismatch";
        case PARSE_BAD_CHECKSUM: return "bad checksum";
    }
    return "?";
}

// Parse a received packet. On PARSE_OK, h is filled and *payload points inside buf.
inline ParseResult parse_packet(const uint8_t* buf, size_t n, Header& h, const uint8_t** payload) {
    if (n < HEADER_SIZE) return PARSE_TOO_SHORT;
    h.version = buf[0]; h.type = buf[1]; h.flags = buf[2]; h.session = buf[3];
    if (h.version != PROTO_VERSION) return PARSE_BAD_VERSION;
    uint32_t v;
    memcpy(&v, buf + 4,  4); h.sender_id = ntohl(v);
    memcpy(&v, buf + 8,  4); h.seq       = ntohl(v);
    memcpy(&v, buf + 12, 4); h.ack       = ntohl(v);
    uint16_t s;
    memcpy(&s, buf + 16, 2); h.payload_len = ntohs(s);
    memcpy(&s, buf + 18, 2); h.checksum    = ntohs(s);
    if (h.payload_len > MAX_PAYLOAD || HEADER_SIZE + h.payload_len != n) return PARSE_BAD_LENGTH;
    // verify checksum: recompute with checksum field zeroed
    uint8_t tmp[MAX_PACKET];
    memcpy(tmp, buf, n); tmp[18] = 0; tmp[19] = 0;
    if (inet_checksum(tmp, n) != h.checksum) return PARSE_BAD_CHECKSUM;
    *payload = buf + HEADER_SIZE;
    return PARSE_OK;
}

inline const char* msg_type_str(uint8_t t) {
    switch (t) {
        case MSG_JOIN: return "JOIN";           case MSG_JOIN_ACK: return "JOIN_ACK";
        case MSG_LEAVE: return "LEAVE";         case MSG_HEARTBEAT: return "HEARTBEAT";
        case MSG_CHAT: return "CHAT";           case MSG_ACK: return "ACK";
        case MSG_CHUNK_REQUEST: return "CHUNK_REQUEST"; case MSG_CHUNK_DATA: return "CHUNK_DATA";
        case MSG_FILE_LIST: return "FILE_LIST"; case MSG_PEER_LIST: return "PEER_LIST";
    }
    return "UNKNOWN";
}
