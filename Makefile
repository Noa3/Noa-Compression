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
	$(CXX) -O1 -g -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=undefined -Iinclude -Isrc -o $(BIN)/xt_test tests/xt_test.cpp src/xt.cpp
	$(BIN)/xt_test 40 | tee $(BIN)/xt_a.txt
	$(CXX) -O1 -g -std=c++17 -DNOAC_NO_INT128 -fsanitize=address,undefined -fno-sanitize-recover=undefined -Iinclude -Isrc -o $(BIN)/xt_test_b tests/xt_test.cpp src/xt.cpp
	$(BIN)/xt_test_b 40 | tee $(BIN)/xt_b.txt
	cmp $(BIN)/xt_a.txt $(BIN)/xt_b.txt
	$(CXX) -O1 -g -std=c++17 -DNOAC_XT_NO_BC7 -fsanitize=address,undefined -fno-sanitize-recover=undefined -Iinclude -Isrc -o $(BIN)/xt_test_c tests/xt_test.cpp src/xt.cpp
	$(BIN)/xt_test_c 40
	$(CXX) -O1 -g -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=undefined -Isrc -o $(BIN)/bcj_test tests/bcj_test.cpp
	$(BIN)/bcj_test 4000
	$(CXX) -O1 -g -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=undefined -Isrc -o $(BIN)/cm_test tests/cm_test.cpp
	$(BIN)/cm_test 40

$(BIN)/cmtool: tools/maxmode/cmtool.cpp src/cm.h src/bcj.h
	@mkdir -p $(BIN)
	$(CXX) -O2 -std=c++17 -Wall -Isrc -o $@ tools/maxmode/cmtool.cpp

$(BIN)/noac_bench: tools/bench/noac_bench.cpp src/*.h src/noac.cpp include/noac/noac.h
	@mkdir -p $(BIN)
	$(CXX) $(CXXFLAGS) -pthread -o $@ tools/bench/noac_bench.cpp src/noac.cpp

# Transform tier. ZSTD_DIR: the zstd.h and a libzstd.a (the engine's thirdparty/zstd can be built into one).
ZSTD_INC ?= /home/user/Godot-Noa/thirdparty/zstd
ZSTD_LIB ?= /tmp/zstdlib/libzstd.a
$(BIN)/xt_bench: tools/bench/xt_bench.cpp src/xt.cpp src/bc7.h include/noac/xt.h
	@mkdir -p $(BIN)
	$(CXX) -O2 -std=c++17 -Wall -Iinclude -Isrc -I$(ZSTD_INC) -o $@ tools/bench/xt_bench.cpp src/xt.cpp $(ZSTD_LIB)

# Mesh study (needs the engine's thirdparty/meshoptimizer, MIT).
MESHOPT ?= /home/user/Godot-Noa/thirdparty/meshoptimizer
$(BIN)/mesh_bench: tools/bench/mesh_bench.cpp
	@mkdir -p $(BIN)
	$(CXX) -O2 -std=c++17 -I$(MESHOPT) -I$(ZSTD_INC) -o $@ $< $(MESHOPT)/vertexcodec.cpp $(MESHOPT)/indexcodec.cpp $(MESHOPT)/vcacheoptimizer.cpp $(MESHOPT)/vfetchoptimizer.cpp $(MESHOPT)/allocator.cpp $(ZSTD_LIB)
