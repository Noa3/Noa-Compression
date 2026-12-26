// Candidate prediction for block fields: the value of a block is often an exact copy of the
// value of the left block, the upper block, or of whatever followed the same neighbourhood
// earlier in the data (hashed history). One flag per distinct candidate is coded.
#pragma once
#include "rc.h"

namespace noac {

inline uint64_t hash64(uint64_t x) {
	x ^= x >> 33;
	x *= 0xff51afd7ed558ccdull;
	x ^= x >> 33;
	x *= 0xc4ceb9fe1a85ec53ull;
	x ^= x >> 33;
	return x;
}

// Values that do not fit 64 bits (BC7 blocks) provide key() and operator==.
inline uint64_t cand_key(uint64_t v) { return v; }

template <class V>
class CandSetT {
public:
	static constexpr int kSlots = 5;
	explicit CandSetT(int p_table_bits = 18) :
			bits(p_table_bits), table(size_t(3) << p_table_bits, V()) {}

	// Start of a surface: neighbours are looked up in the history of this surface only.
	void begin_surface(int p_bw, int p_bh) {
		bw = p_bw;
		hist.assign(size_t(p_bw) * p_bh, V());
		last_hit.assign(size_t(p_bw) * p_bh, 6);
	}

	// Returns the index of the matching candidate (value in r_value) or -1 (r_value untouched).
	template <class C>
	int code(C &c, int bx, int by, const V &cur, V &r_value) {
		const size_t bi = size_t(by) * bw + bx;
		V L = bx > 0 ? hist[bi - 1] : V();
		V U = by > 0 ? hist[bi - bw] : V();
		const uint64_t kl = cand_key(L), ku = cand_key(U);
		hs[0] = size_t(hash64(kl * 0x9E3779B97F4A7C15ull + ku) >> (64 - bits));
		hs[1] = (size_t(1) << bits) + size_t(hash64(ku + 77) >> (64 - bits));
		hs[2] = (size_t(2) << bits) + size_t(hash64(kl + 991) >> (64 - bits));
		V tc[kSlots] = { table[hs[0]], L, U, table[hs[2]], table[hs[1]] };
		bool avail[kSlots] = { bx > 0 || by > 0, bx > 0, by > 0, bx > 0, by > 0 };
		V cands[kSlots];
		int slot[kSlots];
		int nc = 0;
		for (int i = 0; i < kSlots; i++) {
			if (!avail[i]) {
				continue;
			}
			bool dup = false;
			for (int j = 0; j < nc; j++) {
				dup |= cands[j] == tc[i];
			}
			if (!dup) {
				slot[nc] = i;
				cands[nc++] = tc[i];
			}
		}
		int ml = bx > 0 ? last_hit[bi - 1] : 6;
		int mu = by > 0 ? last_hit[bi - bw] : 6;
		int hit = -1;
		for (int i = 0; i < nc; i++) {
			int f = c.code(probs[slot[i]][ml][mu], (!C::is_decoder && cands[i] == cur) ? 1 : 0);
			if (f) {
				hit = i;
				r_value = cands[i];
				break;
			}
		}
		last_hit[bi] = uint8_t(hit < 0 ? 5 : slot[hit]);
		return hit;
	}

	// Must be called for every block after it is known (hit or not).
	void update(int bx, int by, const V &value) {
		hist[size_t(by) * bw + bx] = value;
		table[hs[0]] = value;
		table[hs[1]] = value;
		table[hs[2]] = value;
	}

private:
	int bits;
	int bw = 0;
	std::vector<V> table;
	std::vector<V> hist;
	std::vector<uint8_t> last_hit;
	size_t hs[3] = { 0, 0, 0 };
	Prob probs[kSlots][7][7];
};

using CandSet = CandSetT<uint64_t>;

} // namespace noac
