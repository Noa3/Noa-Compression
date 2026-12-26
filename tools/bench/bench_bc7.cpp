// Study tool: BC4 (stride 8) or BC5 (stride 16) mip chain roundtrip + size.
// Usage: bench_bc4 <file> <width> <height> [stride]   (stride defaults to 8; the BC5 build passes 16)
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "../../src/bc7.h"

using namespace noac;

int main(int argc, char **argv) {
	FILE *f = fopen(argv[1], "rb");
	int w = atoi(argv[2]), h = atoi(argv[3]);
	int stride = 16;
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
		ofs += size_t(bw) * bh * stride;
		if (mw == 1 && mh == 1) break;
	}
	if (ofs != raw.size()) { fprintf(stderr, "size mismatch\n"); return 1; }
	int chans = 1;
	auto run = [&](auto &coder, std::vector<uint8_t> &data) {
		std::vector<Bc7Model *> ms;
		for (int k = 0; k < chans; k++) ms.push_back(new Bc7Model());
		for (auto &s : surf)
			for (int k = 0; k < chans; k++) code_bc7(coder, *ms[k], s.bw, s.bh, data.data() + s.ofs);
		for (auto *m : ms) delete m;
	};
	auto t0 = std::chrono::steady_clock::now();
	Encoder enc;
	run(enc, raw);
	enc.finish();
	auto t1 = std::chrono::steady_clock::now();
	std::vector<uint8_t> dec(raw.size());
	Decoder d(enc.out.data(), enc.out.size());
	run(d, dec);
	auto t2 = std::chrono::steady_clock::now();
	bool ok = dec == raw;
	double te = std::chrono::duration<double>(t1 - t0).count(), td = std::chrono::duration<double>(t2 - t1).count();
#ifdef NOAC_STATS
	printf("cost bytes: cands %.0f mode+part %.0f endpoints+pbits %.0f indices %.0f\n", enc.cost[0] / 8, enc.cost[1] / 8, enc.cost[2] / 8, enc.cost[3] / 8);
#endif
	printf("%s raw=%zu coded=%zu ratio=%.1f%% roundtrip=%s enc=%.2fs dec=%.2fs (%.1f MB/s)\n", argv[1], raw.size(), enc.out.size(), 100.0 * enc.out.size() / raw.size(), ok ? "OK" : "FAIL", te, td, raw.size() / 1e6 / td);
	return ok ? 0 : 1;
}
