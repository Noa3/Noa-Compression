// Meshes: Zstandard on raw vertex/index data vs byte shuffle vs the meshoptimizer codec (MIT, already in the engine
// tree), alone and followed by Zstandard, with and without vertex cache / fetch optimisation.
// Usage: mesh_bench <prefix>...   (prefix.vtx = interleaved vertices of 24 bytes, prefix.idx32 = uint32 triangle list)
// Build: see Makefile target build/mesh_bench (needs the engine's thirdparty/meshoptimizer and zstd).
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "meshoptimizer.h"
#include "zstd.h"

static std::vector<uint8_t> rd(const std::string &p) {
	std::vector<uint8_t> v;
	FILE *f = fopen(p.c_str(), "rb");
	if (!f) return v;
	uint8_t b[65536];
	size_t n;
	while ((n = fread(b, 1, sizeof b, f)) > 0) v.insert(v.end(), b, b + n);
	fclose(f);
	return v;
}
static size_t zs(const void *d, size_t n) {
	std::vector<uint8_t> o(ZSTD_compressBound(n));
	return ZSTD_compress(o.data(), o.size(), d, n, 19);
}
static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static size_t shuffle_zs(const uint8_t *d, size_t n, size_t stride) { // byte planes
	std::vector<uint8_t> t(n);
	size_t cnt = n / stride;
	for (size_t i = 0; i < cnt; i++)
		for (size_t p = 0; p < stride; p++) t[p * cnt + i] = d[i * stride + p];
	return zs(t.data(), n);
}

struct Tot {
	double raw = 0, z = 0, sh = 0, mo = 0, mz = 0, dec_mo = 0, dec_z = 0, dec_mz = 0;
};

static void run(const std::string &pre, bool optimize, Tot &T) {
	std::vector<uint8_t> vb = rd(pre + ".vtx"), ib8 = rd(pre + ".idx32");
	const size_t stride = 24, nv = vb.size() / stride, ni = ib8.size() / 4;
	std::vector<unsigned> idx(ni);
	memcpy(idx.data(), ib8.data(), ni * 4);
	if (optimize) {
		std::vector<unsigned> o(ni);
		meshopt_optimizeVertexCache(o.data(), idx.data(), ni, nv);
		idx = o;
		std::vector<uint8_t> nvb(vb.size());
		size_t nn = meshopt_optimizeVertexFetch(nvb.data(), idx.data(), ni, vb.data(), nv, stride);
		nvb.resize(nn * stride);
		vb = nvb;
	}
	const size_t nvv = vb.size() / stride;
	std::vector<uint8_t> ibraw;
	const bool u16 = nvv < 65536;
	if (u16) {
		ibraw.resize(ni * 2);
		for (size_t i = 0; i < ni; i++) { uint16_t v = uint16_t(idx[i]); memcpy(&ibraw[i * 2], &v, 2); }
	} else {
		ibraw.resize(ni * 4);
		memcpy(ibraw.data(), idx.data(), ni * 4);
	}
	const double raw = double(vb.size() + ibraw.size());
	T.raw += raw;
	T.z += double(zs(vb.data(), vb.size()) + zs(ibraw.data(), ibraw.size()));
	T.sh += double(shuffle_zs(vb.data(), vb.size(), stride) + zs(ibraw.data(), ibraw.size()));
	std::vector<uint8_t> ev(meshopt_encodeVertexBufferBound(nvv, stride)), ei(meshopt_encodeIndexBufferBound(ni, nvv));
	ev.resize(meshopt_encodeVertexBuffer(ev.data(), ev.size(), vb.data(), nvv, stride));
	ei.resize(meshopt_encodeIndexBuffer(ei.data(), ei.size(), idx.data(), ni));
	T.mo += double(ev.size() + ei.size());
	T.mz += double(zs(ev.data(), ev.size()) + zs(ei.data(), ei.size()));
	// decode speed (bytes of raw data per second), best of 20
	std::vector<uint8_t> dv(vb.size());
	std::vector<unsigned> di(ni);
	double best = 1e9;
	for (int r = 0; r < 20; r++) {
		double t = now();
		meshopt_decodeVertexBuffer(dv.data(), nvv, stride, ev.data(), ev.size());
		meshopt_decodeIndexBuffer(di.data(), ni, 4, ei.data(), ei.size());
		best = std::min(best, now() - t);
	}
	T.dec_mo += best;
	std::vector<uint8_t> zv(ZSTD_compressBound(vb.size())), zi(ZSTD_compressBound(ibraw.size()));
	zv.resize(ZSTD_compress(zv.data(), zv.size(), vb.data(), vb.size(), 19));
	zi.resize(ZSTD_compress(zi.data(), zi.size(), ibraw.data(), ibraw.size(), 19));
	std::vector<uint8_t> o1(vb.size()), o2(ibraw.size());
	best = 1e9;
	for (int r = 0; r < 20; r++) {
		double t = now();
		ZSTD_decompress(o1.data(), o1.size(), zv.data(), zv.size());
		ZSTD_decompress(o2.data(), o2.size(), zi.data(), zi.size());
		best = std::min(best, now() - t);
	}
	T.dec_z += best;
	std::vector<uint8_t> zev(ZSTD_compressBound(ev.size())), zei(ZSTD_compressBound(ei.size()));
	zev.resize(ZSTD_compress(zev.data(), zev.size(), ev.data(), ev.size(), 19));
	zei.resize(ZSTD_compress(zei.data(), zei.size(), ei.data(), ei.size(), 19));
	std::vector<uint8_t> e1(ev.size()), e2(ei.size());
	best = 1e9;
	for (int r = 0; r < 20; r++) {
		double t = now();
		ZSTD_decompress(e1.data(), e1.size(), zev.data(), zev.size());
		ZSTD_decompress(e2.data(), e2.size(), zei.data(), zei.size());
		meshopt_decodeVertexBuffer(dv.data(), nvv, stride, e1.data(), e1.size());
		meshopt_decodeIndexBuffer(di.data(), ni, 4, e2.data(), e2.size());
		best = std::min(best, now() - t);
	}
	T.dec_mz += best;
}

int main(int argc, char **argv) {
	for (int opt = 0; opt < 2; opt++) {
		Tot T;
		for (int i = 1; i < argc; i++) run(argv[i], opt, T);
		printf("%s: raw %.1f MB | zstd19 %.1f%% | byte planes+zstd %.1f%% | meshopt %.1f%% | meshopt+zstd %.1f%% | decode MB/s zstd %.0f meshopt %.0f meshopt+zstd %.0f\n", opt ? "optimised order" : "as imported", T.raw / 1e6, 100 * T.z / T.raw, 100 * T.sh / T.raw, 100 * T.mo / T.raw, 100 * T.mz / T.raw, T.raw / 1e6 / T.dec_z, T.raw / 1e6 / T.dec_mo, T.raw / 1e6 / T.dec_mz);
	}
}
