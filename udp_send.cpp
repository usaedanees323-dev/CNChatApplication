#include <iostream>
#include <cstring>
#include <cstdlib>
#include <unistd.h>
#include <arpa/inet.h>
using namespace std;

int main(int argc, char* argv[]) {
    if (argc < 2) { cout << "Usage: ./udp_send <port> [message]\n"; return 1; }
    int port = atoi(argv[1]);
    const char* msg = argc > 2 ? argv[2] : "hello UDP";
    int fd = socket(AF_INET, SOCK_DGRAM, 0);

    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &dest.sin_addr);

    sendto(fd, msg, strlen(msg), 0, (sockaddr*)&dest, sizeof(dest));
    cout << "Sent: " << msg << endl;
}
