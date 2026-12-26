// Decoder robustness test: random and mutated streams must never crash, read or write out of
// bounds, or loop forever. Build with sanitizers (see Makefile target `fuzz`).
// Also checks the round trip of random and structured data for odd sizes.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

#include "../src/bc1.h"
#include "../src/bc4.h"

using namespace noac;

struct Surf { int bw, bh; size_t ofs; };

static std::vector<Surf> chain(int w, int h, int stride, size_t &total) {
	std::vector<Surf> s;
	total = 0;
	for (int mw = w, mh = h;; mw = mw > 1 ? mw / 2 : 1, mh = mh > 1 ? mh / 2 : 1) {
		int bw = (mw + 3) / 4, bh = (mh + 3) / 4;
		s.push_back({ bw, bh, total });
		total += size_t(bw) * bh * stride;
		if (mw == 1 && mh == 1) break;
	}
	return s;
}

template <class C>
static void run(C &c, int kind, const std::vector<Surf> &s, uint8_t *data) {
	if (kind == 0) {
		Bc1Model *m = new Bc1Model();
		for (auto &x : s) code_bc1(c, *m, x.bw, x.bh, data + x.ofs);
		delete m;
	} else {
		int stride = kind == 1 ? 8 : 16;
		int chans = stride / 8;
		std::vector<Bc4Model *> ms;
		for (int k = 0; k < chans; k++) ms.push_back(new Bc4Model());
		for (auto &x : s)
			for (int k = 0; k < chans; k++) code_bc4(c, *ms[k], x.bw, x.bh, data + x.ofs + 8 * k, stride);
		for (auto *m : ms) delete m;
	}
}

int main(int argc, char **argv) {
	int iters = argc > 1 ? atoi(argv[1]) : 200;
	std::mt19937_64 rng(12345);
	int fails = 0;
	const int dims[][2] = { { 1, 1 }, { 4, 4 }, { 5, 7 }, { 13, 6 }, { 32, 20 }, { 64, 64 } };
	for (int kind = 0; kind < 3; kind++) {
		int stride = kind == 2 ? 16 : 8;
		for (auto &d : dims) {
			size_t total;
			auto s = chain(d[0], d[1], stride, total);
			for (int it = 0; it < iters; it++) {
				// structured random data: runs and repeats so that candidates and matches get exercised
				std::vector<uint8_t> raw(total);
				int style = int(rng() % 3);
				for (size_t i = 0; i < total; i++) {
					raw[i] = style == 0 ? uint8_t(rng()) : (style == 1 ? uint8_t(rng() % 4 * 64) : (i >= 16 && rng() % 4 ? raw[i - 8 - (i % 8 ? 0 : 0)] : uint8_t(rng())));
				}
				Encoder e;
				std::vector<uint8_t> tmp = raw;
				run(e, kind, s, tmp.data());
				e.finish();
				std::vector<uint8_t> dec(total, 0xAA);
				{
					Decoder dd(e.out.data(), e.out.size());
					run(dd, kind, s, dec.data());
				}
				if (dec != raw) {
					fails++;
					printf("ROUNDTRIP FAIL kind=%d %dx%d iter=%d\n", kind, d[0], d[1], it);
				}
				// damaged streams
				for (int mut = 0; mut < 4; mut++) {
					std::vector<uint8_t> bad = e.out;
					int how = int(rng() % 4);
					if (how == 0 && !bad.empty()) bad.resize(rng() % bad.size());
					else if (how == 1) for (int k = 0; k < 1 + int(rng() % 8); k++) { if (!bad.empty()) bad[rng() % bad.size()] ^= uint8_t(1 << (rng() % 8)); }
					else if (how == 2) { bad.assign(size_t(rng() % 64), 0); for (auto &b : bad) b = uint8_t(rng()); }
					else { for (auto &b : bad) b = 0xFF; }
					std::vector<uint8_t> out(total);
					Decoder dd(bad.data(), bad.size());
					run(dd, kind, s, out.data());
				}
			}
		}
	}
	printf("fuzz done, roundtrip failures: %d\n", fails);
	return fails ? 1 : 0;
}
