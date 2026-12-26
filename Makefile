# Study / bench tools. Plain g++, no dependencies.
CXX ?= g++
CXXFLAGS ?= -O2 -std=c++17 -Wall
BIN := build

all: $(BIN)/bench_bc1 $(BIN)/bench_bc4 $(BIN)/bench_bc7 $(BIN)/noac_bench

$(BIN)/%: tools/bench/%.cpp src/*.h
	@mkdir -p $(BIN)
	$(CXX) $(CXXFLAGS) -o $@ $<

clean:
	rm -rf $(BIN)

# Round trip + damaged-stream test under AddressSanitizer and UBSan (no sanitizer findings = pass).
fuzz: tests/fuzz_decode.cpp src/*.h
	@mkdir -p $(BIN)
	$(CXX) -O1 -g -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $(BIN)/fuzz_decode tests/fuzz_decode.cpp
	$(BIN)/fuzz_decode 60
	$(CXX) -O1 -g -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $(BIN)/container_test tests/container_test.cpp src/noac.cpp
	$(BIN)/container_test 12

$(BIN)/noac_bench: tools/bench/noac_bench.cpp src/*.h src/noac.cpp include/noac/noac.h
	@mkdir -p $(BIN)
	$(CXX) $(CXXFLAGS) -pthread -o $@ tools/bench/noac_bench.cpp src/noac.cpp
