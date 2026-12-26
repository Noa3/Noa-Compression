// Experiment: predictive transform (no entropy coder) for BC1/BC4/BC5. Writes planar residual streams;
// the sizes after Zstandard tell how much of the model gain survives at Zstandard decode speed.
// Usage: xform_bc <bc1|bc4|bc5> <in> <w> <h> <outprefix>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../../src/bc1.h"
#include "../../src/bc4.h"

using namespace noac;

static int med3(int a, int b, int c) { return bc1_detail::med(a, b, c); }

int main(int argc, char **argv) {
	std::string fmt = argv[1];
	int w = atoi(argv[3]), h = atoi(argv[4]);
	FILE *f = fopen(argv[2], "rb");
	std::vector<uint8_t> raw;
	uint8_t buf[65536];
	size_t n;
	while ((n = fread(buf, 1, sizeof buf, f)) > 0) raw.insert(raw.end(), buf, buf + n);
	fclose(f);
	int stride = fmt == "bc5" ? 16 : 8;
	std::vector<std::vector<uint8_t>> planes(12);
	size_t ofs = 0;
	for (int mw = w, mh = h;; mw = mw > 1 ? mw / 2 : 1, mh = mh > 1 ? mh / 2 : 1) {
		int bw = (mw + 3) / 4, bh = (mh + 3) / 4;
		if (fmt == "bc1") {
			using namespace bc1_detail;
			static const int T[4] = { 0, 3, 1, 2 };
			std::vector<int16_t> epv(size_t(bw) * (bh + 1) * 6, 0);
			std::vector<uint8_t> rowc(size_t(bw) * 12, 0), rowc_next(size_t(bw) * 12, 0);
			for (int by = 0; by < bh; by++) {
				uint8_t leftc[4][3] = {};
				for (int bx = 0; bx < bw; bx++) {
					size_t bi = size_t(by) * bw + bx;
					const uint8_t *blk = &raw[ofs + bi * 8];
					uint32_t c0 = blk[0] | (blk[1] << 8), c1 = blk[2] | (blk[3] << 8), idxw = rd32(blk + 4);
					int ev[2][3] = { { int(c0 >> 11), int((c0 >> 5) & 63), int(c0 & 31) }, { int(c1 >> 11), int((c1 >> 5) & 63), int(c1 & 31) } };
					int res[2][3];
					static const int maxv[3] = { 31, 63, 31 };
					for (int e = 0; e < 2; e++)
						for (int k = 0; k < 3; k++) {
							const int16_t *L = bx > 0 ? &epv[(bi + bw - 1) * 6] : nullptr;
							const int16_t *U = by > 0 ? &epv[bi * 6] : nullptr;
							const int16_t *UL = (bx > 0 && by > 0) ? &epv[(bi - 1) * 6] : nullptr;
							int a = L ? L[e * 3 + k] : (U ? U[e * 3 + k] : 0), b = U ? U[e * 3 + k] : a, cc = UL ? UL[e * 3 + k] : (L ? a : b);
							int pm = med(a, b, cc), pred = pm;
							if (k == 1) pred += res[e][0] * 2; else if (k == 2) pred += res[e][1] / 2; else if (e == 1) pred += res[0][0] / 2;
							pred = pred < 0 ? 0 : (pred > maxv[k] ? maxv[k] : pred);
							int r = ev[e][k] - pred;
							planes[e * 3 + k].push_back(uint8_t(r & 63));
							res[e][k] = ev[e][k] - pm;
						}
					Palette pal;
					make_palette(c0, c1, pal);
					int projL[4], projU[4];
					for (int i = 0; i < 4; i++) {
						projL[i] = bx > 0 ? T[project(pal, leftc[i])] : -1;
						projU[i] = by > 0 ? T[project(pal, &rowc[(size_t(bx) * 4 + i) * 3])] : -1;
					}
					int t[4][4];
					uint8_t rows[4] = { 0, 0, 0, 0 };
					for (int y = 0; y < 4; y++)
						for (int x = 0; x < 4; x++) {
							int tl = x > 0 ? t[y][x - 1] : projL[y];
							int tu = y > 0 ? t[y - 1][x] : projU[x];
							int tul = (x > 0 && y > 0) ? t[y - 1][x - 1] : (tl >= 0 ? tl : tu);
							if (tl < 0) tl = tu >= 0 ? tu : 0;
							if (tu < 0) tu = tl;
							if (tul < 0) tul = tl;
							int pred = med3(tl, tu, tul);
							int idx = (idxw >> (2 * (4 * y + x))) & 3;
							t[y][x] = T[idx];
							rows[y] |= ((T[idx] - pred) & 3) << (2 * x);
						}
					for (int y = 0; y < 4; y++) planes[6 + y].push_back(rows[y]);
					for (int i = 0; i < 4; i++)
						for (int k = 0; k < 3; k++) {
							int pl = (idxw >> (2 * (4 * i + 3))) & 3, pb = (idxw >> (2 * (12 + i))) & 3;
							leftc[i][k] = uint8_t(pal.c[pl][k]);
							rowc_next[(size_t(bx) * 4 + i) * 3 + k] = uint8_t(pal.c[pb][k]);
						}
					int16_t *e = &epv[(bi + bw) * 6];
					e[0] = c0 >> 11; e[1] = (c0 >> 5) & 63; e[2] = c0 & 31; e[3] = c1 >> 11; e[4] = (c1 >> 5) & 63; e[5] = c1 & 31;
				}
				rowc.swap(rowc_next);
			}
		} else {
			using namespace bc4_detail;
			for (int ch = 0; ch < stride / 8; ch++) {
				std::vector<uint8_t> epv(size_t(bw) * (bh + 1) * 2, 0), rowc(size_t(bw) * 4, 0), rowc_next(size_t(bw) * 4, 0);
				for (int by = 0; by < bh; by++) {
					uint8_t leftc[4] = {};
					for (int bx = 0; bx < bw; bx++) {
						size_t bi = size_t(by) * bw + bx;
						const uint8_t *blk = &raw[ofs + bi * stride + 8 * ch];
						uint64_t cur = 0;
						for (int i = 0; i < 8; i++) cur |= uint64_t(blk[i]) << (8 * i);
						int e0 = int(cur & 255), e1 = int((cur >> 8) & 255), res0 = 0;
						for (int e = 0; e < 2; e++) {
							const uint8_t *L = bx > 0 ? &epv[(bi + bw - 1) * 2] : nullptr;
							const uint8_t *U = by > 0 ? &epv[bi * 2] : nullptr;
							const uint8_t *UL = (bx > 0 && by > 0) ? &epv[(bi - 1) * 2] : nullptr;
							int a = L ? L[e] : (U ? U[e] : 0), b = U ? U[e] : a, cc = UL ? UL[e] : (L ? a : b);
							int pm = med(a, b, cc), pred = pm + (e == 1 ? res0 : 0);
							pred = pred < 0 ? 0 : (pred > 255 ? 255 : pred);
							int v = e ? e1 : e0;
							planes[ch * 8 + e].push_back(uint8_t(v - pred));
							if (e == 0) res0 = v - pm;
						}
						int pal[8];
						make_palette(e0, e1, pal);
						int T[8], k = 0;
						// ramp position of each index
						if (e0 > e1) { int order[8] = { 0, 2, 3, 4, 5, 6, 7, 1 }; for (int i = 0; i < 8; i++) T[order[i]] = i; }
						else { int order[8] = { 0, 2, 3, 4, 5, 1, 6, 7 }; for (int i = 0; i < 8; i++) T[order[i]] = i; }
						(void)k;
						int projL[4], projU[4];
						for (int i = 0; i < 4; i++) {
							projL[i] = bx > 0 ? T[project(pal, leftc[i])] : -1;
							projU[i] = by > 0 ? T[project(pal, rowc[size_t(bx) * 4 + i])] : -1;
						}
						int t[4][4];
						uint8_t rowb[4][2] = {};
						uint32_t rbits[4] = { 0, 0, 0, 0 };
						for (int y = 0; y < 4; y++)
							for (int x = 0; x < 4; x++) {
								int tl = x > 0 ? t[y][x - 1] : projL[y];
								int tu = y > 0 ? t[y - 1][x] : projU[x];
								int tul = (x > 0 && y > 0) ? t[y - 1][x - 1] : (tl >= 0 ? tl : tu);
								if (tl < 0) tl = tu >= 0 ? tu : 0;
								if (tu < 0) tu = tl;
								if (tul < 0) tul = tl;
								int pred = med3(tl, tu, tul);
								int idx = int((cur >> (16 + 3 * (4 * y + x))) & 7);
								t[y][x] = T[idx];
								rbits[y] |= uint32_t((T[idx] - pred) & 7) << (3 * x);
							}
						(void)rowb;
						// 12 bits per row -> two bytes
						for (int y = 0; y < 4; y++) { planes[ch * 8 + 2 + y].push_back(rbits[y] & 255); planes[ch * 8 + 6 + (y & 1)].push_back(uint8_t(rbits[y] >> 8)); }
						for (int i = 0; i < 4; i++) {
							leftc[i] = uint8_t(pal[(cur >> (16 + 3 * (4 * i + 3))) & 7]);
							rowc_next[size_t(bx) * 4 + i] = uint8_t(pal[(cur >> (16 + 3 * (12 + i))) & 7]);
						}
						epv[(bi + bw) * 2] = uint8_t(e0);
						epv[(bi + bw) * 2 + 1] = uint8_t(e1);
					}
					rowc.swap(rowc_next);
				}
			}
		}
		ofs += size_t(bw) * bh * stride;
		if (mw == 1 && mh == 1) break;
	}
	for (int i = 0; i < 12; i++) {
		if (planes[i].empty()) continue;
		std::string p = std::string(argv[5]) + "." + std::to_string(i);
		FILE *o = fopen(p.c_str(), "wb");
		fwrite(planes[i].data(), 1, planes[i].size(), o);
		fclose(o);
	}
	return 0;
}
