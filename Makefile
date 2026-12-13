# Makefile (project root)
#   make          builds ./peer (the main program) and the four small test programs
#   make tests    builds every test program into bin/   (test files are in ayaan/tests, usaed/tests, tahir/tests)
#   make clean    deletes everything that make built
# Code folders:  ayaan/ (M2 reliable, M3 membership, M4 chat)   usaed/ (M5 file store, M6 downloader, re-replication)
#                tahir/ (main program, loss simulator)           protocol.h (packet format, shared)
# New .cpp files in these folders are picked up automatically, nobody has to edit this file.
CXX      = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -O1 -pthread -I. -Iayaan -Iusaed -Itahir
LIB      = $(wildcard ayaan/*.cpp usaed/*.cpp)
HDR      = $(wildcard ayaan/*.h usaed/*.h tahir/*.h) protocol.h
TESTSRC  = $(wildcard ayaan/tests/*.cpp usaed/tests/*.cpp tahir/tests/*.cpp)
TESTS    = $(addprefix bin/,$(notdir $(basename $(TESTSRC))))
vpath %.cpp ayaan/tests usaed/tests tahir/tests

all: peer udp_recv udp_send pkt_recv pkt_send

peer: $(LIB) tahir/main.cpp $(HDR)
	$(CXX) $(CXXFLAGS) $(LIB) tahir/main.cpp -o $@

tests: $(TESTS)

bin/%: %.cpp $(LIB) $(HDR)
	@mkdir -p bin
	$(CXX) $(CXXFLAGS) $< $(LIB) -o $@

udp_recv: udp_recv.cpp
	$(CXX) $(CXXFLAGS) $< -o $@

udp_send: udp_send.cpp
	$(CXX) $(CXXFLAGS) $< -o $@

pkt_recv: pkt_recv.cpp protocol.h
	$(CXX) $(CXXFLAGS) $< -o $@

pkt_send: pkt_send.cpp protocol.h
	$(CXX) $(CXXFLAGS) $< -o $@

clean:
	rm -rf peer udp_recv udp_send pkt_recv pkt_send bin
