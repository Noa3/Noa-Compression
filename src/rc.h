// Binary adaptive range coder (LZMA-style carry handling, two-rate probabilities).
// One model code path serves both directions: Coder::code(prob, bit) returns the
// bit (the encoder returns its argument, the decoder ignores the argument).
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
#ifdef NOAC_STATS
#include <cmath>
#endif

namespace noac {

struct Prob {
	uint16_t a = 32768; // fast adapting estimate of P(bit == 0), 16 bit
	uint16_t b = 32768; // slow adapting estimate
	inline uint32_t p12() const {
		uint32_t p = (uint32_t(a) + uint32_t(b)) >> 5; // 17 bit sum -> 12 bit
		return p < 1 ? 1 : (p > 4095 ? 4095 : p);
	}
	inline void update(int bit) {
		if (bit) {
			a -= a >> 4;
			b -= b >> 7;
		} else {
			a += (65535 - a) >> 4;
			b += (65535 - b) >> 7;
		}
	}
};

class Encoder {
public:
	static constexpr bool is_decoder = false;
	std::vector<uint8_t> out;
#ifdef NOAC_STATS
	double cost[16] = {};
	uint64_t ndec[16] = {};
	int cat = 0;
#endif

	inline int code(Prob &p, int bit) {
		uint32_t bound = (range >> 12) * p.p12();
#ifdef NOAC_STATS
		ndec[cat]++;
		cost[cat] -= std::log2((bit ? 4096.0 - p.p12() : double(p.p12())) / 4096.0);
#endif
		if (!bit) {
			range = bound;
		} else {
			low += bound;
			range -= bound;
		}
		p.update(bit);
		normalize();
		return bit;
	}
	// Equiprobable bits (no model).
	inline uint32_t direct(uint32_t value, int nbits) {
#ifdef NOAC_STATS
		cost[cat] += nbits;
#endif
		for (int i = nbits - 1; i >= 0; i--) {
			range >>= 1;
			if ((value >> i) & 1) {
				low += range;
			}
			normalize();
		}
		return value;
	}
#ifdef NOAC_STATS
	inline void set_cat(int c) { cat = c; }
#else
	inline void set_cat(int) {}
#endif
	void finish() {
		for (int i = 0; i < 5; i++) {
			shift_low();
		}
	}
	size_t bytes() const { return out.size() + cache_size; }
	bool failed() const { return false; }

private:
	uint64_t low = 0;
	uint32_t range = 0xFFFFFFFFu;
	uint8_t cache = 0;
	uint64_t cache_size = 1;

	inline void normalize() {
		while (range < (1u << 24)) {
			range <<= 8;
			shift_low();
		}
	}
	void shift_low() {
		if (uint32_t(low) < 0xFF000000u || (low >> 32) != 0) {
			uint8_t carry = uint8_t(low >> 32);
			uint8_t temp = cache;
			do {
				out.push_back(uint8_t(temp + carry));
				temp = 0xFF;
			} while (--cache_size != 0);
			cache = uint8_t(low >> 24);
		}
		cache_size++;
		low = (low & 0x00FFFFFFu) << 8;
	}
};

class Decoder {
public:
	static constexpr bool is_decoder = true;
	Decoder(const uint8_t *p_data, size_t p_size) :
			data(p_data), size(p_size) {
		// The first byte of the stream is always the zero cache byte.
		pos = 1;
		for (int i = 0; i < 4; i++) {
			code_ = (code_ << 8) | next();
		}
	}
	inline void set_cat(int) {}
	inline int code(Prob &p, int /*bit*/) {
		uint32_t bound = (range >> 12) * p.p12();
		int bit;
		if (code_ < bound) {
			range = bound;
			bit = 0;
		} else {
			code_ -= bound;
			range -= bound;
			bit = 1;
		}
		p.update(bit);
		normalize();
		return bit;
	}
	inline uint32_t direct(uint32_t /*value*/, int nbits) {
		uint32_t v = 0;
		for (int i = 0; i < nbits; i++) {
			range >>= 1;
			uint32_t b = code_ >= range ? 1 : 0;
			code_ -= b ? range : 0;
			v = (v << 1) | b;
			normalize();
		}
		return v;
	}
	// True when the decoder tried to read far past the end of its input (damaged data).
	bool failed() const { return overrun > 8; }

private:
	const uint8_t *data;
	size_t size;
	size_t pos = 0;
	uint32_t range = 0xFFFFFFFFu;
	uint32_t code_ = 0;
	uint32_t overrun = 0;

	inline uint32_t next() {
		if (pos < size) {
			return data[pos++];
		}
		overrun++;
		return 0;
	}
	inline void normalize() {
		while (range < (1u << 24)) {
			range <<= 8;
			code_ = (code_ << 8) | next();
		}
	}
};

// Bit tree over `nbits` bits; probs must hold 1 << nbits entries.
template <class C>
inline uint32_t code_tree(C &c, Prob *probs, int nbits, uint32_t value) {
	uint32_t m = 1;
	for (int i = nbits - 1; i >= 0; i--) {
		int bit = c.code(probs[m], (value >> i) & 1);
		m = (m << 1) | bit;
	}
	return m - (1u << nbits);
}

// Unsigned integer: bit-length class (modelled) + mantissa (top bit modelled, rest direct).
struct UIntModel {
	Prob len[32];
	Prob mant[32][2];
};

template <class C>
inline uint32_t code_uint(C &c, UIntModel &m, uint32_t v) {
	// v + 1 has bit length 1..17 for v < 65535; classes 0..16
	uint32_t vv = v + 1;
	int nb = 0;
	if (!C::is_decoder) {
		while ((vv >> (nb + 1)) != 0) {
			nb++;
		}
	}
	// unary class: small values (the common case) need only one or two decisions
	{
		int k = 0;
		while (k < 24) {
			int more = c.code(m.len[k], k < nb ? 1 : 0);
			if (!more) {
				break;
			}
			k++;
		}
		nb = k;
	}
	if (nb == 0) {
		return 0;
	}
	if (nb > 24) {
		nb = 24; // damaged stream, keep the shift in range
	}
	uint32_t rest = vv & ((1u << nb) - 1);
	uint32_t top = c.code(m.mant[nb][0], (rest >> (nb - 1)) & 1);
	uint32_t result = (1u << nb) | (top << (nb - 1));
	if (nb > 1) {
		result |= c.direct(rest & ((1u << (nb - 1)) - 1), nb - 1);
	}
	return result - 1;
}

} // namespace noac
