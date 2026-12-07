// test_protocol.cpp - M9: checks the packet format in protocol.h (owner: Tahir)
// Build and run:  cd tests && make && ./bin/test_protocol
//
// Each CHECK(...) is one small test. The program prints PASS if every check is true.
#include "protocol.h"
#include <cstdio>
#include <vector>
using namespace std;

static int total = 0, failed = 0;
#define CHECK(cond, msg) do { total++; if (!(cond)) { failed++; printf("FAIL: %s\n", msg); } } while (0)

// build a packet with the given payload size and parse it again
static ParseResult roundtrip(Header& in, size_t plen, Header& out, vector<uint8_t>& pkt) {
    vector<uint8_t> payload(plen);
    for (size_t i = 0; i < plen; i++) payload[i] = (uint8_t)(i * 7 + 3);
    pkt.assign(MAX_PACKET, 0);
    size_t n = build_packet(pkt.data(), in, payload.data(), plen);
    pkt.resize(n);
    const uint8_t* pl = nullptr;
    return parse_packet(pkt.data(), pkt.size(), out, &pl);
}

int main() {
    // 1. every message type survives build -> parse, for several payload sizes
    uint8_t types[] = {MSG_JOIN, MSG_JOIN_ACK, MSG_LEAVE, MSG_HEARTBEAT, MSG_CHAT, MSG_ACK,
                       MSG_CHUNK_REQUEST, MSG_CHUNK_DATA, MSG_FILE_LIST, MSG_PEER_LIST};
    size_t sizes[] = {0, 1, 5, 100, MAX_PAYLOAD};
    for (uint8_t t : types)
        for (size_t s : sizes) {
            Header h; h.type = t; h.flags = FLAG_RELIABLE | FLAG_FIN; h.session = 77;
            h.sender_id = 123456; h.seq = 4000000000u; h.ack = 99; 
            Header o; vector<uint8_t> pkt;
            ParseResult r = roundtrip(h, s, o, pkt);
            CHECK(r == PARSE_OK, "valid packet is accepted");
            CHECK(o.type == t && o.flags == h.flags && o.session == 77, "type, flags, session survive");
            CHECK(o.sender_id == 123456 && o.seq == 4000000000u && o.ack == 99, "sender, seq, ack survive");
            CHECK(o.payload_len == s, "payload length survives");
            CHECK(pkt.size() == HEADER_SIZE + s, "packet size = 20 + payload");
        }

    // 2. byte order on the wire is big-endian
    {
        Header h; h.sender_id = 0x01020304; h.seq = 0x0A0B0C0D;
        vector<uint8_t> pkt(MAX_PACKET);
        build_packet(pkt.data(), h, nullptr, 0);
        CHECK(pkt[4] == 1 && pkt[5] == 2 && pkt[6] == 3 && pkt[7] == 4, "sender_id is big-endian");
        CHECK(pkt[8] == 0x0A && pkt[11] == 0x0D, "seq is big-endian");
        CHECK(pkt[0] == PROTO_VERSION, "byte 0 is the version");
    }

    // 3. a changed byte anywhere is caught by the checksum
    {
        Header h; h.type = MSG_CHAT; h.sender_id = 5;
        Header o; vector<uint8_t> pkt;
        roundtrip(h, 100, o, pkt);
        int caught = 0, tried = 0;
        for (size_t i = 4; i < pkt.size(); i++) {          // bytes 0-3 are checked by other rules
            if (i == 16 || i == 17) continue;              // payload_len is checked by the length rule
            vector<uint8_t> bad = pkt;
            bad[i] ^= 0xFF;
            Header x; const uint8_t* pl;
            tried++;
            if (parse_packet(bad.data(), bad.size(), x, &pl) == PARSE_BAD_CHECKSUM) caught++;
        }
        CHECK(caught == tried, "every changed byte is detected (bad checksum)");
    }

    // 4. other bad packets are rejected for the right reason
    {
        Header h; Header o; vector<uint8_t> pkt;
        roundtrip(h, 10, o, pkt);
        Header x; const uint8_t* pl;
        vector<uint8_t> v = pkt; v[0] = 2;
        CHECK(parse_packet(v.data(), v.size(), x, &pl) == PARSE_BAD_VERSION, "wrong version rejected");
        CHECK(parse_packet(pkt.data(), HEADER_SIZE - 1, x, &pl) == PARSE_TOO_SHORT, "19 bytes is too short");
        CHECK(parse_packet(pkt.data(), 0, x, &pl) == PARSE_TOO_SHORT, "empty packet is too short");
        CHECK(parse_packet(pkt.data(), pkt.size() - 1, x, &pl) == PARSE_BAD_LENGTH, "cut-off packet rejected");
        v = pkt; v.push_back(0);
        CHECK(parse_packet(v.data(), v.size(), x, &pl) == PARSE_BAD_LENGTH, "packet with extra byte rejected");
        v = pkt; v[16] = 0xFF; v[17] = 0xFF;
        CHECK(parse_packet(v.data(), v.size(), x, &pl) == PARSE_BAD_LENGTH, "payload_len 65535 rejected");
    }

    // 5. the checksum function gives the known answer from RFC 1071 section 3
    {
        uint8_t d[] = {0x00, 0x01, 0xf2, 0x03, 0xf4, 0xf5, 0xf6, 0xf7};
        CHECK(inet_checksum(d, 8) == 0x220d, "RFC 1071 example (even length)");
        uint8_t e[] = {0x12, 0x34, 0x56};
        CHECK(inet_checksum(e, 3) == (uint16_t)~(0x1234 + 0x5600), "odd length is padded with a zero byte");
    }

    // 6. a payload that is too big is cut to MAX_PAYLOAD (it never overflows the buffer)
    {
        Header h; vector<uint8_t> big(5000, 1), pkt(MAX_PACKET);
        size_t n = build_packet(pkt.data(), h, big.data(), big.size());
        CHECK(n == HEADER_SIZE + MAX_PAYLOAD, "payload longer than 1024 is cut");
    }

    printf("%s: %d checks, %d failed\n", failed ? "FAIL" : "PASS", total, failed);
    return failed ? 1 : 0;
}
