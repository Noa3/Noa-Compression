// Reversible branch-address transforms for executable code (call/jump targets become absolute,
// so repeated calls to the same function produce the same bytes). Own implementation.
#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <vector>

namespace noac {
namespace bcj {

// x86: E8 (call) / E9 (jmp) rel32. A candidate is converted when its operand's top byte is 00 or FF and none of
// the 3 bytes before it is E8/E9 (judged on the original bytes). The second rule keeps a converted operand from
// ever overlapping the top byte another candidate is judged by, so decoding restores exactly what encoding saw.
// Only the low 24 bits change. Blocks are not needed; `base` is the position of d[0] in a larger stream.
inline void x86(uint8_t *d, size_t n, size_t base, bool encode) {
	std::vector<uint8_t> orig;
	if (encode) orig.assign(d, d + n);
	const uint8_t *ref = encode ? orig.data() : d; // original bytes seen so far (decode restores left to right)
	size_t i = 0;
	while (i + 5 <= n) {
		uint8_t op = ref[i];
		if (op == 0xE8 || op == 0xE9) {
			uint8_t top = d[i + 4]; // never touched by any other conversion (see above)
			bool prev = false;
			for (size_t k = 1; k <= 3 && k <= i; k++) {
				uint8_t q = ref[i - k];
				if (q == 0xE8 || q == 0xE9) prev = true;
			}
			if ((top == 0x00 || top == 0xFF) && !prev) {
				uint32_t v = (uint32_t)d[i + 1] | ((uint32_t)d[i + 2] << 8) | ((uint32_t)d[i + 3] << 16);
				uint32_t add = (uint32_t)(base + i + 5) & 0xFFFFFFu;
				v = encode ? ((v + add) & 0xFFFFFFu) : ((v - add) & 0xFFFFFFu);
				d[i + 1] = (uint8_t)v;
				d[i + 2] = (uint8_t)(v >> 8);
				d[i + 3] = (uint8_t)(v >> 16);
				i += 5;
				continue;
			}
		}
		i++;
	}
}

// ARM64: BL imm26 and ADRP (page address, only when the 21-bit page offset is within +-512 MiB).
// Same decision on both sides because the sign extension of the converted value keeps the test true.
inline void arm64(uint8_t *d, size_t n, bool encode) {
	for (size_t i = 0; i + 4 <= n; i += 4) {
		uint32_t w = (uint32_t)d[i] | ((uint32_t)d[i + 1] << 8) | ((uint32_t)d[i + 2] << 16) | ((uint32_t)d[i + 3] << 24);
		if ((w >> 26) == 0x25u) {
			uint32_t pc = (uint32_t)(i >> 2);
			if (!encode) pc = 0u - pc;
			w = 0x94000000u | ((w + pc) & 0x03FFFFFFu);
		} else if ((w & 0x9F000000u) == 0x90000000u) {
			uint32_t src = ((w >> 29) & 3u) | ((w >> 3) & 0x001FFFFCu);
			if ((src + 0x00020000u) & 0x001C0000u) continue;
			uint32_t pc = (uint32_t)(i >> 12);
			if (!encode) pc = 0u - pc;
			uint32_t dest = src + pc;
			w &= 0x9000001Fu;
			w |= (dest & 3u) << 29;
			w |= (dest & 0x0003FFFCu) << 3;
			w |= (0u - (dest & 0x00020000u)) & 0x00E00000u;
		} else {
			continue;
		}
		d[i] = (uint8_t)w;
		d[i + 1] = (uint8_t)(w >> 8);
		d[i + 2] = (uint8_t)(w >> 16);
		d[i + 3] = (uint8_t)(w >> 24);
	}
}

} // namespace bcj
} // namespace noac
