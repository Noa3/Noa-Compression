// BC4 / BC5 channel model (one 8-byte block per 4x4 pixels: two 8 bit endpoints, 16 x 3 bit indices).
// BC5 is two independent BC4 channels interleaved in 16-byte blocks (stride 16).
#pragma once
#include <cstdlib>
#include <cstring>

#include "cand.h"

namespace noac {

struct Bc4Model {
	static constexpr int kTableBits = 14;
	UIntModel ep[2][3];
	Prob idx[4][2][4][9][9][8];
	CandSet full{ kTableBits }, eps{ kTableBits }, idxs{ kTableBits };
};

namespace bc4_detail {

inline void make_palette(int e0, int e1, int *p) {
	p[0] = e0;
	p[1] = e1;
	if (e0 > e1) {
		for (int i = 1; i <= 6; i++) {
			p[1 + i] = ((7 - i) * e0 + i * e1 + 3) / 7;
		}
	} else {
		for (int i = 1; i <= 4; i++) {
			p[1 + i] = ((5 - i) * e0 + i * e1 + 2) / 5;
		}
		p[6] = 0;
		p[7] = 255;
	}
}
inline int project(const int *pal, int v) {
	int best = 0, bd = 1 << 30;
	for (int i = 0; i < 8; i++) {
		int d = abs(v - pal[i]);
		if (d < bd) {
			bd = d;
			best = i;
		}
	}
	return best;
}
inline int med(int a, int b, int c) {
	int mx = a > b ? a : b, mn = a < b ? a : b;
	if (c >= mx) return mn;
	if (c <= mn) return mx;
	return a + b - c;
}

} // namespace bc4_detail

// `data` points to the first block, `stride` is the distance between blocks (8 for BC4, 16 for BC5).
template <class C>
void code_bc4(C &c, Bc4Model &m, int bw, int bh, uint8_t *data, int stride) {
	using namespace bc4_detail;
	m.full.begin_surface(bw, bh);
	m.eps.begin_surface(bw, bh);
	m.idxs.begin_surface(bw, bh);
	std::vector<uint8_t> epv(size_t(bw) * (bh + 1) * 2, 0);
	std::vector<uint8_t> rowc(size_t(bw) * 4, 0), rowc_next(size_t(bw) * 4, 0);
	for (int by = 0; by < bh; by++) {
		uint8_t leftc[4] = {};
		for (int bx = 0; bx < bw; bx++) {
			const size_t bi = size_t(by) * bw + bx;
			uint8_t *blk = data + bi * stride;
			uint64_t cur = 0;
			for (int i = 0; i < 8; i++) {
				cur |= uint64_t(blk[i]) << (8 * i);
			}
			int d0, d1;
			uint64_t out_idx; // 48 bits
			uint64_t v;
			c.set_cat(0);
			int hit = m.full.code(c, bx, by, cur, v);
			if (hit >= 0) {
				d0 = int(v & 255);
				d1 = int((v >> 8) & 255);
				out_idx = v >> 16;
			} else {
				c.set_cat(1);
				if (m.eps.code(c, bx, by, cur & 0xFFFF, v) >= 0) {
					d0 = int(v & 255);
					d1 = int((v >> 8) & 255);
				} else {
					int vals[2], res[2];
					int enc_v[2] = { int(cur & 255), int((cur >> 8) & 255) };
					for (int e = 0; e < 2; e++) {
						const uint8_t *L = bx > 0 ? &epv[(bi + bw - 1) * 2] : nullptr;
						const uint8_t *U = by > 0 ? &epv[bi * 2] : nullptr;
						const uint8_t *UL = (bx > 0 && by > 0) ? &epv[(bi - 1) * 2] : nullptr;
						int a = L ? L[e] : (U ? U[e] : 0);
						int b = U ? U[e] : a;
						int cc = UL ? UL[e] : (L ? a : b);
						const int pm = med(a, b, cc);
						int pred = pm + (e == 1 ? res[0] : 0);
						pred = pred < 0 ? 0 : (pred > 255 ? 255 : pred);
						int act = abs(a - b);
						int actc = act == 0 ? 0 : (act <= 3 ? 1 : 2);
						int r = enc_v[e] - pred;
						uint32_t z = r >= 0 ? uint32_t(2 * r) : uint32_t(-2 * r - 1);
						c.set_cat(2);
						z = code_uint(c, m.ep[e][actc], z);
						r = (z & 1) ? -int((z + 1) >> 1) : int(z >> 1);
						int vv = pred + r;
						vv = vv < 0 ? 0 : (vv > 255 ? 255 : vv);
						res[e] = vv - pm;
						vals[e] = vv;
					}
					d0 = vals[0];
					d1 = vals[1];
				}
				m.eps.update(bx, by, uint64_t(d0) | (uint64_t(d1) << 8));
				c.set_cat(3);
				uint64_t idxw = cur >> 16;
				if (m.idxs.code(c, bx, by, idxw, v) >= 0) {
					out_idx = v;
				} else {
					c.set_cat(4);
					int pal[8];
					make_palette(d0, d1, pal);
					int projL[4], projU[4];
					for (int i = 0; i < 4; i++) {
						projL[i] = bx > 0 ? project(pal, leftc[i]) : 8;
						projU[i] = by > 0 ? project(pal, rowc[size_t(bx) * 4 + i]) : 8;
					}
					int dd = abs(d0 - d1);
					int contrast = dd == 0 ? 0 : (dd < 8 ? 1 : (dd < 32 ? 2 : 3));
					int mode_i = d0 > d1 ? 1 : 0;
					int px[4][4];
					out_idx = 0;
					for (int y = 0; y < 4; y++) {
						for (int x = 0; x < 4; x++) {
							int L = x > 0 ? px[y][x - 1] : projL[y];
							int U = y > 0 ? px[y - 1][x] : projU[x];
							int pc = (x == 0 ? 2 : 0) + (y == 0 ? 1 : 0);
							Prob *pr = m.idx[pc][mode_i][contrast][L][U];
							int sym = int((idxw >> (3 * (4 * y + x))) & 7);
							sym = int(code_tree(c, pr, 3, uint32_t(sym)));
							px[y][x] = sym;
							out_idx |= uint64_t(sym) << (3 * (4 * y + x));
						}
					}
				}
				m.idxs.update(bx, by, out_idx);
			}
			if (C::is_decoder) {
				blk[0] = uint8_t(d0);
				blk[1] = uint8_t(d1);
				for (int i = 0; i < 6; i++) {
					blk[2 + i] = uint8_t(out_idx >> (8 * i));
				}
			}
			uint64_t full = uint64_t(d0) | (uint64_t(d1) << 8) | (out_idx << 16);
			m.full.update(bx, by, full);
			if (hit >= 0) {
				m.eps.update(bx, by, uint64_t(d0) | (uint64_t(d1) << 8));
				m.idxs.update(bx, by, out_idx);
			}
			epv[(bi + bw) * 2] = uint8_t(d0);
			epv[(bi + bw) * 2 + 1] = uint8_t(d1);
			int pal[8];
			make_palette(d0, d1, pal);
			for (int i = 0; i < 4; i++) {
				leftc[i] = uint8_t(pal[(out_idx >> (3 * (4 * i + 3))) & 7]);
				rowc_next[size_t(bx) * 4 + i] = uint8_t(pal[(out_idx >> (3 * (12 + i))) & 7]);
			}
		}
		rowc.swap(rowc_next);
	}
}

} // namespace noac
