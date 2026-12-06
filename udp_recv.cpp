#include <iostream>
#include <cstring>
#include <cstdlib>
#include <unistd.h>
#include <arpa/inet.h>
using namespace std;

int main(int argc, char* argv[]) {
    if (argc < 2) { cout << "Usage: ./udp_recv <port>\n"; return 1; }
    int port = atoi(argv[1]);
    int fd = socket(AF_INET, SOCK_DGRAM, 0);      // SOCK_DGRAM = UDP

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);
    if (bind(fd, (sockaddr*)&addr, sizeof(addr)) < 0) { perror("bind"); return 1; }

    cout << "Listening on port " << port << endl;
    char buf[1500];
    while (true) {
        sockaddr_in from{};
        socklen_t len = sizeof(from);
        int n = recvfrom(fd, buf, sizeof(buf) - 1, 0, (sockaddr*)&from, &len);
        if (n < 0) { perror("recvfrom"); break; }
        buf[n] = '\0';
        cout << "Got from " << inet_ntoa(from.sin_addr) << ":"
             << ntohs(from.sin_port) << " -> " << buf << endl;
    } 
}
