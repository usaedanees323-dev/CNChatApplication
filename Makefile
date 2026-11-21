CXX = g++
CXXFLAGS = -std=c++17 -Wall -pthread

all: udp_recv udp_send pkt_recv pkt_send

udp_recv: udp_recv.cpp
	$(CXX) $(CXXFLAGS) $< -o $@

udp_send: udp_send.cpp
	$(CXX) $(CXXFLAGS) $< -o $@

pkt_recv: pkt_recv.cpp protocol.h
	$(CXX) $(CXXFLAGS) $< -o $@

pkt_send: pkt_send.cpp protocol.h
	$(CXX) $(CXXFLAGS) $< -o $@

clean:
	rm -f udp_recv udp_send pkt_recv pkt_send
