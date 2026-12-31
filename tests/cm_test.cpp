// Round trip of the maximum-mode coder over several profiles and data shapes, plus damaged streams
// (flipped bytes, truncation, absurd sizes): the decoder must return false or some bytes, never crash or overrun.
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
#include "bcj.h"
#include "cm.h"
using namespace noac::cm;
static std::vector<uint8_t> make(std::mt19937 &rng, size_t n, int shape) {
	std::vector<uint8_t> d(n);
	for (size_t i = 0; i < n; i++) {
		uint32_t v = rng();
		switch (shape) {
			case 0: d[i] = (uint8_t)v; break; // noise
			case 1: d[i] = (uint8_t)("the quick brown fox jumps over the lazy dog "[i % 44]); break; // repetition
			case 2: d[i] = (i % 16 < 8) ? (uint8_t)(i / 16) : (uint8_t)(v % 5); break; // records
			case 3: d[i] = (v % 7 == 0) ? 0xE8 : (uint8_t)(v % 3); break; // opcode-like
			default: d[i] = i > 100 && v % 3 ? d[i - 97] : (uint8_t)v; break; // long matches
		}
	}
	return d;
}
int main(int argc, char **argv) {
	int rounds = argc > 1 ? atoi(argv[1]) : 40;
	std::mt19937 rng(77);
	int bad = 0;
	for (int r = 0; r < rounds; r++) {
		Profile p = (r & 1) ? profile_text() : profile_binary();
		if (r % 5 == 2) p.stride = 8;
		if (r % 7 == 3) p.align = 4;
		p.hash_bits = 16 + (int)(rng() % 4);
		size_t n = (r % 9 == 0) ? 0 : (size_t)(1 + rng() % 30000);
		std::vector<uint8_t> d = make(rng, n, r % 5);
		std::vector<uint8_t> c = compress(d.data(), d.size(), p);
		std::vector<uint8_t> o;
		if (!decompress(c.data(), c.size(), p, o, 1 << 20) || o != d) {
			printf("round trip failed round %d n=%zu\n", r, n);
			bad++;
			continue;
		}
		// damaged variants
		for (int k = 0; k < 6; k++) {
			std::vector<uint8_t> m = c;
			if (k == 0 && m.size() > 12) m.resize(8 + rng() % (m.size() - 8));
			else if (k == 1 && m.size() > 0) for (int j = 0; j < 5; j++) m[rng() % m.size()] ^= (uint8_t)(1 + rng() % 255);
			else if (k == 2) { for (int j = 0; j < 8; j++) m[j] = (uint8_t)rng(); }
			else if (k == 3 && m.size() > 8) for (size_t j = 8; j < m.size(); j++) m[j] = (uint8_t)rng();
			else if (k == 4) m.assign(rng() % 40, (uint8_t)rng());
			else if (m.size() > 9) m[8 + rng() % (m.size() - 8)] = 0xFF;
			std::vector<uint8_t> out;
			decompress(m.data(), m.size(), p, out, 1 << 18);
		}
	}
	// branch transforms inside the same test binary
	for (int r = 0; r < 100; r++) {
		std::vector<uint8_t> d = make(rng, 1 + rng() % 4000, 3 + r % 2), o = d;
		noac::bcj::x86(d.data(), d.size(), 0, true);
		noac::bcj::x86(d.data(), d.size(), 0, false);
		noac::bcj::arm64(d.data(), d.size(), true);
		noac::bcj::arm64(d.data(), d.size(), false);
		if (d != o) { printf("bcj failed round %d\n", r); bad++; }
	}
	printf(bad ? "FAILED %d\n" : "ok\n", bad);
	return bad ? 1 : 0;
}
