#!/usr/bin/env python3
"""Baseline sizes of general-purpose codecs on the block-compressed corpus."""
import sys, os, lzma, glob, collections, multiprocessing as mp
import zstandard, brotli

def one(path):
    d = open(path, "rb").read()
    r = {"raw": len(d)}
    r["zstd19"] = len(zstandard.ZstdCompressor(level=19).compress(d))
    cz = zstandard.ZstdCompressor(level=19)
    r["zstd19_256k"] = sum(len(cz.compress(d[i:i+262144])) for i in range(0, len(d), 262144))
    r["xz9"] = len(lzma.compress(d, preset=9 | lzma.PRESET_EXTREME))
    r["brotli11"] = len(brotli.compress(d, quality=11, lgwin=24))
    return path, r

if __name__ == "__main__":
    files = sorted(glob.glob(sys.argv[1] + "/*"))
    files = [f for f in files if not f.endswith("x.astc")]
    with mp.Pool(4) as p:
        res = p.map(one, files, chunksize=1)
    agg = collections.defaultdict(lambda: collections.Counter())
    for path, r in res:
        b = os.path.basename(path)
        fmt = b.rsplit(".", 1)[1]
        kind = b.split(".")[1]
        for k, v in r.items():
            agg[fmt][k] += v
            agg[fmt + ":" + kind][k] += v
    print(f"{'set':24}{'raw MB':>9}" + "".join(f"{k:>13}" for k in ["zstd19", "zstd19_256k", "xz9", "brotli11"]))
    for k in sorted(agg):
        c = agg[k]
        print(f"{k:24}{c['raw']/1e6:9.1f}" + "".join(f"{c[x]/c['raw']*100:12.1f}%" for x in ["zstd19", "zstd19_256k", "xz9", "brotli11"]))
