// xt_dump <bc1|bc3|bc4|bc5|bc7|etc2|etc2a> <in> <out>: write the transform tier output of a raw block file.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "../../include/noac/xt.h"
using namespace noac::xt;
int main(int argc, char **argv) {
	if (argc < 4) return 1;
	std::string f = argv[1];
	Kind k = f == "bc1" ? Kind::BC1 : f == "bc3" ? Kind::BC3 : f == "bc4" ? Kind::BC4 : f == "bc5" ? Kind::BC5 : f == "bc7" ? Kind::BC7 : f == "etc2" ? Kind::ETC2_RGB : Kind::ETC2_RGBA;
	FILE *fi = fopen(argv[2], "rb");
	if (!fi) return 1;
	fseek(fi, 0, SEEK_END);
	long n = ftell(fi);
	fseek(fi, 0, SEEK_SET);
	std::vector<uint8_t> in((size_t)n);
	if (fread(in.data(), 1, in.size(), fi) != in.size()) return 1;
	fclose(fi);
	size_t bb = block_bytes(k), nb = in.size() / bb;
	std::vector<uint8_t> out(max_transformed_size(k, nb));
	size_t w = forward(k, in.data(), nb, out.data());
	std::vector<uint8_t> back(nb * bb);
	if (!inverse(k, out.data(), w, nb, back.data()) || memcmp(back.data(), in.data(), back.size())) {
		fprintf(stderr, "round trip failed\n");
		return 2;
	}
	FILE *fo = fopen(argv[3], "wb");
	fwrite(out.data(), 1, w, fo);
	fclose(fo);
	return 0;
}
