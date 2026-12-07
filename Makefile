# Makefile (project root) - owner: Tahir
#   make          builds ./peer (the main program) and the four small test programs
#   make clean    deletes everything that make built
# New .cpp files in src/ are picked up automatically, nobody has to edit this file.
CXX      = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -O1 -pthread -I. -Isrc
SRC      = $(wildcard src/*.cpp)
HDR      = $(wildcard src/*.h) protocol.h

all: peer udp_recv udp_send pkt_recv pkt_send

peer: $(SRC) $(HDR)
	$(CXX) $(CXXFLAGS) $(SRC) -o $@

udp_recv: udp_recv.cpp
	$(CXX) $(CXXFLAGS) $< -o $@

udp_send: udp_send.cpp
	$(CXX) $(CXXFLAGS) $< -o $@

pkt_recv: pkt_recv.cpp protocol.h
	$(CXX) $(CXXFLAGS) $< -o $@

pkt_send: pkt_send.cpp protocol.h
	$(CXX) $(CXXFLAGS) $< -o $@

clean:
	rm -f peer udp_recv udp_send pkt_recv pkt_send
