// Container benchmark: noac_bench <fmt> <file> <w> <h> <band_rows> [threads]
// Encodes, decodes (single and multi thread), verifies, prints size and speed.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <atomic>

#include "../../include/noac/noac.h"

using namespace noac;

int main(int argc, char **argv) {
	std::string f = argv[1];
	Info info;
	info.format = f == "bc1" ? Format::BC1 : f == "bc3" ? Format::BC3 : f == "bc4" ? Format::BC4 : f == "bc5" ? Format::BC5 : Format::BC7;
	info.width = atoi(argv[3]);
	info.height = atoi(argv[4]);
	info.band_rows = atoi(argv[5]);
	int threads = argc > 6 ? atoi(argv[6]) : 1;
	uint32_t m = 1;
	for (uint32_t w = info.width, h = info.height; w > 1 || h > 1; m++) { w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1; }
	info.mips = m;
	FILE *fp = fopen(argv[2], "rb");
	std::vector<uint8_t> raw;
	uint8_t buf[65536];
	size_t n;
	while ((n = fread(buf, 1, sizeof buf, fp)) > 0) raw.insert(raw.end(), buf, buf + n);
	fclose(fp);
	if (raw.size() != raw_size(info)) { fprintf(stderr, "size mismatch\n"); return 1; }
	auto t0 = std::chrono::steady_clock::now();
	auto c = encode(info, raw.data(), raw.size());
	auto t1 = std::chrono::steady_clock::now();
	std::vector<uint8_t> out(raw.size());
	Info i2; bool st; uint32_t nb;
	read_info(c.data(), c.size(), i2, st, nb);
	std::atomic<uint32_t> next{ 0 };
	bool ok = true;
	std::vector<std::thread> th;
	for (int t = 0; t < threads; t++)
		th.emplace_back([&] { for (;;) { uint32_t b = next++; if (b >= nb) break; if (!decode_band(c.data(), c.size(), b, out.data(), out.size())) ok = false; } });
	for (auto &x : th) x.join();
	auto t2 = std::chrono::steady_clock::now();
	ok = ok && out == raw;
	double te = std::chrono::duration<double>(t1 - t0).count(), td = std::chrono::duration<double>(t2 - t1).count();
	printf("%s raw=%zu coded=%zu ratio=%.1f%% stored=%d bands=%u roundtrip=%s enc=%.2fs dec=%.3fs threads=%d (%.1f MB/s)\n", argv[2], raw.size(), c.size(), 100.0 * c.size() / raw.size(), st, nb, ok ? "OK" : "FAIL", te, td, threads, raw.size() / 1e6 / td);
	return ok ? 0 : 1;
}
