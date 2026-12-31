// cmtool <profile: text|binary|stride:N> <file> : compress, decompress, verify, print size/time.
#include "bcj.h"
#include "cm.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace noac::cm;
static std::vector<uint8_t> readf(const char *p) {
	FILE *f = fopen(p, "rb");
	std::vector<uint8_t> v;
	if (!f) return v;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	v.resize((size_t)n);
	if (n && fread(v.data(), 1, (size_t)n, f) != (size_t)n) v.clear();
	fclose(f);
	return v;
}
int main(int argc, char **argv) {
	if (argc < 3) return 2;
	std::string pn = argv[1];
	Profile p = pn == "text" ? profile_text() : profile_binary();
	if (pn.rfind("stride:", 0) == 0) p.stride = atoi(pn.c_str() + 7);
	if (getenv("MASKS")) {
		p.masks.clear();
		std::string m = getenv("MASKS");
		size_t pos = 0;
		while (pos < m.size()) {
			size_t e = m.find(',', pos);
			if (e == std::string::npos) e = m.size();
			p.masks.push_back((uint32_t)strtoul(m.substr(pos, e - pos).c_str(), nullptr, 16));
			pos = e + 1;
		}
	}
	if (getenv("MATCHMIN")) p.match_min = atoi(getenv("MATCHMIN"));
	if (getenv("ALIGN")) p.align = atoi(getenv("ALIGN"));
	if (argc > 4) p.hash_bits = atoi(argv[4]);
	std::vector<uint8_t> d = readf(argv[2]);
	size_t lim = argc > 3 ? (size_t)atoll(argv[3]) : 0;
	if (lim && d.size() > lim) d.resize(lim);
	const char *xf = getenv("XF"); // x86 | arm64
	std::vector<uint8_t> orig = d;
	std::vector<uint8_t> flags;
	if (xf && !strcmp(xf, "x86")) noac::bcj::x86(d.data(), d.size(), 0, true);
	if (xf && !strcmp(xf, "arm64")) noac::bcj::arm64(d.data(), d.size(), true);
	auto t0 = std::chrono::steady_clock::now();
	std::vector<uint8_t> c = compress(d.data(), d.size(), p);
	auto t1 = std::chrono::steady_clock::now();
	std::vector<uint8_t> r;
	bool ok = decompress(c.data(), c.size(), p, r, (size_t)1 << 32);
	if (ok && xf && !strcmp(xf, "x86")) noac::bcj::x86(r.data(), r.size(), 0, false);
	if (ok && xf && !strcmp(xf, "arm64")) noac::bcj::arm64(r.data(), r.size(), false);
	ok = ok && r == orig;
	auto t2 = std::chrono::steady_clock::now();
	double te = std::chrono::duration<double>(t1 - t0).count(), td = std::chrono::duration<double>(t2 - t1).count();
	printf("{\"file\":\"%s\",\"profile\":\"%s%s\",\"size\":%zu,\"bytes\":%zu,\"pct\":%.2f,\"enc_s\":%.1f,\"dec_s\":%.1f,\"ok\":%s}\n", argv[2], pn.c_str(), xf ? xf : "", d.size(), c.size(), 100.0 * c.size() / (d.size() ? d.size() : 1), te, td, ok ? "true" : "false");
	return ok ? 0 : 1;
}
