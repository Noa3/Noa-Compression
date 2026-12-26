#!/usr/bin/env python3
"""Measure noac against Zstandard on the .ctex files of a real project.

Usage: scan_ctex.py <noac_bench> <folder with .ctex files> [threads] [band_rows]

Only sizes and timings are printed (no file names unless --names is given), so the output can be shared
without exposing project content. Supports Godot .ctex files with raw BC1/BC3/BC4/BC5/BC7 data.
"""
import os, struct, subprocess, sys, tempfile, collections

try:
    import zstandard
    def zsize(d, level=19, block=0):
        c = zstandard.ZstdCompressor(level=level)
        if block:
            return sum(len(c.compress(d[i:i + block])) for i in range(0, len(d), block))
        return len(c.compress(d))
except ImportError:
    def zsize(d, level=19, block=0):
        def one(x):
            return len(subprocess.run(["zstd", f"-{level}", "-c", "-q"], input=x, capture_output=True, check=True).stdout)
        return sum(one(d[i:i + block]) for i in range(0, len(d), block)) if block else one(d)

FORMATS = {17: "bc1", 19: "bc3", 20: "bc4", 21: "bc5", 22: "bc7"}

def main():
    bench, root = sys.argv[1], sys.argv[2]
    threads = sys.argv[3] if len(sys.argv) > 3 and not sys.argv[3].startswith("--") else "1"
    band = sys.argv[4] if len(sys.argv) > 4 and not sys.argv[4].startswith("--") else "64"
    names = "--names" in sys.argv
    tot = collections.defaultdict(lambda: collections.Counter())
    skipped = collections.Counter()
    for dp, _, fs in os.walk(root):
        for fn in fs:
            if not fn.endswith(".ctex"):
                continue
            p = os.path.join(dp, fn)
            d = open(p, "rb").read()
            if d[:4] != b"GST2" or len(d) < 52:
                skipped["not ctex"] += 1
                continue
            w, h = struct.unpack_from("<II", d, 8)
            data_format, w2, h2, mips, fmt = struct.unpack_from("<IHHII", d, 36)
            if data_format != 0 or fmt not in FORMATS:
                skipped[f"data_format {data_format} format {fmt}"] += 1
                continue
            payload = d[52:]
            name = FORMATS[fmt]
            with tempfile.NamedTemporaryFile(delete=False) as t:
                t.write(payload)
                tp = t.name
            try:
                r = subprocess.run([bench, name, tp, str(w2), str(h2), band, threads], capture_output=True, text=True)
            finally:
                os.unlink(tp)
            if "roundtrip=OK" not in r.stdout:
                skipped["bench failed (size mismatch or error)"] += 1
                continue
            coded = int(r.stdout.split("coded=")[1].split()[0])
            dec = float(r.stdout.split("dec=")[1].split("s")[0])
            c = tot[name]
            c["files"] += 1
            c["raw"] += len(payload)
            c["noac"] += coded
            c["dec_s"] += dec
            c["z19_whole"] += zsize(payload)
            c["z19_256k"] += zsize(payload, 19, 262144)
            c["z3_256k"] += zsize(payload, 3, 262144)
            if names:
                print(fn, name, len(payload), coded)
    print(f"{'fmt':5}{'files':>7}{'raw MB':>10}{'z3/256K':>9}{'z19/256K':>10}{'z19 whole':>10}{'noac':>8}{'dec MB/s':>10}")
    for name, c in sorted(tot.items()):
        print(f"{name:5}{c['files']:7d}{c['raw']/1e6:10.1f}{100*c['z3_256k']/c['raw']:8.1f}%{100*c['z19_256k']/c['raw']:9.1f}%{100*c['z19_whole']/c['raw']:9.1f}%{100*c['noac']/c['raw']:7.1f}%{c['raw']/1e6/c['dec_s']:10.1f}")
    if skipped:
        print("skipped:", dict(skipped))

main()
