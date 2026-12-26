#!/usr/bin/env python3
"""Fairness check: Zstandard with different block sizes, long window and level 22 (whole mip chain per file)."""
import sys, os, glob, collections, multiprocessing as mp
import zstandard

def one(path):
    d = open(path, "rb").read()
    r = {"raw": len(d)}
    for bs in (65536, 262144, 1 << 20, 4 << 20):
        cz = zstandard.ZstdCompressor(level=19)
        r[f"z19_{bs >> 10}K"] = sum(len(cz.compress(d[i:i + bs])) for i in range(0, len(d), bs))
    r["z19_whole"] = len(zstandard.ZstdCompressor(level=19).compress(d))
    r["z19_long27"] = len(zstandard.ZstdCompressor(level=19, compression_params=zstandard.ZstdCompressionParameters.from_level(19, window_log=27, enable_ldm=True)).compress(d))
    r["z22_long27"] = len(zstandard.ZstdCompressor(level=22, compression_params=zstandard.ZstdCompressionParameters.from_level(22, window_log=27, enable_ldm=True)).compress(d))
    return path, r

if __name__ == "__main__":
    exts = sys.argv[1:]
    files = [f for e in exts for f in sorted(glob.glob(f"/tmp/corpus/bin/*.{e}")) if not os.path.basename(f).startswith("x.")]
    with mp.Pool(4) as p:
        res = p.map(one, files, chunksize=1)
    agg = collections.defaultdict(collections.Counter)
    for path, r in res:
        fmt = path.rsplit(".", 1)[1]
        for k, v in r.items():
            agg[fmt][k] += v
    keys = ["z19_64K", "z19_256K", "z19_1024K", "z19_4096K", "z19_whole", "z19_long27", "z22_long27"]
    print(f"{'fmt':8}" + "".join(f"{k:>11}" for k in keys))
    for f, c in agg.items():
        print(f"{f:8}" + "".join(f"{100 * c[k] / c['raw']:10.1f}%" for k in keys))
