// BC1 (DXT1) model.
//  1. exact block candidates (left, up, hashed history) are tried first,
//  2. otherwise endpoints are predicted from neighbouring blocks and
//  3. indices are conditioned on the colours of the already decoded pixels next to the block.
#pragma once
#include <cstdlib>
#include <cstring>

#include "cand.h"

namespace noac {

struct Bc1Model {
	static constexpr int kTableBits = 18;
	UIntModel ep[2][3][4 * 3];
	Prob idx[4][2][3][5][5][4]; // pos class, mode, contrast class, L, U, tree
	CandSet full{ kTableBits }, eps{ kTableBits }, idxs{ kTableBits };
};

namespace bc1_detail {

inline uint32_t rd32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }
inline void wr32(uint8_t *p, uint32_t v) {
	p[0] = v & 255;
	p[1] = (v >> 8) & 255;
	p[2] = (v >> 16) & 255;
	p[3] = v >> 24;
}
inline int med(int a, int b, int c) {
	int mx = a > b ? a : b, mn = a < b ? a : b;
	if (c >= mx) return mn;
	if (c <= mn) return mx;
	return a + b - c;
}
inline int bucket_res(int r) {
	r = r < 0 ? -r : r;
	return r == 0 ? 0 : (r == 1 ? 1 : (r <= 3 ? 2 : 3));
}
inline void expand565(uint32_t c, int *rgb) {
	int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
	rgb[0] = (r << 3) | (r >> 2);
	rgb[1] = (g << 2) | (g >> 4);
	rgb[2] = (b << 3) | (b >> 2);
}
struct Palette {
	int c[4][3];
};
inline void make_palette(uint32_t c0, uint32_t c1, Palette &p) {
	expand565(c0, p.c[0]);
	expand565(c1, p.c[1]);
	for (int k = 0; k < 3; k++) {
		if (c0 > c1) {
			p.c[2][k] = (2 * p.c[0][k] + p.c[1][k]) / 3;
			p.c[3][k] = (p.c[0][k] + 2 * p.c[1][k]) / 3;
		} else {
			p.c[2][k] = (p.c[0][k] + p.c[1][k]) / 2;
			p.c[3][k] = 0;
		}
	}
}
inline int project(const Palette &p, const uint8_t *rgb) {
	int best = 0, bd = 1 << 30;
	for (int i = 0; i < 4; i++) {
		int dr = rgb[0] - p.c[i][0], dg = rgb[1] - p.c[i][1], db = rgb[2] - p.c[i][2];
		int d = dr * dr + dg * dg + db * db;
		if (d < bd) {
			bd = d;
			best = i;
		}
	}
	return best;
}

} // namespace bc1_detail

// Codes one BC1 surface of bw x bh blocks. `data` is read (encoder) or written (decoder).
template <class C>
void code_bc1(C &c, Bc1Model &m, int bw, int bh, uint8_t *data) {
	using namespace bc1_detail;
	const size_t nblk = size_t(bw) * bh;
	std::vector<int16_t> epv(size_t(bw) * (bh + 1) * 6, 0); // endpoint channel values per block, row 0 = border
	m.full.begin_surface(bw, bh);
	m.eps.begin_surface(bw, bh);
	m.idxs.begin_surface(bw, bh);
	std::vector<uint8_t> rowc(size_t(bw) * 4 * 3, 0); // bottom pixel row of the previous block row
	std::vector<uint8_t> rowc_next(size_t(bw) * 4 * 3, 0);
	for (int by = 0; by < bh; by++) {
		uint8_t leftc[4][3] = {};
		for (int bx = 0; bx < bw; bx++) {
			const size_t bi = size_t(by) * bw + bx;
			uint8_t *blk = data + bi * 8;
			uint32_t c0 = blk[0] | (blk[1] << 8), c1 = blk[2] | (blk[3] << 8);
			uint32_t idxw = rd32(blk + 4);
			uint64_t cur = uint64_t(c0) | (uint64_t(c1) << 16) | (uint64_t(idxw) << 32);

			uint32_t d0, d1, out_idx;
			uint64_t v;
			c.set_cat(0);
			int hit = m.full.code(c, bx, by, cur, v);
			if (hit >= 0) {
				d0 = uint32_t(v & 0xFFFF);
				d1 = uint32_t((v >> 16) & 0xFFFF);
				out_idx = uint32_t(v >> 32);
			} else {
				// ---- endpoints ----
				const uint64_t ep_cur = cur & 0xFFFFFFFFull;
				c.set_cat(1);
				if (m.eps.code(c, bx, by, ep_cur, v) >= 0) {
					d0 = uint32_t(v & 0xFFFF);
					d1 = uint32_t((v >> 16) & 0xFFFF);
				} else {
					int vals[2][3];
					int res[2][3];
					int enc_v[2][3] = { { int(c0 >> 11), int((c0 >> 5) & 63), int(c0 & 31) }, { int(c1 >> 11), int((c1 >> 5) & 63), int(c1 & 31) } };
					static const int maxv[3] = { 31, 63, 31 };
					for (int e = 0; e < 2; e++) {
						for (int k = 0; k < 3; k++) {
							const int16_t *L = bx > 0 ? &epv[(bi + bw - 1) * 6] : nullptr;
							const int16_t *U = by > 0 ? &epv[(bi) * 6] : nullptr;
							const int16_t *UL = (bx > 0 && by > 0) ? &epv[(bi - 1) * 6] : nullptr;
							int a = L ? L[e * 3 + k] : (U ? U[e * 3 + k] : 0);
							int b = U ? U[e * 3 + k] : a;
							int cc = UL ? UL[e * 3 + k] : (L ? a : b);
							const int pm = med(a, b, cc);
							int pred = pm;
							// colour correlation: the residual of the previous channel predicts this one
							if (k == 1) {
								pred += res[e][0] * 2;
							} else if (k == 2) {
								pred += res[e][1] / 2;
							} else if (e == 1) {
								pred += res[0][0] / 2;
							}
							pred = pred < 0 ? 0 : (pred > maxv[k] ? maxv[k] : pred);
							int act = abs(a - b);
							int actc = act == 0 ? 0 : (act <= 2 ? 1 : 2);
							int ctx = actc;
							int r = enc_v[e][k] - pred;
							uint32_t z = r >= 0 ? uint32_t(2 * r) : uint32_t(-2 * r - 1);
							c.set_cat(2);
							z = code_uint(c, m.ep[e][k][ctx], z);
							r = (z & 1) ? -int((z + 1) >> 1) : int(z >> 1);
							int vv = pred + r;
							vv = vv < 0 ? 0 : (vv > maxv[k] ? maxv[k] : vv);
							res[e][k] = vv - pm;
							vals[e][k] = vv;
						}
					}
					d0 = (vals[0][0] << 11) | (vals[0][1] << 5) | vals[0][2];
					d1 = (vals[1][0] << 11) | (vals[1][1] << 5) | vals[1][2];
				}
				m.eps.update(bx, by, uint64_t(d0) | (uint64_t(d1) << 16));

				// ---- indices ----
				c.set_cat(3);
				if (m.idxs.code(c, bx, by, idxw, v) >= 0) {
					out_idx = uint32_t(v);
				} else {
					c.set_cat(4);
					Palette pal;
					make_palette(d0, d1, pal);
					int projL[4], projU[4];
					for (int i = 0; i < 4; i++) {
						projL[i] = bx > 0 ? project(pal, leftc[i]) : 4;
						projU[i] = by > 0 ? project(pal, &rowc[(size_t(bx) * 4 + i) * 3]) : 4;
					}
					int dd = abs(pal.c[0][0] - pal.c[1][0]) + abs(pal.c[0][1] - pal.c[1][1]) + abs(pal.c[0][2] - pal.c[1][2]);
					int contrast = d0 == d1 ? 0 : (dd < 48 ? 1 : 2);
					int mode_i = d0 > d1 ? 1 : 0;
					int px[4][4];
					out_idx = 0;
					for (int y = 0; y < 4; y++) {
						for (int x = 0; x < 4; x++) {
							int L = x > 0 ? px[y][x - 1] : projL[y];
							int U = y > 0 ? px[y - 1][x] : projU[x];
							int pc = (x == 0 ? 2 : 0) + (y == 0 ? 1 : 0);
							Prob *pr = m.idx[pc][mode_i][contrast][L][U];
							int sym = (idxw >> (2 * (4 * y + x))) & 3;
							int b1 = c.code(pr[1], sym >> 1);
							int b0 = c.code(pr[2 + b1], sym & 1);
							sym = (b1 << 1) | b0;
							px[y][x] = sym;
							out_idx |= uint32_t(sym) << (2 * (4 * y + x));
						}
					}
				}
				m.idxs.update(bx, by, out_idx);
			}

			// ---- common bookkeeping (identical for enc and dec) ----
			if (C::is_decoder) {
				blk[0] = d0 & 255;
				blk[1] = d0 >> 8;
				blk[2] = d1 & 255;
				blk[3] = d1 >> 8;
				wr32(blk + 4, out_idx);
			}
			uint64_t full = uint64_t(d0) | (uint64_t(d1) << 16) | (uint64_t(out_idx) << 32);
			m.full.update(bx, by, full);
			if (hit >= 0) {
				m.eps.update(bx, by, uint64_t(d0) | (uint64_t(d1) << 16));
				m.idxs.update(bx, by, out_idx);
			}
			{
				int16_t *e = &epv[(bi + bw) * 6];
				e[0] = int16_t(d0 >> 11);
				e[1] = int16_t((d0 >> 5) & 63);
				e[2] = int16_t(d0 & 31);
				e[3] = int16_t(d1 >> 11);
				e[4] = int16_t((d1 >> 5) & 63);
				e[5] = int16_t(d1 & 31);
			}
			Palette pal;
			make_palette(d0, d1, pal);
			for (int i = 0; i < 4; i++) {
				int pl = (out_idx >> (2 * (4 * i + 3))) & 3;
				int pb = (out_idx >> (2 * (12 + i))) & 3;
				for (int k = 0; k < 3; k++) {
					leftc[i][k] = uint8_t(pal.c[pl][k]);
					rowc_next[(size_t(bx) * 4 + i) * 3 + k] = uint8_t(pal.c[pb][k]);
				}
			}
		}
		rowc.swap(rowc_next);
	}
}

} // namespace noac
