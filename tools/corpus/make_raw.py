#!/usr/bin/env python3
"""Unpack ambientCG (CC0) 2K-JPG zips and write RGBA8 mip chains for texenc."""
import io, os, struct, sys, zipfile
from PIL import Image

def mips(im):
    im = im.convert("RGBA")
    out = []
    while True:
        out.append(im)
        w, h = im.size
        if w == 1 and h == 1:
            break
        im = im.resize((max(1, w // 2), max(1, h // 2)), Image.BOX)
    return out

def write_raw(path, im):
    with open(path, "wb") as f:
        for m in mips(im):
            f.write(struct.pack("<II", *m.size))
            f.write(m.tobytes())

zdir, rdir = sys.argv[1], sys.argv[2]
for zn in sorted(os.listdir(zdir)):
    if not zn.endswith(".zip"):
        continue
    mat = zn.split("_")[0]
    z = zipfile.ZipFile(os.path.join(zdir, zn))
    for n in z.namelist():
        if not n.lower().endswith(".jpg"):
            continue
        kind = n.rsplit("_", 1)[1][:-4]  # Color, NormalGL, Roughness...
        if kind not in ("Color", "NormalGL", "Roughness", "AmbientOcclusion", "Displacement", "Metalness"):
            continue
        im = Image.open(io.BytesIO(z.read(n)))
        if kind in ("Roughness", "AmbientOcclusion", "Displacement", "Metalness"):
            im = im.convert("L").convert("RGB")
        write_raw(os.path.join(rdir, f"{mat}.{kind}.raw"), im)
        print(mat, kind, im.size)
