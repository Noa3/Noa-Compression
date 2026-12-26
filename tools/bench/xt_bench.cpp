// Transform tier on a raw block file (mip chain, Godot layout): size and decode speed against plain Zstandard.
// Usage: xt_bench <bc1|bc3|bc4|bc5|bc7|etc2|etc2a> <file> <w> <h> [level=19]
// Chunks follow the plan of the engine: a new chunk at every mip level of 64 KiB and more, up to 4 MiB per chunk.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../../include/noac/xt.h"
#include "zstd.h"

using namespace noac::xt;

static size_t z_compress(void *ctx, uint8_t *dst, size_t cap, const uint8_t *src, size_t n) {
	size_t r = ZSTD_compress(dst, cap, src, n, *(int *)ctx);
	return ZSTD_isError(r) ? SIZE_MAX : r;
}
static size_t z_decompress(void *, uint8_t *dst, size_t cap, const uint8_t *src, size_t n) {
	size_t r = ZSTD_decompress(dst, cap, src, n);
	return ZSTD_isError(r) ? SIZE_MAX : r;
}
static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

int main(int argc, char **argv) {
	if (argc < 5) return 1;
	std::string f = argv[1];
	Kind k = f == "bc1" ? Kind::BC1 : f == "bc3" ? Kind::BC3 : f == "bc4" ? Kind::BC4 : f == "bc5" ? Kind::BC5 : f == "bc7" ? Kind::BC7 : f == "etc2" ? Kind::ETC2_RGB : Kind::ETC2_RGBA;
	int level = argc > 5 ? atoi(argv[5]) : 19;
	int w = atoi(argv[3]), h = atoi(argv[4]);
	FILE *fp = fopen(argv[2], "rb");
	if (!fp) return 1;
	std::vector<uint8_t> raw;
	uint8_t buf[65536];
	size_t nr;
	while ((nr = fread(buf, 1, sizeof buf, fp)) > 0) raw.insert(raw.end(), buf, buf + nr);
	fclose(fp);
	const size_t bb = block_bytes(k);
	// chunk plan in blocks
	std::vector<std::pair<size_t, size_t>> chunks; // first block, count
	{
		std::vector<size_t> lvl; // blocks per level
		for (int mw = w, mh = h;; mw = mw > 1 ? mw / 2 : 1, mh = mh > 1 ? mh / 2 : 1) {
			lvl.push_back(size_t((mw + 3) / 4) * ((mh + 3) / 4));
			if (mw == 1 && mh == 1) break;
		}
		std::vector<size_t> seg_start{ 0 };
		size_t pos = 0;
		for (size_t i = 0; i < lvl.size(); i++) {
			if (i > 0 && lvl[i] * bb >= 65536) seg_start.push_back(pos);
			pos += lvl[i];
		}
		seg_start.push_back(pos);
		const size_t maxb = (4u << 20) / bb;
		for (size_t s = 0; s + 1 < seg_start.size(); s++) {
			size_t a = seg_start[s], b = seg_start[s + 1], len = b - a, pieces = (len + maxb - 1) / maxb;
			for (size_t p = 0; p < pieces; p++) chunks.push_back({ a + len * p / pieces, len * (p + 1) / pieces - len * p / pieces });
		}
	}
	size_t total_blocks = 0;
	for (auto &c : chunks) total_blocks += c.second;
	if (total_blocks * bb != raw.size()) {
		fprintf(stderr, "size mismatch: plan %zu blocks, file %zu bytes\n", total_blocks, raw.size());
		return 1;
	}
	Codec codec;
	codec.compress = z_compress;
	codec.decompress = z_decompress;
	codec.ctx = &level;
	size_t plain_total = 0, xt_total = 0, used_xt = 0;
	std::vector<std::vector<uint8_t>> packed(chunks.size()), plain_packed(chunks.size());
	for (size_t i = 0; i < chunks.size(); i++) {
		const uint8_t *in = raw.data() + chunks[i].first * bb;
		const size_t n = chunks[i].second;
		const size_t cap = 5 + ZSTD_compressBound(max_transformed_size(k, n) > n * bb ? max_transformed_size(k, n) : n * bb);
		std::vector<uint8_t> out(cap), scratch(encode_scratch_size(k, n, cap));
		size_t r = encode_chunk(codec, k, in, n, out.data(), cap, scratch.data());
		if (r == SIZE_MAX) { fprintf(stderr, "encode failed\n"); return 1; }
		out.resize(r);
		used_xt += out[0];
		xt_total += r;
		packed[i] = out;
		std::vector<uint8_t> pp(ZSTD_compressBound(n * bb));
		size_t pr = ZSTD_compress(pp.data(), pp.size(), in, n * bb, level);
		pp.resize(pr);
		plain_total += pr;
		plain_packed[i] = pp;
	}
	// decode: plain Zstandard, and the tier, single thread, best of 5 runs
	std::vector<uint8_t> back(raw.size());
	size_t maxn = 0;
	for (auto &c : chunks) if (c.second > maxn) maxn = c.second;
	std::vector<uint8_t> scratch(max_transformed_size(k, maxn));
	double best_plain = 1e9, best_xt = 1e9;
	for (int run = 0; run < 5; run++) {
		double t = now();
		for (size_t i = 0; i < chunks.size(); i++)
			if (ZSTD_decompress(back.data() + chunks[i].first * bb, chunks[i].second * bb, plain_packed[i].data(), plain_packed[i].size()) != chunks[i].second * bb) return 2;
		best_plain = std::min(best_plain, now() - t);
	}
	for (int run = 0; run < 5; run++) {
		std::memset(back.data(), 0, back.size());
		double t = now();
		for (size_t i = 0; i < chunks.size(); i++)
			if (!decode_chunk(codec, k, packed[i].data(), packed[i].size(), chunks[i].second, back.data() + chunks[i].first * bb, scratch.data())) return 3;
		best_xt = std::min(best_xt, now() - t);
	}
	const bool ok = back == raw;
	// transform alone
	double best_fwd = 1e9, best_inv = 1e9;
	{
		std::vector<uint8_t> tr(max_transformed_size(k, chunks.empty() ? 0 : maxn));
		for (int run = 0; run < 5; run++) {
			double t = now();
			size_t sink = 0;
			for (auto &c : chunks) sink += forward(k, raw.data() + c.first * bb, c.second, tr.data());
			best_fwd = std::min(best_fwd, now() - t);
			(void)sink;
		}
		for (int run = 0; run < 5; run++) {
			double t = now();
			for (auto &c : chunks) {
				size_t ts = forward(k, raw.data() + c.first * bb, c.second, tr.data());
				(void)ts;
			}
			(void)t;
		}
		// inverse only: time forward once per chunk outside the clock
		double acc = 0;
		for (auto &c : chunks) {
			size_t ts = forward(k, raw.data() + c.first * bb, c.second, tr.data());
			double t = now();
			bool r = inverse(k, tr.data(), ts, c.second, back.data() + c.first * bb);
			acc += now() - t;
			if (!r) return 4;
		}
		best_inv = acc;
	}
	const double mb = double(raw.size()) / 1e6;
	printf("raw=%zu zstd=%.2f%% xt=%.2f%% xtchunks=%zu/%zu roundtrip=%s zstd_dec=%.0fMB/s xt_dec=%.0fMB/s fwd=%.0fMB/s inv=%.0fMB/s\n", raw.size(), 100.0 * plain_total / raw.size(), 100.0 * xt_total / raw.size(), used_xt, chunks.size(), ok ? "OK" : "FAIL", mb / best_plain, mb / best_xt, mb / best_fwd, mb / best_inv);
	return ok ? 0 : 5;
}
