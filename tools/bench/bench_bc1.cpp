// Study tool: code a BC1 mip chain with the noac model, verify the roundtrip, print the size.
// Usage: bench_bc1 <file.bc1> <width> <height>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "../../src/bc1.h"

using namespace noac;

int main(int argc, char **argv) {
	FILE *f = fopen(argv[1], "rb");
	int w = atoi(argv[2]), h = atoi(argv[3]);
	std::vector<uint8_t> raw;
	uint8_t buf[65536];
	size_t n;
	while ((n = fread(buf, 1, sizeof buf, f)) > 0) raw.insert(raw.end(), buf, buf + n);
	fclose(f);
	struct S { int bw, bh; size_t ofs; };
	std::vector<S> surf;
	size_t ofs = 0;
	for (int mw = w, mh = h;; mw = mw > 1 ? mw / 2 : 1, mh = mh > 1 ? mh / 2 : 1) {
		int bw = (mw + 3) / 4, bh = (mh + 3) / 4;
		surf.push_back({ bw, bh, ofs });
		ofs += size_t(bw) * bh * 8;
		if (mw == 1 && mh == 1) break;
	}
	if (ofs != raw.size()) { fprintf(stderr, "size mismatch %zu vs %zu\n", ofs, raw.size()); return 1; }
	auto t0 = std::chrono::steady_clock::now();
	Encoder enc;
	{
		auto *m = new Bc1Model();
		for (auto &s : surf) code_bc1(enc, *m, s.bw, s.bh, raw.data() + s.ofs);
		delete m;
	}
	enc.finish();
	auto t1 = std::chrono::steady_clock::now();
	std::vector<uint8_t> dec(raw.size());
	Decoder d(enc.out.data(), enc.out.size());
	{
		auto *m = new Bc1Model();
		for (auto &s : surf) code_bc1(d, *m, s.bw, s.bh, dec.data() + s.ofs);
		delete m;
	}
	auto t2 = std::chrono::steady_clock::now();
	bool ok = dec == raw;
	double te = std::chrono::duration<double>(t1 - t0).count(), td = std::chrono::duration<double>(t2 - t1).count();
#ifdef NOAC_STATS
	printf("cost bytes: full-cands %.0f ep-cands %.0f ep-resid %.0f idx-cands %.0f idx-pixels %.0f\n", enc.cost[0] / 8, enc.cost[1] / 8, enc.cost[2] / 8, enc.cost[3] / 8, enc.cost[4] / 8);
	for (int i = 0; i < 5; i++) printf("cat %d: %.2f decisions/block\n", i, double(enc.ndec[i]) / 174762);
#endif
	printf("%s raw=%zu coded=%zu ratio=%.1f%% roundtrip=%s enc=%.2fs dec=%.2fs (%.1f MB/s)\n", argv[1], raw.size(), enc.out.size(), 100.0 * enc.out.size() / raw.size(), ok ? "OK" : "FAIL", te, td, raw.size() / 1e6 / td);
	return ok ? 0 : 1;
}
