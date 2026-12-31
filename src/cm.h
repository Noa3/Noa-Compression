// noac maximum-mode back end: a general context-mixing byte coder (own code, no third-party source).
// Slow on purpose (about 1-2 MB/s both ways): meant for a one-time unpack at install, not for streaming.
// Layout: N hashed context models (nibble buckets of adaptive probabilities) + a match model,
// mixed by a 2-layer logistic mixer, refined by two APM stages, coded with a binary arithmetic coder.
// Round trip is bit exact; the decoder never reads outside the input (bounds checked).
#pragma once
#include <cstdint>
#include <cstring>
#include <cmath>
#include <vector>
#include <string>

namespace noac {
namespace cm {

struct Profile {
	// Each mask selects previous bytes: bit k set = byte at distance k+1 is part of the context.
	std::vector<uint32_t> masks;
	int stride = 0; // >0: add contexts from the byte one record above (fixed-size records)
	bool word = false; // add word-hash contexts (text)
	int hash_bits = 22; // log2 of slots per context table (x4 bytes)
	int match_min = 6; // minimal match length for the match model
	int align = 0; // 2 or 4: add (position mod align) to every context (fixed-width instruction sets)
};

inline Profile profile_text() {
	Profile p;
	p.masks = {0x1, 0x3, 0x7, 0xF, 0x1F, 0x3F};
	p.word = true;
	return p;
}
inline Profile profile_binary() {
	Profile p;
	p.masks = {0x1, 0x3, 0x7, 0xF, 0x3F, 0x6, 0x5, 0xA, 0xC, 0x1F};
	return p;
}

namespace detail {

static inline int squash(int d) {
	static int16_t t[4096];
	static bool init = false;
	if (!init) {
		for (int i = 0; i < 4096; i++) {
			double x = (i - 2048) / 256.0;
			int v = (int)(4096.0 / (1.0 + std::exp(-x)));
			t[i] = (int16_t)(v > 4095 ? 4095 : (v < 1 ? 1 : v));
		}
		init = true;
	}
	if (d > 2047) d = 2047;
	if (d < -2047) d = -2047;
	return t[d + 2048];
}
static inline int stretch(int p) {
	static int16_t t[4096];
	static bool init = false;
	if (!init) {
		int pi = 0;
		for (int x = -2047; x <= 2047; x++) {
			int v = squash(x);
			for (int i = pi; i <= v; i++) t[i] = (int16_t)x;
			pi = v + 1;
		}
		for (int i = pi; i < 4096; i++) t[i] = 2047;
		init = true;
	}
	return t[p];
}

struct Rec {
	int32_t r[1024];
	Rec() {
		for (int i = 0; i < 1024; i++) r[i] = (int32_t)(65536.0 / (i + 1.6));
	}
};

// Adaptive probability slot: 22-bit probability, 10-bit count.
static inline void slot_update(uint32_t &s, int y, int limit, const Rec &rc) {
	int n = s & 1023;
	int32_t p = (int32_t)(s >> 10);
	int32_t target = y ? (1 << 22) - 1 : 0;
	p += (int32_t)(((int64_t)(target - p) * rc.r[n]) >> 16);
	if (n < limit) n++;
	s = ((uint32_t)p << 10) | (uint32_t)n;
}

struct Predictor {
	Profile prof;
	Rec rc;
	int nctx = 0;
	std::vector<std::vector<uint32_t>> tab; // per context: buckets of 16 slots (slot 0 = check)
	std::vector<uint32_t *> cur; // current bucket per context
	std::vector<uint32_t> hctx; // per context hash at byte boundary
	std::vector<uint8_t> hist; // history (all bytes so far)
	uint32_t c0 = 1, bitpos = 0, c4 = 0;
	// match model
	std::vector<uint32_t> mtab;
	uint32_t mptr = 0, mlen = 0, mhash_bits = 22;
	uint32_t msm[64 * 2];
	int mexp = -1; // expected bit or -1
	// mixer
	int ninputs = 0;
	std::vector<int32_t> w1, w2, w3, wf;
	std::vector<int> in;
	int sel1 = 0, sel2 = 0, sel3 = 0;
	int pr1 = 2048, pr2 = 2048, pr3 = 2048, prf = 2048;
	int st1 = 0, st2 = 0, st3 = 0;
	// APM
	std::vector<uint16_t> a1, a2;
	int ai1 = 0, ai2 = 0, pa1 = 0, pa2 = 0;
	int pfinal = 2048;
	uint32_t wordh = 0, prevword = 0;
	int idx_order0 = 0;
	std::vector<uint32_t> o0; // order-0: 256 slots

	explicit Predictor(const Profile &p, size_t expected) : prof(p) {
		int ctxs = (int)prof.masks.size();
		if (prof.word) ctxs += 2;
		if (prof.stride > 0) ctxs += 2;
		nctx = ctxs;
		int hb = prof.hash_bits;
		// shrink tables for small inputs
		while (hb > 16 && ((size_t)1 << hb) > expected * 8) hb--;
		tab.resize(nctx);
		for (int i = 0; i < nctx; i++) tab[i].assign((size_t)1 << hb, 0);
		prof.hash_bits = hb;
		cur.assign(nctx, nullptr);
		hctx.assign(nctx, 0);
		o0.assign(256, (1u << 31));
		mhash_bits = hb > 22 ? 22 : hb;
		mtab.assign((size_t)1 << mhash_bits, 0);
		for (int i = 0; i < 128; i++) msm[i] = (1u << 31);
		ninputs = nctx * 2 + 1 + 2 + 1;
		in.assign(ninputs, 0);
		w1.assign((size_t)256 * ninputs, 1 << 14);
		w2.assign((size_t)64 * 8 * ninputs, 1 << 14);
		w3.assign((size_t)256 * ninputs, 1 << 14);
		wf.assign((size_t)3 * 256, 1 << 14);
		a1.resize((size_t)65536 * 33);
		a2.resize((size_t)65536 * 33);
		for (size_t i = 0; i < a1.size(); i++) {
			int v = squash(((int)(i % 33) - 16) * 128) * 16;
			a1[i] = a2[i] = (uint16_t)v;
		}
		hist.reserve(expected + 8);
		new_byte();
		predict_bit();
	}

	uint32_t *find(int ci, uint32_t h) {
		std::vector<uint32_t> &t = tab[ci];
		size_t nb = t.size() >> 4;
		uint32_t chk = (h >> 20) | 1;
		size_t b0 = (size_t)(h * 0x9E3779B1u >> 4) & (nb - 1);
		uint32_t *p0 = &t[b0 << 4];
		if (p0[0] == chk) return p0;
		uint32_t *p1 = &t[(b0 ^ 1) << 4];
		if (p1[0] == chk) return p1;
		// replace the bucket with the smaller first-slot count
		uint32_t *r = (p0[0] == 0) ? p0 : ((p1[0] == 0) ? p1 : (((p0[1] & 1023) <= (p1[1] & 1023)) ? p0 : p1));
		r[0] = chk;
		for (int i = 1; i < 16; i++) r[i] = (1u << 31);
		return r;
	}

	static uint32_t hash2(uint32_t a, uint32_t b) {
		uint32_t h = a * 0x2F0B4C27u + b * 0x6F4F2A55u + 0x1234567u;
		h ^= h >> 15;
		h *= 0x85EBCA6Bu;
		h ^= h >> 13;
		return h;
	}
	uint8_t back(size_t k) const { return hist.size() >= k ? hist[hist.size() - k] : 0; }

	void new_byte() {
		size_t n = hist.size();
		int ci = 0;
		for (uint32_t m : prof.masks) {
			uint32_t h = (uint32_t)(ci + 1) * 0x3C6EF372u;
			for (int k = 0; k < 24; k++)
				if (m >> k & 1) h = hash2(h, back(k + 1) + 256u * (uint32_t)(k + 1));
			if (prof.align) h = hash2(h, (uint32_t)(n % (size_t)prof.align) + 0x4000u);
			hctx[ci++] = h;
		}
		if (prof.word) {
			uint8_t c = back(1);
			bool alpha = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (c >= '0' && c <= '9') || c >= 128;
			if (n > 0) {
				if (alpha) wordh = hash2(wordh, c);
				else if (wordh) { prevword = wordh; wordh = 0; }
			}
			hctx[ci++] = hash2(wordh, 0x77u);
			hctx[ci++] = hash2(wordh, prevword + 0x99u);
		}
		if (prof.stride > 0) {
			uint32_t above = back(prof.stride), above1 = back(prof.stride + 1), left = back(1);
			hctx[ci++] = hash2(hash2(above, left), 0x51u);
			hctx[ci++] = hash2(hash2(above, above1), (n % (size_t)prof.stride) + 0x61u);
		}
		c0 = 1;
		bitpos = 0;
		set_buckets(0);
		// match model
		if (mlen > 0 && mptr < n && hist[mptr] == (n ? hist[n - 1] : 0)) {
			mlen++;
			mptr++;
		} else {
			mlen = 0;
		}
		if (n >= (size_t)prof.match_min) {
			uint32_t h = 0;
			for (int k = 1; k <= prof.match_min; k++) h = h * 0x2F0B4C27u + hist[n - k] + 1;
			h = (h ^ (h >> 15)) * 0x9E3779B1u >> (32 - mhash_bits);
			if (mlen == 0) {
				uint32_t cand = mtab[h];
				if (cand > 0) {
					uint32_t l = 0;
					while (l < 400 && cand > l && hist[cand - 1 - l] == hist[n - 1 - l]) l++;
					if (l >= (uint32_t)prof.match_min) { mlen = l; mptr = cand; }
				}
			}
			mtab[h] = (uint32_t)n;
		}
	}
	void set_buckets(uint32_t extra) {
		for (int i = 0; i < nctx; i++) cur[i] = find(i, hash2(hctx[i], extra));
	}

	void predict_bit() {
		int k = 0;
		uint32_t nib = bitpos < 4 ? c0 : (c0 & ((1u << (bitpos - 4)) - 1)) | (1u << (bitpos - 4));
		for (int i = 0; i < nctx; i++) {
			uint32_t s = cur[i][nib];
			int p = (int)(s >> 20);
			int st = stretch(p);
			int n = s & 1023;
			in[k++] = st;
			int conf = n == 0 ? 0 : (n > 30 ? 30 : n);
			in[k++] = ((p - 2048) * conf) >> 4;
		}
		// order 0
		in[k++] = stretch((int)(o0[c0] >> 20));
		// match model
		mexp = -1;
		if (mlen > 0 && mptr < hist.size()) {
			int pb = (hist[mptr] | 256) >> (7 - bitpos);
			if ((uint32_t)(pb >> 1) == c0) {
				mexp = pb & 1;
				int lq = mlen > 31 ? 31 : (int)mlen;
				int ctx = lq * 2 + mexp;
				int p = (int)(msm[ctx] >> 20);
				int st = stretch(p);
				in[k++] = st;
				in[k++] = mexp ? (lq << 5) : -(lq << 5);
			} else {
				mlen = 0;
				in[k++] = 0;
				in[k++] = 0;
			}
		} else {
			in[k++] = 0;
			in[k++] = 0;
		}
		in[k++] = 256;
		int lq = mexp < 0 ? 0 : (mlen > 15 ? 3 : (mlen > 7 ? 2 : 1));
		sel1 = c0;
		sel2 = (lq * 2 + (mexp > 0)) * 8 + bitpos + 0; // < 64*8
		sel3 = back(1);
		auto dot = [&](const int32_t *w) {
			int64_t s = 0;
			for (int i = 0; i < ninputs; i++) s += (int64_t)in[i] * w[i];
			return (int)(s >> 16);
		};
		st1 = dot(&w1[(size_t)sel1 * ninputs]);
		st2 = dot(&w2[(size_t)sel2 * ninputs]);
		st3 = dot(&w3[(size_t)sel3 * ninputs]);
		auto cl = [](int v) { return v > 2047 ? 2047 : (v < -2047 ? -2047 : v); };
		st1 = cl(st1); st2 = cl(st2); st3 = cl(st3);
		pr1 = squash(st1); pr2 = squash(st2); pr3 = squash(st3);
		const int32_t *wfp = &wf[(size_t)bitpos * 3 * 32 % wf.size()];
		(void)wfp;
		int sf = (int)(((int64_t)st1 * wf[sel1 * 3 % wf.size()] + (int64_t)st2 * wf[(sel1 * 3 + 1) % wf.size()] + (int64_t)st3 * wf[(sel1 * 3 + 2) % wf.size()]) >> 16);
		sf = cl(sf);
		prf = squash(sf);
		// APM stages
		int stf = sf;
		int pos = (stf + 2048) * 32;
		int lo = pos >> 12, wgt = pos & 4095;
		uint32_t c1 = back(1);
		ai1 = (int)((c0 | (c1 << 8)) * 33 + lo);
		pa1 = (a1[ai1] * (4096 - wgt) + a1[ai1 + 1] * wgt) >> 16;
		uint32_t h2 = hash2(c1 | (back(2) << 8), c0) & 0xFFFF;
		ai2 = (int)(h2 * 33 + lo);
		pa2 = (a2[ai2] * (4096 - wgt) + a2[ai2 + 1] * wgt) >> 16;
		aiw = wgt;
		int pf = (prf * 2 + pa1 + pa2 + 2) >> 2;
		pfinal = pf < 1 ? 1 : (pf > 4095 ? 4095 : pf);
	}
	int aiw = 0;
	int p() const { return pfinal; }

	void update(int y) {
		// slots
		uint32_t nib = bitpos < 4 ? c0 : (c0 & ((1u << (bitpos - 4)) - 1)) | (1u << (bitpos - 4));
		for (int i = 0; i < nctx; i++) slot_update(cur[i][nib], y, 255, rc);
		slot_update(o0[c0], y, 255, rc);
		if (mexp >= 0) {
			int lq = mlen > 31 ? 31 : (int)mlen;
			slot_update(msm[lq * 2 + mexp], y, 1023, rc);
			if (mexp != y) mlen = 0;
		}
		// mixers
		auto upd = [&](int32_t *w, int pr) {
			int err = ((y << 12) - pr) * 6;
			for (int i = 0; i < ninputs; i++) w[i] += (in[i] * err + 0x2000) >> 14;
		};
		upd(&w1[(size_t)sel1 * ninputs], pr1);
		upd(&w2[(size_t)sel2 * ninputs], pr2);
		upd(&w3[(size_t)sel3 * ninputs], pr3);
		{
			int err = ((y << 12) - prf) * 2;
			size_t b = (size_t)sel1 * 3 % wf.size();
			wf[b] += (st1 * err + 0x2000) >> 14;
			wf[(b + 1) % wf.size()] += (st2 * err + 0x2000) >> 14;
			wf[(b + 2) % wf.size()] += (st3 * err + 0x2000) >> 14;
		}
		// apm
		int t = y ? 65535 : 0;
		a1[ai1] += (t - a1[ai1]) >> 6 ; a1[ai1 + 1] += (t - a1[ai1 + 1]) >> 6;
		a2[ai2] += (t - a2[ai2]) >> 6 ; a2[ai2 + 1] += (t - a2[ai2 + 1]) >> 6;
		// advance
		c0 = (c0 << 1) | (uint32_t)y;
		bitpos++;
		if (bitpos == 8) {
			hist.push_back((uint8_t)(c0 & 255));
			new_byte();
		} else if (bitpos == 4) {
			set_buckets(c0 + 0x100u);
		}
		predict_bit();
	}
};

} // namespace detail

// Compress: output = 8-byte little endian size + arithmetic coded bytes.
inline std::vector<uint8_t> compress(const uint8_t *src, size_t n, const Profile &prof) {
	std::vector<uint8_t> out;
	for (int i = 0; i < 8; i++) out.push_back((uint8_t)(((uint64_t)n) >> (8 * i)));
	detail::Predictor pr(prof, n);
	uint32_t x1 = 0, x2 = 0xFFFFFFFFu;
	for (size_t i = 0; i < n; i++) {
		for (int b = 7; b >= 0; b--) {
			int y = (src[i] >> b) & 1;
			uint32_t xmid = x1 + (uint32_t)(((uint64_t)(x2 - x1) * (uint32_t)pr.p()) >> 12);
			if (y) x2 = xmid; else x1 = xmid + 1;
			pr.update(y);
			while (((x1 ^ x2) & 0xFF000000u) == 0) {
				out.push_back((uint8_t)(x2 >> 24));
				x1 <<= 8;
				x2 = (x2 << 8) | 255;
			}
		}
	}
	out.push_back((uint8_t)(x1 >> 24));
	out.push_back((uint8_t)(x1 >> 16));
	out.push_back((uint8_t)(x1 >> 8));
	out.push_back((uint8_t)x1);
	return out;
}

// Decompress; returns false on a damaged or oversized stream (max_out bounds the allocation).
inline bool decompress(const uint8_t *src, size_t n, const Profile &prof, std::vector<uint8_t> &dst, size_t max_out) {
	if (n < 12) return false;
	uint64_t sz = 0;
	for (int i = 0; i < 8; i++) sz |= (uint64_t)src[i] << (8 * i);
	if (sz > max_out) return false;
	size_t pos = 8;
	auto nextb = [&]() -> uint32_t { return pos < n ? src[pos++] : 0; };
	uint32_t x1 = 0, x2 = 0xFFFFFFFFu, x = 0;
	for (int i = 0; i < 4; i++) x = (x << 8) | nextb();
	detail::Predictor pr(prof, (size_t)sz);
	dst.clear();
	dst.reserve((size_t)sz);
	for (uint64_t i = 0; i < sz; i++) {
		uint32_t c = 0;
		for (int b = 0; b < 8; b++) {
			uint32_t xmid = x1 + (uint32_t)(((uint64_t)(x2 - x1) * (uint32_t)pr.p()) >> 12);
			int y = x <= xmid;
			if (y) x2 = xmid; else x1 = xmid + 1;
			pr.update(y);
			c = (c << 1) | (uint32_t)y;
			while (((x1 ^ x2) & 0xFF000000u) == 0) {
				x1 <<= 8;
				x2 = (x2 << 8) | 255;
				x = (x << 8) | nextb();
			}
		}
		dst.push_back((uint8_t)c);
	}
	return true;
}

} // namespace cm
} // namespace noac
