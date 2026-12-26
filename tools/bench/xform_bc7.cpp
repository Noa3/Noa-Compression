// Experiment: BC7 split by mode into byte-aligned field streams (no entropy coder), to be compressed by Zstandard.
// Usage: xform_bc7 <in> <outprefix> [unpack_idx=1]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "../../src/bc7.h"

using namespace noac;
using namespace noac::bc7_detail;

int main(int argc, char **argv) {
	FILE *f = fopen(argv[1], "rb");
	std::vector<uint8_t> raw;
	uint8_t buf[65536];
	size_t n;
	while ((n = fread(buf, 1, sizeof buf, f)) > 0) raw.insert(raw.end(), buf, buf + n);
	fclose(f);
	const char *vv = getenv("V");
	const bool delta = vv && strchr(vv, 'd');
	const bool inter = vv && strchr(vv, 'i');
	std::map<std::string, std::vector<uint8_t>> st;
	std::map<std::string, uint8_t> prev;
	for (size_t i = 0; i + 16 <= raw.size(); i += 16) {
		Blk128 b;
		memcpy(&b.a, &raw[i], 8);
		memcpy(&b.b, &raw[i + 8], 8);
		Fields fl;
		parse(b, fl);
		st["mode"].push_back(uint8_t(fl.mode));
		if (fl.mode == 8) {
			for (int k = 0; k < 16; k++) st["raw"].push_back(raw[i + k]);
			continue;
		}
		const ModeInfo &m = kModes[fl.mode];
		std::string pre = "m" + std::to_string(fl.mode) + "_";
		if (m.pb) st[pre + "part"].push_back(uint8_t(fl.part));
		if (m.rb) st[pre + "rot"].push_back(uint8_t(fl.rot));
		if (m.isb) st[pre + "isel"].push_back(uint8_t(fl.isel));
		for (int ch = 0; ch < (m.ab ? 4 : 3); ch++)
			for (int s = 0; s < m.ns; s++)
				for (int e = 0; e < 2; e++) {
					std::string key = pre + "ep" + std::to_string(inter ? 0 : ch) + std::to_string(e) + (inter ? "" : "") + (delta ? "d" : "");
					if (inter) key = pre + "ep";
					std::string pk = pre + "p" + std::to_string(ch) + std::to_string(s) + std::to_string(e);
					uint8_t v = uint8_t(fl.ep[s][e][ch]);
					uint8_t out = delta ? uint8_t((v - prev[pk]) & ((1 << (ch == 3 ? m.ab : m.cb)) - 1)) : v;
					prev[pk] = v;
					st[key].push_back(out);
				}
		uint8_t pbits = 0;
		for (int s = 0; s < m.ns; s++) for (int e = 0; e < 2; e++) pbits = uint8_t(pbits << 1 | fl.pb[s][e]);
		for (int s = 0; s < m.ns; s++) pbits = uint8_t(pbits << 1 | fl.sp[s]);
		if (m.epb || m.spb) st[pre + "pb"].push_back(pbits);
		int nsets, w[2];
		index_layout(fl, nsets, w);
		for (int k = 0; k < nsets; k++)
			for (int px = 0; px < 16; px++) st[pre + "idx" + std::to_string(k)].push_back(uint8_t(fl.idx[k][px]));
	}
	for (auto &kv : st) {
		FILE *o = fopen((std::string(argv[2]) + "." + kv.first).c_str(), "wb");
		fwrite(kv.second.data(), 1, kv.second.size(), o);
		fclose(o);
	}
	return 0;
}
