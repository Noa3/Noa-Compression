# Study / bench tools. Plain g++, no dependencies.
CXX ?= g++
CXXFLAGS ?= -O2 -std=c++17 -Wall
BIN := build

all: $(BIN)/bench_bc1 $(BIN)/bench_bc4

$(BIN)/%: tools/bench/%.cpp src/*.h
	@mkdir -p $(BIN)
	$(CXX) $(CXXFLAGS) -o $@ $<

clean:
	rm -rf $(BIN)
