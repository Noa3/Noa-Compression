// Container round trip and damaged-container test for every format, under sanitizers.
#include <cstdio>
#include <random>
#include <vector>

#include "../include/noac/noac.h"

using namespace noac;

int main(int argc, char **argv) {
	int iters = argc > 1 ? atoi(argv[1]) : 20;
	std::mt19937_64 rng(777);
	int fails = 0;
	const Format fmts[] = { Format::BC1, Format::BC3, Format::BC4, Format::BC5, Format::BC7 };
	const uint32_t dims[][2] = { { 1, 1 }, { 4, 4 }, { 7, 5 }, { 16, 16 }, { 33, 17 }, { 64, 64 }, { 100, 36 } };
	for (Format f : fmts) {
		for (auto &d : dims) {
			Info info;
			info.format = f;
			info.width = d[0];
			info.height = d[1];
			uint32_t m = 1;
			for (uint32_t w = d[0], h = d[1]; w > 1 || h > 1; m++) { w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1; }
			info.mips = m;
			for (uint32_t band : { 0u, 1u, 3u }) {
				info.band_rows = band;
				size_t n = raw_size(info);
				for (int it = 0; it < iters; it++) {
					std::vector<uint8_t> raw(n);
					int style = int(rng() % 4);
					for (size_t i = 0; i < n; i++) {
						raw[i] = style == 0 ? uint8_t(rng()) : style == 1 ? uint8_t(rng() % 4 * 60) : style == 2 ? 0 : (i > 32 && rng() % 3 ? raw[i - 16] : uint8_t(rng()));
					}
					auto c = encode(info, raw.data(), raw.size());
					std::vector<uint8_t> out(n, 0x55);
					if (c.empty() || !decode(c.data(), c.size(), out.data(), out.size()) || out != raw) {
						fails++;
						printf("ROUNDTRIP FAIL fmt=%d %ux%u band=%u style=%d\n", int(f), d[0], d[1], band, style);
					}
					for (int mut = 0; mut < 6; mut++) {
						std::vector<uint8_t> bad = c;
						int how = int(rng() % 5);
						if (how == 0 && !bad.empty()) bad.resize(rng() % bad.size());
						else if (how == 1) for (int k = 0; k < 1 + int(rng() % 6); k++) { if (!bad.empty()) bad[rng() % bad.size()] ^= uint8_t(1 << (rng() % 8)); }
						else if (how == 2) for (int k = 0; k < 4; k++) { if (bad.size() > 30) bad[rng() % 30] = uint8_t(rng()); }
						else if (how == 3) { bad.assign(rng() % 80, 0); for (auto &b : bad) b = uint8_t(rng()); }
						else { for (size_t k = 28; k < bad.size(); k++) bad[k] = uint8_t(rng()); }
						std::vector<uint8_t> o(n);
						decode(bad.data(), bad.size(), o.data(), o.size());
						Info i2; bool st; uint32_t nb;
						read_info(bad.data(), bad.size(), i2, st, nb);
					}
				}
			}
		}
	}
	printf("container test done, failures: %d\n", fails);
	return fails ? 1 : 0;
}
