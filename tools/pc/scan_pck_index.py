#!/usr/bin/env python3
"""Share of the pack file index (paths, offsets, sizes, md5, flags) in a .pck, and what compressing it would save.
Numbers only. Reads unencrypted v2..v5 packs (also a pack appended to an exe). Usage: scan_pck_index.py <file.pck>"""
import struct, sys, zlib, lzma
try:
    import zstandard
except ImportError:
    zstandard = None

def parse(data):
    pos = data.find(b'GDPC')
    if pos < 0: raise SystemExit('no GDPC magic')
    ver, = struct.unpack_from('<I', data, pos + 4)
    flags, = struct.unpack_from('<I', data, pos + 20)
    if flags & 1: raise SystemExit('encrypted index: cannot read it here')
    if ver in (3, 4, 5):
        dir_off, = struct.unpack_from('<Q', data, pos + 32)
        p = pos + dir_off
    else:
        p = pos + 24 + 8 + 64
    n, = struct.unpack_from('<I', p and data, p) if False else struct.unpack_from('<I', data, p)
    start = p; p += 4
    entries = []
    for _ in range(n):
        sl, = struct.unpack_from('<I', data, p); p += 4
        path = data[p:p + sl]; p += sl
        ofs, size = struct.unpack_from('<QQ', data, p); p += 16
        md5 = data[p:p + 16]; p += 16
        fl, = struct.unpack_from('<I', data, p); p += 4
        entries.append((path, ofs, size, md5, fl))
    return ver, start, p, entries

def zs(b): return len(zstandard.ZstdCompressor(level=19).compress(b)) if zstandard else len(zlib.compress(b, 9))

def main():
    data = open(sys.argv[1], 'rb').read()
    ver, start, end, e = parse(data)
    idx = end - start
    paths = b''.join(x[0] for x in sorted(e))
    nums = b''.join(struct.pack('<QQI', x[1], x[2], x[4]) for x in e)
    md5 = b''.join(x[3] for x in e)
    raw_blob = data[start:end]
    print('pack version', ver, 'files', len(e), 'pack size', len(data))
    print('index bytes', idx, 'share %.3f %%' % (100 * idx / len(data)))
    print('  paths %d, offsets/sizes/flags %d, md5 %d' % (len(paths), len(nums), len(md5)))
    print('index compressed as one block: zstd19 %d (md5 incompressible), xz %d' % (zs(raw_blob), len(lzma.compress(raw_blob, preset=9 | lzma.PRESET_EXTREME))))
    print('  without md5: zstd19 %d; paths alone sorted: zstd19 %d; numbers alone: zstd19 %d' % (zs(paths + nums), zs(paths), zs(nums)))
main()
