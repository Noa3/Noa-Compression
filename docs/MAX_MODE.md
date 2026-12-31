# Maximum mode ("extra small"): what time buys

Question (2026-12-31): if a one-time slow unpack is allowed, how much further than Zstd can lossless coding go, per data type, and where is converting the asset the better tool? Everything below was measured on real files, round-trip verified for our own coders (`make fuzz` includes `tests/cm_test.cpp` and `tests/bcj_test.cpp`: random and damaged streams under ASan/UBSan). Sizes are % of the original, lower is better. Times are one core of a 4-core cloud VM (not a fast desktop).

Baselines: Zstd level 19, Zstd level 22 with 128 MiB window + long-distance matching, xz -9e with 128 MiB dictionary (with the x86/ARM64 branch filter where it applies), Brotli q11. "Ours" = `src/cm.h` (context mixing, 10-15 hashed contexts + match model + 2-layer mixer + 2 APM) with our own branch filters `src/bcj.h` and, for textures, the transform tier `xt` in front.

## Table: executables and runtimes

| data | size | zstd19 | zstd22 long | xz | xz + BCJ | brotli11 | ours (CM) |
|---|---|---|---|---|---|---|---|
| engine linux_release ELF x86-64 | 103.7 MB | 31.0 | 30.4 | 28.2 | 27.4 | 28.9 | **26.5** |
| engine windows_release .exe | 107.3 MB | 28.8 | 28.3 | 26.4 | 25.3 | 27.0 | **24.5** |
| engine android libgodot arm64 .so | 76.0 MB | 27.7 | 27.3 | 23.7 | **19.6** | 25.2 | **19.5** |
| engine web godot.wasm | 35.3 MB | 23.4 | 23.0 | 20.9 | n/a | 21.6 | **20.2** |
| android classes.dex | 5.1 MB | 29.3 | 29.3 | 25.5 | n/a | 27.8 | **24.6** |
| NativeAOT game .so (min / rich) | 21.9 / 23.6 MB | 28.7 | 28.7 | 24.8 | 21.9 / 22.4 | 25.8 | **19.9 / 20.4** |
| .NET runtime native libs (libcoreclr, clrjit, ...) | 20.8 MB | 29.4 | 28.3 | 26.0 | 24.2 | 26.5 | **23.6** |
| .NET assemblies, untrimmed self-contained (R2R) | 69.4 MB | 33.8 | 33.3 | 30.4 | n/a | 31.5 | 30.4 (no gain) |
| GodotSharp.dll | 7.7 MB | 19.7 | 19.7 | 16.5 | n/a | 18.1 | 16.2 |

Reading: Zstd 22 with a long window is no better than Zstd 19 here. The branch filter is the cheap big step for ARM64 (23.7 to 19.6, -17 %) and x86 (28.2 to 27.4). Our CM on top is only 1-4 % smaller than xz + filter (NativeAOT: 9 %) and about 40 times slower to decode: not worth it for code. A larger hash table did not help (24 bits: same ratio, 1.1 GB RAM instead of 377 MB). Generic CM does nothing for .NET assemblies; they need a model that knows the metadata tables (not built, no estimate claimed).

## Table: text-like

| data | size | zstd19 | xz | brotli11 | ours (CM) |
|---|---|---|---|---|---|
| GDScript (1336 files, solid) | 4.4 MB | 19.9 | 19.5 | 19.4 | **16.0** |
| C# sources | 2.9 MB | 11.2 | 10.8 | 10.7 | **9.0** |
| .tscn | 0.12 MB | 8.2 | 7.8 | 7.5 | **6.7** |
| json | 0.6 MB | 11.9 | 11.5 | 11.1 | **10.0** |
| docs .md | 1.8 MB | 30.7 | 30.0 | 29.8 | **24.5** |
| GodotSharp.xml | 20.5 MB | 6.5 | 6.1 | 6.1 | **4.7** |
| godot.js | 0.29 MB | 22.7 | 22.2 | 21.7 | **18.3** |

CM is 15-20 % smaller than xz on text, at about 0.5 MB/s. Text is a small part of a typical export, so the absolute gain is small.

## Table: textures (4 CC0 material sets, full mip chains, % of raw; xt = transform tier of PR 558)

| format | zstd19 raw | xz raw | xt + zstd19 (today's method 4) | xt + xz | xt + CM |
|---|---|---|---|---|---|
| BC1 | 72.2 | 65.9 | 66.8 | 64.2 | **60.3** |
| BC7 (off by default, patent question) | 87.5 | 83.2 | 84.6 | 80.3 | **74.3** |
| ETC2 RGB | 75.7 | 69.5 | 70.6 | 67.1 | **64.8** |
| BC5 (normal maps) | 97.4 | 95.3 | 90.8 | 89.7 | 89.8 |
| BC4 (roughness/AO/height) | 96.9 | 94.7 | 89.7 | 88.9 | 88.8 |

These sets are noisy materials; the 13-material corpus in STUDY.md has lower absolute numbers. Relative: CM after xt saves 10 % (BC1), 8 % (ETC2) against today's method; normal and single-channel maps gain nothing, they are close to noise for any lossless coder.

## Meshes, audio

- Mesh vertex+index data of 15 CC0 models (engine layout, raw): vertices zstd19 44.9, xz 39.3, brotli 42.1, CM 47.0 (worse); indices zstd19 24.2, xz 16.5, CM 17.3. xz beats our CM here. Bit-identical codec of PR 768 stays a draft (meshes are a median 8 % of a project).
- WAV (5 files, 6.7 MB): zstd19 83.8, xz 76.8, FLAC-class lossless 71.5, Vorbis q4 (lossy) 6.8. Lossless gain is 5 points, converting to Vorbis is 10x. The engine's own import (QOA/Ogg/IMA) comes first anyway.

## Does sorting and bundling help? (Noa's question, 2026-12-31)

Measured on 2540 real small text files (10 MB: gd, cs, tscn, tres, json, cfg, .import, shaders, ui, docs), zstd19 per block, % of original:

| block size (files joined until the block is full) | dir order | sorted by kind |
|---|---|---|
| each file alone (today) | 29.2 | 29.2 |
| 16 KiB | 26.5 | 26.3 |
| 64 KiB | 23.8 | 23.6 |
| 256 KiB | 21.4 | 21.2 |
| 1 MiB | 19.9 | 19.6 |
| 4 MiB | 18.9 | 18.9 |
| everything in one block | 18.3 | 18.3 |

- Bundling small files into shared blocks is the big win (29.2 to 21.4 at 256 KiB, -27 %); sorting by kind adds 0.2 points on top of directory order (the folders already group similar files). One dictionary per kind (64 KB each, trained on half the files, applied to the other half): 24.0 vs 30.4 per file; a single dictionary for everything 25.4. Blocks beat dictionaries and keep fewer moving parts; a dictionary is the option if a file must stay independently addressable.
- Random access: loading a small file unpacks its block. 64 KiB costs about 50 microseconds of Zstd decode, 256 KiB about 0.2 ms; 4 MiB (3 ms) is too much for single-file loads. Suggested: 256 KiB blocks, files kept in directory order, kinds not mixed inside a block when avoidable.
- Textures: no gain from grouping. 13 BC1 colour maps: each alone 54.3, all in one solid block 54.3; 34 BC4 maps: 69.7 alone, 69.8 solid, ordering by material or by map type 69.8 either way. Their gain comes from the coder (xz solid 51.8 and 68.4, CM more), not from neighbours. The engine's chunk plan already cuts a texture at its mip levels.
- The pack index: about 95 bytes per file (path 4+len, offset 8, size 8, md5 16, flags 4); a 33-file pack: 3 KB (0.02 %); 3000 files about 0.3 MB, 20000 files about 1.9 MB. Compressed as one block about 33 bytes per file (the md5 is 16 bytes of that and cannot shrink). Only visible when thousands of small files make up a small pack (a 5 MB web game with 3000 files: 4 % of the pack, 190 KB saved); for normal exports 0.05 %. Today the index is not compressed. File data is compressed before it is encrypted (`editor_export_platform.cpp` `_write_pack_entry` then `_encrypt_and_store_data`; the comment at the compress step says so); the index is only encrypted.

## A stronger back end inside the pack (xz/LZMA2, Brotli) instead of Zstd: measured, left out

Measured the way the engine would use it (2026-12-31): 4808 real small text files (19.5 MB, 16 B to 64 KiB, kinds of pack method 5), blocks of 256 KiB, and BC1/ETC2 transform streams cut in 4 MiB chunks like the chunk plan. % of the original:

| | Zstd 19 | LZMA2 (xz -9e, dict = block) | Brotli 11 |
|---|---|---|---|
| text blocks of 64 KiB | 21.7 | 21.4 | 19.6 |
| text blocks of 256 KiB | 19.2 | 18.7 (-2.6 %) | 17.9 (-6.8 %) |
| BC1 + ETC2 (xt) chunks of 4 MiB | 68.7 | 65.7 (-4.4 %) | not measured |

LZMA2 gains 0.5 points on text and 3 points on BC1/ETC2 (about 2 % of a project, textures being most of it), but decodes at 80-400 MB/s instead of 700+ and needs a new thirdparty decoder in the engine plus an encoder in the editor. Brotli has its decoder in the tree (no encoder) and gains 1.3 points on text, which is about 0.02-0.05 % of a normal project. Not worth a new library: **left out** (decision with the coordinator, 2026-12-31). Revisit if a real project turns out to be mostly text, or for the one-time self-extracting engine binary, where xz + branch filter does pay (see the table above) and is owned by the "extra small" export thread.

## Cost: speed, memory, disk

| coder | decode speed | memory | note |
|---|---|---|---|
| Zstd 19 (today) | 700-1500 MB/s | small | |
| xz/LZMA2 | 80-400 MB/s | dictionary size (64-128 MB) | liblzma is public domain |
| CM (`src/cm.h`) | 0.3 MB/s code, 0.5 MB/s text (equal to encoding) | 377 MB at 22 hash bits | 103 MB engine ELF: 350 s on one core |

CM can be split into independent segments: 4 segments of a 20 MB ELF slice cost +1 % size (29.97 vs 29.67) and decode in parallel, so 4 cores give about 1.2 MB/s. A 100 MB engine still needs about 90 s on four fast cores: acceptable for a first start with a progress bar on desktop, not on web or low-end mobile. After unpacking, the engine file is its full size on disk (it must be executable): the saving is download and storage of the package, not disk use after install.

## Recommendation

1. Binaries and runtimes: xz/LZMA2 + branch filter (x86, ARM64), our `bcj.h` filters or liblzma's. Engine ELF -11 % against Zstd 19, ARM64 -29 %. CM adds 1-4 %: not built into the product (the code stays in the repo as the measured reference).
2. Where converting beats coding by far: .NET (untrimmed assemblies 69 MB, 21 MB with xz; trimming/NativeAOT decides, per the export thread's own numbers 26.6 to 7.7 to 5.4 MB), textures (resolution, format: any lossless coder gets 5-12 %), audio (lossy 10x, lossless FLAC-class 5 points over xz), engine slimming (modules out). Lossless coding is the last 5-10 %, conversion is the first 70 %.
3. Pack method for "extra small", worth building: (a) small files in 256 KiB shared blocks (-27 % on those files, nearly free), (b) textures: xt + stronger back end (xz or CM) for BC1/ETC2 (-8 to -10 %), BC4/BC5 not, (c) index compressed only when the file count is in the thousands.
4. Not worth it: grouping textures, sorting by kind, Zstd 22/long window, bigger CM tables, generic CM for .NET assemblies and meshes.

## Files

`src/cm.h` coder, `src/bcj.h` x86/ARM64 filters (x86 rule: candidates preceded by E8/E9 within 3 bytes are left alone, which makes the inverse exact), `tools/maxmode/` cmtool, xt_dump, `tests/cm_test.cpp`, `tests/bcj_test.cpp`, `tools/pc/scan_pck_index.py` (index share of any real pack, numbers only).
