// BC7 model. A block is cut into the fields of the BC7 specification (mode, partition, rotation, index
// selector, endpoints, p-bits, indices) and every field is coded with its own adaptive contexts. Any 128-bit
// pattern is a valid input: the cut is a pure re-slicing of the bits, so packing the fields gives the
// original bytes back (invalid mode 0 blocks are stored raw).
#pragma once
#include <cstdlib>
#include <cstring>

#include "bc7_tables.h"
#include "cand.h"

namespace noac {

struct Blk128 {
	uint64_t a = 0, b = 0;
	bool operator==(const Blk128 &o) const { return a == o.a && b == o.b; }
};
inline uint64_t cand_key(const Blk128 &v) { return hash64(v.a) ^ (v.b * 0x9E3779B97F4A7C15ull); }

namespace bc7_detail {

struct Fields {
	int mode = 8; // 8 = invalid (stored raw)
	int part = 0, rot = 0, isel = 0;
	int ep[3][2][4] = {};
	int pb[3][2] = {};
	int sp[3] = {};
	int idx[2][16] = {};
	Blk128 raw;
};

struct BitReader {
	const Blk128 &b;
	int pos = 0;
	uint32_t get(int n) {
		uint32_t v = 0;
		for (int i = 0; i < n; i++, pos++) {
			uint64_t w = pos < 64 ? b.a : b.b;
			v |= uint32_t((w >> (pos & 63)) & 1) << i;
		}
		return v;
	}
};
struct BitWriter {
	Blk128 b;
	int pos = 0;
	void put(uint32_t v, int n) {
		for (int i = 0; i < n; i++, pos++) {
			uint64_t bit = (v >> i) & 1;
			if (pos < 64) b.a |= bit << pos;
			else if (pos < 128) b.b |= bit << (pos - 64);
		}
	}
};

// The widths of the two index sets and which pixels are anchors.
inline void index_layout(const Fields &f, int &nsets, int w[2]) {
	const ModeInfo &m = kModes[f.mode];
	nsets = m.ib2 ? 2 : 1;
	w[0] = m.ib;
	w[1] = m.ib2;
}

inline void parse(const Blk128 &blk, Fields &f) {
	f = Fields();
	f.raw = blk;
	if ((blk.a & 255) == 0) {
		return;
	}
	BitReader r{ blk };
	int mode = 0;
	while (!r.get(1)) mode++;
	f.mode = mode;
	const ModeInfo &m = kModes[mode];
	f.part = int(r.get(m.pb));
	f.rot = int(r.get(m.rb));
	f.isel = int(r.get(m.isb));
	for (int c = 0; c < 3; c++)
		for (int s = 0; s < m.ns; s++)
			for (int e = 0; e < 2; e++) f.ep[s][e][c] = int(r.get(m.cb));
	if (m.ab)
		for (int s = 0; s < m.ns; s++)
			for (int e = 0; e < 2; e++) f.ep[s][e][3] = int(r.get(m.ab));
	if (m.epb)
		for (int s = 0; s < m.ns; s++)
			for (int e = 0; e < 2; e++) f.pb[s][e] = int(r.get(1));
	if (m.spb)
		for (int s = 0; s < m.ns; s++) f.sp[s] = int(r.get(1));
	int nsets, w[2];
	index_layout(f, nsets, w);
	for (int k = 0; k < nsets; k++)
		for (int px = 0; px < 16; px++) {
			bool anchor = false;
			int s = k == 0 ? subset_of(m.ns, f.part, px) : 0;
			anchor = px == anchor_of(k == 0 ? m.ns : 1, f.part, s);
			f.idx[k][px] = int(r.get(anchor ? w[k] - 1 : w[k]));
		}
}

inline Blk128 pack(const Fields &f) {
	if (f.mode == 8) return f.raw;
	BitWriter wr;
	const ModeInfo &m = kModes[f.mode];
	wr.put(1u << f.mode, f.mode + 1);
	wr.put(uint32_t(f.part), m.pb);
	wr.put(uint32_t(f.rot), m.rb);
	wr.put(uint32_t(f.isel), m.isb);
	for (int c = 0; c < 3; c++)
		for (int s = 0; s < m.ns; s++)
			for (int e = 0; e < 2; e++) wr.put(uint32_t(f.ep[s][e][c]), m.cb);
	if (m.ab)
		for (int s = 0; s < m.ns; s++)
			for (int e = 0; e < 2; e++) wr.put(uint32_t(f.ep[s][e][3]), m.ab);
	if (m.epb)
		for (int s = 0; s < m.ns; s++)
			for (int e = 0; e < 2; e++) wr.put(uint32_t(f.pb[s][e]), 1);
	if (m.spb)
		for (int s = 0; s < m.ns; s++) wr.put(uint32_t(f.sp[s]), 1);
	int nsets, w[2];
	index_layout(f, nsets, w);
	for (int k = 0; k < nsets; k++)
		for (int px = 0; px < 16; px++) {
			int s = k == 0 ? subset_of(m.ns, f.part, px) : 0;
			bool anchor = px == anchor_of(k == 0 ? m.ns : 1, f.part, s);
			wr.put(uint32_t(f.idx[k][px]), anchor ? w[k] - 1 : w[k]);
		}
	return wr.b;
}

inline int med(int a, int b, int c) {
	int mx = a > b ? a : b, mn = a < b ? a : b;
	if (c >= mx) return mn;
	if (c <= mn) return mx;
	return a + b - c;
}

// What the next blocks see of a decoded block: endpoints normalised to 8 bit.
struct Nb {
	bool valid = false;
	uint8_t ns = 1;
	uint8_t norm[3][2][4] = {};
};
inline int to8(int v, int nb) {
	if (nb >= 8) return v;
	int x = v << (8 - nb);
	return x | (x >> nb);
}

} // namespace bc7_detail

struct Bc7Model {
	static constexpr int kTableBits = 14;
	Prob mode[9][9][16];
	Prob samepart[8][3];
	Prob part[8][64];
	Prob rot[4], isel[2];
	Prob pbit[8][7];
	UIntModel ep[8][4][3];
	Prob idx[3][4][2][2][17][16]; // width class, pos class, same-subset L, same-subset U, left value, tree
	Prob idx_anchor[5][16];
	Prob rawbit;
	CandSetT<Blk128> full{ kTableBits }, eps{ kTableBits }, idxs{ kTableBits };
};

template <class C>
void code_bc7(C &c, Bc7Model &m, int bw, int bh, uint8_t *data) {
	using namespace bc7_detail;
	m.full.begin_surface(bw, bh);
	m.eps.begin_surface(bw, bh);
	m.idxs.begin_surface(bw, bh);
	std::vector<Nb> nbs(size_t(bw) * bh);
	std::vector<uint8_t> modes(size_t(bw) * bh, 8), parts(size_t(bw) * bh, 0);
	for (int by = 0; by < bh; by++) {
		for (int bx = 0; bx < bw; bx++) {
			const size_t bi = size_t(by) * bw + bx;
			uint8_t *p = data + bi * 16;
			Blk128 cur;
			memcpy(&cur.a, p, 8);
			memcpy(&cur.b, p + 8, 8);
			Blk128 v;
			c.set_cat(0);
			int hit = m.full.code(c, bx, by, cur, v);
			Fields f;
			bool idx_done = false;
			if (hit >= 0) {
				parse(v, f);
				idx_done = true;
			} else {
				Fields pf;
				if (!C::is_decoder) parse(cur, pf);
				Blk128 ekey;
				if (!C::is_decoder) {
					Fields t = pf;
					memset(t.idx, 0, sizeof t.idx);
					ekey = pack(t);
				}
				c.set_cat(1);
				Blk128 ev;
				bool ep_hit = m.eps.code(c, bx, by, ekey, ev) >= 0;
				if (ep_hit) {
					parse(ev, f);
					if (!C::is_decoder) memcpy(f.idx, pf.idx, sizeof f.idx);
				} else {
					f = pf;
				}
				if (!ep_hit) {
				const int lm = bx > 0 ? modes[bi - 1] : 8, um = by > 0 ? modes[bi - bw] : 8;
				f.mode = int(code_tree(c, m.mode[lm][um], 4, uint32_t(f.mode)));
				if (f.mode > 8) f.mode = 8;
				if (f.mode == 8) {
					f.raw = cur;
					f.raw.a = c.direct(uint32_t(cur.a), 32) | (uint64_t(c.direct(uint32_t(cur.a >> 32), 32)) << 32);
					f.raw.b = c.direct(uint32_t(cur.b), 32) | (uint64_t(c.direct(uint32_t(cur.b >> 32), 32)) << 32);
				} else {
					const ModeInfo &mi = kModes[f.mode];
					if (mi.pb) {
						int lp = (bx > 0 && modes[bi - 1] == f.mode) ? parts[bi - 1] : -1;
						int up = (by > 0 && modes[bi - bw] == f.mode) ? parts[bi - bw] : -1;
						int cls = lp < 0 ? 0 : (lp == up ? 2 : 1);
						int ref = lp >= 0 ? lp : up;
						int same = 0;
						if (ref >= 0) same = c.code(m.samepart[f.mode][cls], f.part == ref ? 1 : 0);
						if (same) f.part = ref;
						else f.part = int(code_tree(c, m.part[f.mode], 6, uint32_t(f.part)));
					}
					if (mi.rb) f.rot = int(code_tree(c, m.rot, 2, uint32_t(f.rot)));
					if (mi.isb) f.isel = c.code(m.isel[0], f.isel);

					// neighbours for endpoint prediction
					const Nb *L = bx > 0 && nbs[bi - 1].valid ? &nbs[bi - 1] : nullptr;
					const Nb *U = by > 0 && nbs[bi - bw].valid ? &nbs[bi - bw] : nullptr;
					const Nb *UL = (bx > 0 && by > 0 && nbs[bi - bw - 1].valid) ? &nbs[bi - bw - 1] : nullptr;
					c.set_cat(2);
					const int ncomp = mi.ab ? 4 : 3;
					for (int s = 0; s < mi.ns; s++) {
						for (int e = 0; e < 2; e++) {
							int res[4] = { 0, 0, 0, 0 };
							for (int ch = 0; ch < ncomp; ch++) {
								int nbits = ch == 3 ? mi.ab : mi.cb;
								int pred;
								int act = 0;
								if (L || U) {
									int a = L ? L->norm[L->ns > s ? s : 0][e][ch] : U->norm[U->ns > s ? s : 0][e][ch];
									int b = U ? U->norm[U->ns > s ? s : 0][e][ch] : a;
									int cc = UL ? UL->norm[UL->ns > s ? s : 0][e][ch] : a;
									pred = med(a, b, cc) >> (8 - nbits);
									act = abs(a - b) >> (8 - nbits);
								} else if (e == 1) {
									pred = f.ep[s][0][ch];
								} else if (s > 0) {
									pred = f.ep[s - 1][e][ch];
								} else {
									pred = (1 << nbits) >> 1;
								}
								if (ch > 0 && ch < 3) pred += res[ch - 1] / 2;
								int maxv = (1 << nbits) - 1;
								pred = pred < 0 ? 0 : (pred > maxv ? maxv : pred);
								int actc = act == 0 ? 0 : (act <= 2 ? 1 : 2);
								int r = f.ep[s][e][ch] - pred;
								uint32_t z = r >= 0 ? uint32_t(2 * r) : uint32_t(-2 * r - 1);
								z = code_uint(c, m.ep[f.mode][ch][actc], z);
								r = (z & 1) ? -int((z + 1) >> 1) : int(z >> 1);
								int val = pred + r;
								val = val < 0 ? 0 : (val > maxv ? maxv : val);
								f.ep[s][e][ch] = val;
								res[ch] = val - pred;
							}
						}
					}
					if (mi.epb)
						for (int s = 0; s < mi.ns; s++)
							for (int e = 0; e < 2; e++) f.pb[s][e] = c.code(m.pbit[f.mode][e], f.pb[s][e]);
					if (mi.spb)
						for (int s = 0; s < mi.ns; s++) f.sp[s] = c.code(m.pbit[f.mode][2 + s], f.sp[s]);

				}
				}
				// indices
				if (f.mode < 8) {
					c.set_cat(3);
					const ModeInfo &mi = kModes[f.mode];
					Blk128 ikey, iv;
					if (!C::is_decoder) {
						for (int k = 0; k < 2; k++)
							for (int px = 0; px < 16; px++) (k ? ikey.b : ikey.a) |= uint64_t(f.idx[k][px] & 15) << (4 * px);
					}
					if (m.idxs.code(c, bx, by, ikey, iv) >= 0) {
						for (int k = 0; k < 2; k++)
							for (int px = 0; px < 16; px++) f.idx[k][px] = int(((k ? iv.b : iv.a) >> (4 * px)) & 15);
					} else {
						int nsets, w[2];
						index_layout(f, nsets, w);
						for (int k = 0; k < nsets; k++) {
							const int wd = w[k];
							const int wc = wd - 2;
							for (int px = 0; px < 16; px++) {
								int x = px & 3, y = px >> 2;
								int s2 = k == 0 ? subset_of(mi.ns, f.part, px) : 0;
								bool anchor = px == anchor_of(k == 0 ? mi.ns : 1, f.part, s2);
								if (anchor) {
									f.idx[k][px] = int(code_tree(c, m.idx_anchor[wd], wd - 1, uint32_t(f.idx[k][px])));
									continue;
								}
								int Lv = x > 0 ? f.idx[k][px - 1] : 16;
								int Uv = y > 0 ? f.idx[k][px - 4] : 16;
								int sl = (k == 0 && x > 0 && subset_of(mi.ns, f.part, px - 1) == s2) ? 1 : 0;
								int su = (k == 0 && y > 0 && subset_of(mi.ns, f.part, px - 4) == s2) ? 1 : 0;
								int pc = (x == 0 ? 2 : 0) + (y == 0 ? 1 : 0);
								int ctxv = (Lv != 16 && Uv != 16 && wd == 2) ? Lv * 4 + Uv : (Lv != 16 ? Lv : Uv);
								Prob *pr = m.idx[wc][pc][sl][su][ctxv];
								f.idx[k][px] = int(code_tree(c, pr, wd, uint32_t(f.idx[k][px])));
							}
						}
					}
				}
			}
			(void)idx_done;
			// bookkeeping
			Blk128 outb = pack(f);
			if (C::is_decoder) {
				memcpy(p, &outb.a, 8);
				memcpy(p + 8, &outb.b, 8);
			}
			m.full.update(bx, by, outb);
			{
				Fields t = f;
				Blk128 ekey, ikey;
				memset(t.idx, 0, sizeof t.idx);
				if (f.mode < 8) {
					ekey = pack(t);
					for (int k = 0; k < 2; k++)
						for (int px = 0; px < 16; px++) (k ? ikey.b : ikey.a) |= uint64_t(f.idx[k][px] & 15) << (4 * px);
				} else {
					ekey = outb;
				}
				m.eps.update(bx, by, ekey);
				m.idxs.update(bx, by, ikey);
			}
			modes[bi] = uint8_t(f.mode);
			parts[bi] = uint8_t(f.part);
			Nb &nb = nbs[bi];
			nb.valid = f.mode < 8;
			if (nb.valid) {
				const ModeInfo &mi = kModes[f.mode];
				nb.ns = mi.ns;
				for (int s = 0; s < mi.ns; s++)
					for (int e = 0; e < 2; e++)
						for (int ch = 0; ch < 4; ch++) nb.norm[s][e][ch] = uint8_t(ch == 3 && !mi.ab ? 255 : to8(f.ep[s][e][ch], ch == 3 ? mi.ab : mi.cb));
			}
		}
	}
}

} // namespace noac
