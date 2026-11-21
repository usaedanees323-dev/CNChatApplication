// pkt_send.cpp - sends one packet using our protocol header
// Usage: ./pkt_send <port> <sender_id> <seq> "<message>" [corrupt]
#include <iostream>
#include <cstdlib>
#include <unistd.h>
#include "protocol.h"
using namespace std;

int main(int argc, char* argv[]) {
    if (argc < 5) { cout << "Usage: ./pkt_send <port> <sender_id> <seq> \"<message>\" [corrupt]\n"; return 1; }
    int port = atoi(argv[1]);
    Header h;
    h.type = MSG_CHAT;
    h.flags = FLAG_RELIABLE;
    h.sender_id = atoi(argv[2]);
    h.seq = atoi(argv[3]);
    const char* msg = argv[4];

    uint8_t pkt[MAX_PACKET];
    size_t len = build_packet(pkt, h, msg, strlen(msg));
    if (argc > 5) pkt[HEADER_SIZE] ^= 0xFF;          // flip a payload byte to simulate corruption

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &dest.sin_addr);
    sendto(fd, pkt, len, 0, (sockaddr*)&dest, sizeof(dest));
    cout << "Sent " << msg_type_str(h.type) << " seq=" << h.seq << " (" << len << " bytes)"
         << (argc > 5 ? " [CORRUPTED]" : "") << endl;
}
