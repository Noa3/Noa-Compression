// Corpus helper: encode raw RGBA8 mip chains to GPU block formats using the
// encoders that ship with the Godot-Noa engine (etcpak, cvtt, astcenc).
// Input file : repeated [u32 w][u32 h][w*h*4 bytes RGBA8], one entry per mip.
// Output file: block data of all mips back to back (like the payload of a .ctex).
// Usage: texenc <format> <in.raw> <out.bin>
// Formats: bc1 bc3 bc4 bc5 bc7 etc2 astc4x4 astc6x6 astc8x8
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "ConvectionKernels.h"
#include "ProcessDxtc.hpp"
#include "ProcessRGB.hpp"
#include "astcenc.h"

static std::vector<uint32_t> pad4(const uint8_t *src, int w, int h, int &pw, int &ph) {
	pw = (w + 3) & ~3;
	ph = (h + 3) & ~3;
	std::vector<uint32_t> out(size_t(pw) * ph);
	const uint32_t *s = (const uint32_t *)src;
	for (int y = 0; y < ph; y++) {
		int sy = y < h ? y : h - 1;
		for (int x = 0; x < pw; x++) {
			int sx = x < w ? x : w - 1;
			out[size_t(y) * pw + x] = s[size_t(sy) * w + sx];
		}
	}
	return out;
}

int main(int argc, char **argv) {
	if (argc < 4) {
		return 2;
	}
	std::string fmt = argv[1];
	FILE *f = fopen(argv[2], "rb");
	FILE *o = fopen(argv[3], "wb");
	if (!f || !o) {
		return 3;
	}
	cvtt::BC7EncodingPlan plan;
	cvtt::Options opt;
	opt.flags = cvtt::Flags::Default | cvtt::Flags::BC7_RespectPunchThrough;
	cvtt::Kernels::ConfigureBC7EncodingPlanFromQuality(plan, 5);

	astcenc_context *ctx = nullptr;
	int bx = 0, by = 0;
	if (fmt.rfind("astc", 0) == 0) {
		sscanf(fmt.c_str(), "astc%dx%d", &bx, &by);
		astcenc_config cfg;
		if (astcenc_config_init(ASTCENC_PRF_LDR, bx, by, 1, ASTCENC_PRE_MEDIUM, 0, &cfg) != ASTCENC_SUCCESS) {
			return 4;
		}
		astcenc_error ae = astcenc_context_alloc(&cfg, 1, &ctx);
		if (ae != ASTCENC_SUCCESS) {
			fprintf(stderr, "astc alloc: %s\n", astcenc_get_error_string(ae));
			return 5;
		}
	}

	uint32_t w, h;
	while (fread(&w, 4, 1, f) == 1 && fread(&h, 4, 1, f) == 1) {
		std::vector<uint8_t> px(size_t(w) * h * 4);
		if (fread(px.data(), 1, px.size(), f) != px.size()) {
			return 6;
		}
		if (fmt == "bc7") {
			int pw = (w + 3) & ~3, ph = (h + 3) & ~3;
			size_t nblk = size_t(pw / 4) * (ph / 4);
			std::vector<uint8_t> out(nblk * 16);
			cvtt::PixelBlockU8 in[cvtt::NumParallelBlocks];
			uint8_t ob[16 * cvtt::NumParallelBlocks];
			size_t wp = 0;
			for (int by4 = 0; by4 < ph; by4 += 4) {
				for (int bx4 = 0; bx4 < pw; bx4 += 4 * cvtt::NumParallelBlocks) {
					int nreal = 0;
					for (int b = 0; b < (int)cvtt::NumParallelBlocks; b++) {
						int x0 = bx4 + b * 4;
						if (x0 < pw) {
							nreal++;
						}
						for (int yy = 0; yy < 4; yy++) {
							for (int xx = 0; xx < 4; xx++) {
								int x = x0 + xx, y = by4 + yy;
								if (x >= (int)w) x = w - 1;
								if (y >= (int)h) y = h - 1;
								memcpy(in[b].m_pixels[yy * 4 + xx], &px[(size_t(y) * w + x) * 4], 4);
							}
						}
					}
					cvtt::Kernels::EncodeBC7(ob, in, opt, plan);
					memcpy(&out[wp], ob, 16 * nreal);
					wp += 16 * nreal;
				}
			}
			fwrite(out.data(), 1, out.size(), o);
		} else if (ctx) {
			astcenc_image img;
			img.dim_x = w;
			img.dim_y = h;
			img.dim_z = 1;
			img.data_type = ASTCENC_TYPE_U8;
			void *slice = px.data();
			img.data = &slice;
			size_t len = size_t((w + bx - 1) / bx) * ((h + by - 1) / by) * 16;
			std::vector<uint8_t> out(len);
			const astcenc_swizzle sw = { ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A };
			if (astcenc_compress_image(ctx, &img, &sw, out.data(), len, 0) != ASTCENC_SUCCESS) {
				return 7;
			}
			astcenc_compress_reset(ctx);
			fwrite(out.data(), 1, out.size(), o);
		} else {
			int pw, ph;
			std::vector<uint32_t> p = pad4(px.data(), w, h, pw, ph);
			uint32_t blocks = pw * ph / 16;
			bool is8 = fmt == "bc1" || fmt == "bc4" || fmt == "etc2";
			std::vector<uint64_t> out(size_t(blocks) * (is8 ? 1 : 2));
			if (fmt == "bc1") CompressBc1(p.data(), out.data(), blocks, pw);
			else if (fmt == "bc3") CompressBc3(p.data(), out.data(), blocks, pw);
			else if (fmt == "bc4") CompressBc4(p.data(), out.data(), blocks, pw);
			else if (fmt == "bc5") CompressBc5(p.data(), out.data(), blocks, pw);
			else if (fmt == "etc2") CompressEtc2Rgb(p.data(), out.data(), blocks, pw, true);
			else return 8;
			fwrite(out.data(), 8, out.size(), o);
		}
	}
	fclose(o);
	return 0;
}
