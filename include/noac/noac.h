// Noa-Compression: lossless compression of GPU block-compressed texture data.
//
// A texture is a list of mip levels; each level is cut into bands of `band_rows` block rows. Bands are coded
// independently (own model state, own range coder stream), so they can be decoded in parallel and a level can be
// read band by band. If the model does not make the data smaller, the container stores it unchanged.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace noac {

enum class Format : uint8_t {
	BC1 = 1, // 8 bytes per 4x4 block
	BC3 = 2, // 16 bytes: BC4-style alpha block, then BC1 colour block
	BC4 = 3, // 8 bytes
	BC5 = 4, // 16 bytes: two BC4 blocks
	BC7 = 5, // 16 bytes
};

struct Info {
	Format format = Format::BC1;
	uint32_t width = 0, height = 0; // of mip 0, in pixels
	uint32_t mips = 1; // number of mip levels stored
	uint32_t band_rows = 64; // block rows per band (0 = whole level)
};

size_t block_bytes(Format f);
// Size in bytes of the raw block data of all mips (Godot layout: mip 0 first, each level tightly packed).
size_t raw_size(const Info &info);

// Compress. Returns the container bytes (never much larger than the input: stored mode is used when the
// model does not help).
std::vector<uint8_t> encode(const Info &info, const uint8_t *data, size_t size);

// Header of a container; false if it is damaged or from a newer version.
bool read_info(const uint8_t *container, size_t size, Info &r_info, bool &r_stored, uint32_t &r_bands);

// Decode everything on the calling thread (`out` must hold raw_size(info) bytes).
bool decode(const uint8_t *container, size_t size, uint8_t *out, size_t out_size);

// Parallel decoding: decode_band(i) for 0 <= i < bands may run on different threads at the same time.
bool decode_band(const uint8_t *container, size_t size, uint32_t band, uint8_t *out, size_t out_size);

} // namespace noac
