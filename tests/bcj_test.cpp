// Round trip of the branch transforms on random data with a high density of opcode bytes, plus real-ish mixes.
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
#include "bcj.h"
int main(int argc, char **argv) {
	int rounds = argc > 1 ? atoi(argv[1]) : 200;
	std::mt19937 rng(1234);
	for (int r = 0; r < rounds; r++) {
		size_t n = 1 + rng() % 5000;
		std::vector<uint8_t> d(n);
		int mode = r % 4;
		for (auto &b : d) {
			uint32_t v = rng();
			if (mode == 0) b = (uint8_t)v;
			else if (mode == 1) b = (v % 3 == 0) ? 0xE8 : (v % 5 == 0 ? 0x00 : (uint8_t)v);
			else if (mode == 2) b = (v % 4 == 0) ? 0xE9 : ((v % 3 == 0) ? 0xFF : (v % 7 == 0 ? 0xE8 : 0));
			else b = (uint8_t)((v & 1) ? 0x94 : (v & 2 ? 0x90 : (uint8_t)v));
		}
		std::vector<uint8_t> o = d;
		size_t base = (rng() % 3) ? 0 : (rng() % 100000);
		noac::bcj::x86(d.data(), d.size(), base, true);
		noac::bcj::x86(d.data(), d.size(), base, false);
		if (d != o) { printf("x86 mismatch round %d\n", r); return 1; }
		noac::bcj::arm64(d.data(), d.size(), true);
		noac::bcj::arm64(d.data(), d.size(), false);
		if (d != o) { printf("arm64 mismatch round %d\n", r); return 1; }
	}
	printf("ok %d rounds\n", rounds);
	return 0;
}
