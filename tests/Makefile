# tests/Makefile (owner: Ayaan) - builds every tests/*.cpp into tests/bin/<name>
# Each test program is linked with all of ../src/*.cpp except main.cpp.
CXX      = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -O1 -pthread -I.. -I../src
SRC      = $(filter-out ../src/main.cpp,$(wildcard ../src/*.cpp))
HDR      = $(wildcard ../src/*.h) ../protocol.h
TESTS    = $(patsubst %.cpp,bin/%,$(wildcard *.cpp))

all: $(TESTS)

bin/%: %.cpp $(SRC) $(HDR)
	@mkdir -p bin
	$(CXX) $(CXXFLAGS) $< $(SRC) -o $@

clean:
	rm -rf bin
