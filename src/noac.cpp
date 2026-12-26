#include "../include/noac/noac.h"

#include <cstring>

#include "bc1.h"
#include "bc4.h"
#include "bc7.h"

namespace noac {

namespace {

constexpr uint32_t kMagic = 0x43414F4E; // "NOAC"
constexpr uint8_t kVersion = 1;
constexpr uint32_t kMaxDim = 1u << 16;
constexpr uint32_t kMaxMips = 17;
// header: magic u32, version u8, format u8, flags u8 (bit0 stored), pad u8, width u32, height u32, mips u32, band_rows u32, bands u32
constexpr size_t kHeader = 4 + 4 + 4 + 4 + 4 + 4 + 4;

struct Band {
	uint32_t mip;
	uint32_t row0, rows, bw; // block rows of the level, band start and height, width in blocks
	size_t ofs; // offset into raw data
};

void put32(std::vector<uint8_t> &v, uint32_t x) {
	for (int i = 0; i < 4; i++) v.push_back(uint8_t(x >> (8 * i)));
}
uint32_t get32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }

bool layout(const Info &info, std::vector<Band> &bands, size_t &total) {
	if (info.width == 0 || info.height == 0 || info.width > kMaxDim || info.height > kMaxDim || info.mips == 0 || info.mips > kMaxMips) return false;
	const size_t bb = block_bytes(info.format);
	if (!bb) return false;
	total = 0;
	uint32_t w = info.width, h = info.height;
	for (uint32_t m = 0; m < info.mips; m++) {
		uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4;
		uint32_t rows = info.band_rows ? info.band_rows : bh;
		for (uint32_t r = 0; r < bh; r += rows) {
			uint32_t n = r + rows > bh ? bh - r : rows;
			bands.push_back({ m, r, n, bw, total + size_t(r) * bw * bb });
		}
		total += size_t(bw) * bh * bb;
		w = w > 1 ? w / 2 : 1;
		h = h > 1 ? h / 2 : 1;
	}
	return true;
}

template <class C>
void run_band(C &c, Format f, const Band &b, uint8_t *data) {
	switch (f) {
		case Format::BC1: {
			Bc1Model *m = new Bc1Model();
			code_bc1(c, *m, int(b.bw), int(b.rows), data);
			delete m;
		} break;
		case Format::BC4: {
			Bc4Model *m = new Bc4Model();
			code_bc4(c, *m, int(b.bw), int(b.rows), data, 8);
			delete m;
		} break;
		case Format::BC5: {
			Bc4Model *m0 = new Bc4Model(), *m1 = new Bc4Model();
			code_bc4(c, *m0, int(b.bw), int(b.rows), data, 16);
			code_bc4(c, *m1, int(b.bw), int(b.rows), data + 8, 16);
			delete m0;
			delete m1;
		} break;
		case Format::BC3: {
			Bc4Model *m0 = new Bc4Model();
			Bc1Model *m1 = new Bc1Model();
			code_bc4(c, *m0, int(b.bw), int(b.rows), data, 16);
			// colour half: strided access is not supported by the BC1 model, so it is gathered
			std::vector<uint8_t> tmp(size_t(b.bw) * b.rows * 8);
			for (size_t i = 0; i < size_t(b.bw) * b.rows; i++) memcpy(&tmp[i * 8], data + i * 16 + 8, 8);
			code_bc1(c, *m1, int(b.bw), int(b.rows), tmp.data());
			if (C::is_decoder)
				for (size_t i = 0; i < size_t(b.bw) * b.rows; i++) memcpy(data + i * 16 + 8, &tmp[i * 8], 8);
			delete m0;
			delete m1;
		} break;
		case Format::BC7: {
			Bc7Model *m = new Bc7Model();
			code_bc7(c, *m, int(b.bw), int(b.rows), data);
			delete m;
		} break;
	}
}

} // namespace

size_t block_bytes(Format f) {
	switch (f) {
		case Format::BC1:
		case Format::BC4:
			return 8;
		case Format::BC3:
		case Format::BC5:
		case Format::BC7:
			return 16;
	}
	return 0;
}

size_t raw_size(const Info &info) {
	std::vector<Band> b;
	size_t t = 0;
	return layout(info, b, t) ? t : 0;
}

std::vector<uint8_t> encode(const Info &info, const uint8_t *data, size_t size) {
	std::vector<Band> bands;
	size_t total = 0;
	std::vector<uint8_t> out;
	if (!layout(info, bands, total) || total != size) return out;
	std::vector<std::vector<uint8_t>> streams(bands.size());
	std::vector<uint8_t> work(data, data + size);
	size_t coded = 0;
	for (size_t i = 0; i < bands.size(); i++) {
		Encoder e;
		run_band(e, info.format, bands[i], work.data() + bands[i].ofs);
		e.finish();
		streams[i] = std::move(e.out);
		coded += streams[i].size() + 4;
	}
	const bool stored = coded + kHeader >= size + kHeader;
	put32(out, kMagic);
	out.push_back(kVersion);
	out.push_back(uint8_t(info.format));
	out.push_back(stored ? 1 : 0);
	out.push_back(0);
	put32(out, info.width);
	put32(out, info.height);
	put32(out, info.mips);
	put32(out, info.band_rows);
	put32(out, uint32_t(bands.size()));
	if (stored) {
		out.insert(out.end(), data, data + size);
		return out;
	}
	for (auto &s : streams) put32(out, uint32_t(s.size()));
	for (auto &s : streams) out.insert(out.end(), s.begin(), s.end());
	return out;
}

bool read_info(const uint8_t *c, size_t size, Info &r_info, bool &r_stored, uint32_t &r_bands) {
	if (size < kHeader + 4 || get32(c) != kMagic || c[4] != kVersion) return false;
	r_info.format = Format(c[5]);
	r_stored = c[6] & 1;
	r_info.width = get32(c + 8);
	r_info.height = get32(c + 12);
	r_info.mips = get32(c + 16);
	r_info.band_rows = get32(c + 20);
	r_bands = get32(c + 24);
	std::vector<Band> b;
	size_t t = 0;
	return layout(r_info, b, t) && b.size() == r_bands;
}

static bool band_range(const uint8_t *c, size_t size, uint32_t band, const std::vector<Band> &bands, size_t &r_start, size_t &r_len) {
	size_t table = kHeader;
	size_t n = bands.size();
	if (size < table + n * 4) return false;
	size_t pos = table + n * 4;
	for (uint32_t i = 0; i < band; i++) pos += get32(c + table + i * 4);
	r_len = get32(c + table + band * 4);
	r_start = pos;
	return pos <= size && r_len <= size - pos;
}

bool decode_band(const uint8_t *c, size_t size, uint32_t band, uint8_t *out, size_t out_size) {
	Info info;
	bool stored;
	uint32_t nb;
	if (!read_info(c, size, info, stored, nb) || band >= nb) return false;
	std::vector<Band> bands;
	size_t total;
	layout(info, bands, total);
	if (out_size != total) return false;
	const Band &b = bands[band];
	const size_t bb = block_bytes(info.format);
	const size_t bytes = size_t(b.bw) * b.rows * bb;
	if (stored) {
		if (size < kHeader + total) return false;
		memcpy(out + b.ofs, c + kHeader + b.ofs, bytes);
		return true;
	}
	size_t start, len;
	if (!band_range(c, size, band, bands, start, len)) return false;
	Decoder d(c + start, len);
	run_band(d, info.format, b, out + b.ofs);
	return !d.failed();
}

bool decode(const uint8_t *c, size_t size, uint8_t *out, size_t out_size) {
	Info info;
	bool stored;
	uint32_t nb;
	if (!read_info(c, size, info, stored, nb)) return false;
	for (uint32_t i = 0; i < nb; i++) {
		if (!decode_band(c, size, i, out, out_size)) return false;
	}
	return true;
}

} // namespace noac
