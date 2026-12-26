// Transform tier: round trip of every kind on random and structured data, the chunk format with a toy codec,
// and damaged chunks / damaged transformed data. Run under ASan and UBSan (make fuzz).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

#include "../include/noac/xt.h"

using namespace noac::xt;

// Toy codec: run length encoding (bytes: value, count). Not good, but a codec with real failure modes.
static size_t rle_compress(void *, uint8_t *dst, size_t cap, const uint8_t *src, size_t n) {
	size_t o = 0;
	for (size_t i = 0; i < n;) {
		size_t j = i;
		while (j < n && src[j] == src[i] && j - i < 255) j++;
		if (o + 2 > cap) return SIZE_MAX;
		dst[o++] = src[i];
		dst[o++] = uint8_t(j - i);
		i = j;
	}
	return o;
}
static size_t rle_decompress(void *, uint8_t *dst, size_t cap, const uint8_t *src, size_t n) {
	size_t o = 0;
	if (n % 2) return SIZE_MAX;
	for (size_t i = 0; i < n; i += 2) {
		size_t c = src[i + 1];
		if (c == 0 || o + c > cap) return SIZE_MAX;
		memset(dst + o, src[i], c);
		o += c;
	}
	return o;
}

static std::mt19937_64 rng(4242);
static uint64_t checksum = 1469598103934665603ull; // FNV-1a over every transformed output, to compare builds
static void mix(const uint8_t *p, size_t n) {
	for (size_t i = 0; i < n; i++) checksum = (checksum ^ p[i]) * 1099511628211ull;
}

static void fill(std::vector<uint8_t> &v, Kind k, int style) {
	const size_t bb = block_bytes(k);
	for (size_t i = 0; i < v.size(); i++) {
		switch (style) {
			case 0: v[i] = uint8_t(rng()); break;
			case 1: v[i] = uint8_t(rng() % 4 * 60); break;
			case 2: v[i] = 0; break;
			default: v[i] = (i >= bb && rng() % 3) ? v[i - bb] : uint8_t(rng()); break;
		}
	}
	if (k == Kind::BC7 && style != 2) {
		// make most blocks valid and spread over the modes (the first byte decides; 0 stays possible)
		for (size_t i = 0; i + 16 <= v.size(); i += 16) {
			if (rng() % 8) v[i] = uint8_t(1u << (rng() % 8)) | (style == 3 ? 0 : uint8_t(rng() & 0xf0));
		}
	}
}

int main(int argc, char **argv) {
	const int iters = argc > 1 ? atoi(argv[1]) : 20;
	int fails = 0;
	if (!tables_agree()) {
		fails++;
		printf("MODE TABLES DISAGREE\n");
	}
	const Kind kinds[] = { Kind::BC1, Kind::BC3, Kind::BC4, Kind::BC5, Kind::BC7, Kind::ETC2_RGB, Kind::ETC2_RGBA };
	Codec codec;
	codec.compress = rle_compress;
	codec.decompress = rle_decompress;
	for (Kind k : kinds) {
		const size_t bb = block_bytes(k);
		if (!bb) continue; // BC7 in a build without it
		for (size_t n : { size_t(1), size_t(2), size_t(7), size_t(64), size_t(1000) }) {
			for (int it = 0; it < iters; it++) {
				const int style = int(rng() % 4);
				std::vector<uint8_t> raw(n * bb), back(n * bb, 0x77);
				fill(raw, k, style);
				std::vector<uint8_t> tr(max_transformed_size(k, n));
				const size_t ts = forward(k, raw.data(), n, tr.data());
				mix(tr.data(), ts);
				if (ts > tr.size() || !inverse(k, tr.data(), ts, n, back.data()) || back != raw) {
					fails++;
					printf("TRANSFORM ROUNDTRIP FAIL kind=%d n=%zu style=%d\n", int(k), n, style);
				}
				// chunk format
				const size_t cap = 2 * n * bb + 6 * 64 + 64;
				std::vector<uint8_t> chunk(cap), scratch(encode_scratch_size(k, n, cap));
				const size_t cs = encode_chunk(codec, k, raw.data(), n, chunk.data(), cap, scratch.data());
				std::vector<uint8_t> dscratch(max_transformed_size(k, n));
				if (cs == SIZE_MAX || !decode_chunk(codec, k, chunk.data(), cs, n, back.data(), dscratch.data()) || back != raw) {
					fails++;
					printf("CHUNK ROUNDTRIP FAIL kind=%d n=%zu style=%d\n", int(k), n, style);
					continue;
				}
				// damaged chunks must not crash or write outside; they may decode to something else
				for (int mut = 0; mut < 12; mut++) {
					std::vector<uint8_t> bad(chunk.begin(), chunk.begin() + cs);
					switch (mut % 4) {
						case 0: bad[rng() % bad.size()] ^= uint8_t(1u << (rng() % 8)); break;
						case 1: bad.resize(rng() % bad.size()); break;
						case 2: for (int j = 0; j < 4; j++) bad[rng() % bad.size()] = uint8_t(rng()); break;
						default: bad[0] = uint8_t(rng()); break;
					}
					std::vector<uint8_t> o(n * bb);
					if (bad.empty()) continue;
					decode_chunk(codec, k, bad.data(), bad.size(), n, o.data(), dscratch.data());
				}
				// inverse() on arbitrary bytes of the right size and on wrong sizes
				std::vector<uint8_t> junk(ts + (rng() % 3 == 0 ? rng() % 5 : 0));
				for (auto &b : junk) b = uint8_t(rng() % 3 ? rng() : 0);
				if (!junk.empty() && k == Kind::BC7 && rng() % 2) for (size_t i = 0; i < n && i < junk.size(); i++) junk[i] = uint8_t(rng() % 10);
				std::vector<uint8_t> o(n * bb);
				inverse(k, junk.data(), junk.size(), n, o.data());
			}
		}
	}
	if (block_bytes(Kind::BC7)) {
	// BC7: every possible first byte and a few thousand random blocks round trip; the mode table copy agrees.
	{
		std::vector<uint8_t> raw(16 * 4096), back(raw.size()), tr(max_transformed_size(Kind::BC7, 4096));
		for (auto &b : raw) b = uint8_t(rng());
		for (size_t i = 0; i < 4096; i++) raw[i * 16] = uint8_t(i % 256);
		const size_t ts = forward(Kind::BC7, raw.data(), 4096, tr.data());
		if (!inverse(Kind::BC7, tr.data(), ts, 4096, back.data()) || back != raw) {
			fails++;
			printf("BC7 ALL FIRST BYTES FAIL\n");
		}
	}
	}
	if (fails) printf("xt_test: %d FAILURES\n", fails);
	else printf("xt_test: ok checksum=%016llx\n", (unsigned long long)checksum);
	return fails ? 1 : 0;
}
