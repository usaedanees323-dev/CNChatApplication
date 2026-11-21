// pkt_recv.cpp - receives packets, validates header + checksum, prints fields
// Usage: ./pkt_recv <port>
#include <iostream>
#include <cstdlib>
#include <unistd.h>
#include "protocol.h"
using namespace std;

int main(int argc, char* argv[]) {
    if (argc < 2) { cout << "Usage: ./pkt_recv <port>\n"; return 1; }
    int port = atoi(argv[1]);
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);
    if (bind(fd, (sockaddr*)&addr, sizeof(addr)) < 0) { perror("bind"); return 1; }
    cout << "Listening on port " << port << endl;

    uint8_t buf[MAX_PACKET + 100];
    while (true) {
        sockaddr_in from{};
        socklen_t flen = sizeof(from);
        int n = recvfrom(fd, buf, sizeof(buf), 0, (sockaddr*)&from, &flen);
        if (n < 0) { perror("recvfrom"); break; }

        Header h; const uint8_t* payload = nullptr;
        ParseResult r = parse_packet(buf, n, h, &payload);
        if (r != PARSE_OK) {
            cout << "DROPPED packet from port " << ntohs(from.sin_port) << ": " << parse_error_str(r) << endl;
            continue;                                   // silently discard bad packets, like a real receiver
        }
        cout << "[" << msg_type_str(h.type) << "] from peer " << h.sender_id
             << " seq=" << h.seq << " flags=" << (int)h.flags
             << " len=" << h.payload_len
             << " payload=\"" << string((const char*)payload, h.payload_len) << "\"" << endl;
    }
}
