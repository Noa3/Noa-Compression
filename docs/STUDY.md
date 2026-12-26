# Study 1: what is in an export, what do we beat, and by how much

Date: 2026-12-26. Everything below is measured in the cloud container (4 cores, no GPU), single-threaded,
`g++ -O2`. Not yet measured on Noa's PC and not on real games.

## What an export consists of (from the engine notes and the PC measurements so far)

- GPU-compressed textures (`.ctex`, BC1/BC3/BC4/BC5/BC7 on desktop, ETC2/ASTC on mobile, mip chains included)
  are the only large part that general compressors still gain from: 25-80 % smaller in the PC runs
  (material_testers 26/36 %, global_illumination 75 %), and the biggest slice of a 3D export.
- `.scn`/`.res` are already Zstandard (RSCC), audio is QOA/Ogg, fonts/PNG/Ogg are compressed. Nothing to gain.
- Meshes, animations and lightmaps are the next candidates (not studied yet).

## Corpus

13 CC0 materials from ambientCG (Asphalt033, Bark016, Bricks113A, ChristmasTreeOrnament022, Concrete049,
Fabric087, Facade021A, Ground111, Metal064, PavingStones153, Planks040, Sign031A, Wood099), 2K JPG downloads,
each map with a full box-filtered mip chain, encoded with the encoders that ship in the engine (`etcpak`: BC1/BC4/BC5/ETC2,
`cvtt` quality 5: BC7, `astcenc` medium: ASTC 4x4 and 6x6). Color maps as BC1/BC7/ASTC/ETC2, normal maps as BC5
(and BC7), roughness/AO/displacement/metalness as BC4. 430 MB in 130 files. Rebuild with `tools/corpus`.
Caveat: JPG sources are smoother than lossless PNG sources, so absolute ratios on real games will differ.

## Baselines (size as percent of the raw block data)

"Engine today" = Zstandard 19 in independent 256 KiB blocks, which is what `Compress Files` stores for big files.

| Format | zstd 19 whole file | **engine today** (zstd 19, 256 KiB blocks) | xz -9e | brotli 11 |
| --- | --- | --- | --- | --- |
| BC1 | 58.5 | **61.6** | 53.1 | 54.8 |
| BC4 | 65.8 | **67.6** | 63.3 | 63.4 |
| BC5 | 77.0 | **78.9** | 73.8 | 74.7 |
| BC7 | 70.5 | **74.8** | 66.7 | 67.9 |
| ASTC 4x4 | 75.5 | **80.3** | 72.1 | 73.5 |
| ASTC 6x6 | 78.5 | **82.4** | 75.0 | 76.1 |
| ETC2 RGB | 61.2 | **64.6** | 55.8 | 57.0 |

Take-away: the engine's block-wise Zstd leaves 3-5 points on the table against whole-file compression
(the price of parallel loading), and even xz/Brotli only reach 53-76 %.

## Idea 1: cheap re-ordering in front of Zstandard (fast tier)

Split every block into its two halves (endpoints / indices) and compress the two streams (zstd 19, whole file):

| Format | plain | split | byte planes |
| --- | --- | --- | --- |
| BC1 | 58.5 | **54.7** | 56.8 |
| BC4 | 65.8 | 65.1 | **61.7** |
| BC5 | 77.0 | 77.0 | **73.1** |
| BC7 | 70.5 | 70.7 | 70.4 |
| ASTC 4x4 | 75.5 | **74.6** | 76.6 |
| ETC2 | 61.2 | **58.5** | 62.3 |

A 4-6 % gain for BC1/BC4/BC5/ETC2, nothing for BC7/ASTC. Costs almost nothing at load time (a copy loop), keeps
Zstandard's speed. This is the "fast" candidate and is what BC7Prep-style transforms do in principle.

## Fair Zstandard baselines (same data, whole mip chain per file, size in %)

| Format | 64 K blocks | 256 K (engine today) | 1 MiB | 4 MiB | whole file | + long window/LDM | level 22 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| BC1 | 63.7 | 61.6 | 59.6 | 58.5 | 58.5 | 58.5 | 58.5 |
| BC4 | 68.9 | 67.6 | 66.5 | 65.8 | 65.8 | 65.7 | 65.7 |
| BC5 | 79.8 | 78.9 | 78.1 | 77.0 | 77.0 | 77.0 | 77.0 |
| BC7 | 76.5 | 74.8 | 73.0 | 70.9 | 70.5 | 70.5 | 70.5 |
| ETC2 | 66.9 | 64.6 | 62.5 | 61.2 | 61.2 | 61.2 | 61.2 |

Findings: the long window, level 22 and long-distance matching bring nothing; **block size is the whole story**.
Going from 256 KiB to 4 MiB blocks saves 3-4 points (BC7: 3.9) for free. The price is load time: a read has
to unpack a whole 4 MiB block (the engine chose 256 KiB so that parallel and partial reads stay cheap). Zstandard
blocks of 1 MiB are the middle way (-1.5 to -2 points against today). This is the cheapest improvement to the
existing option and needs no new codec.

## Idea 2: a context model with the block structure built in (strong tier)

Implemented for BC1, BC3, BC4, BC5 (BC3 = BC4 + BC1 on the two halves) and BC7. Bit-exact round trip verified on
every corpus file and under sanitizers on random and damaged data.

- one adaptive binary range coder, two-rate probabilities;
- per block, flags for "exact copy of the left / upper / previously seen neighbourhood block", separately for the
  whole block, for the endpoint part and for the index part (finds tiling and flat areas);
- endpoints: median prediction from the neighbours, colour-channel residuals feeding each other;
- BC1/BC4/BC5 indices: each pixel is coded with the indices of the pixel left and above as context, and where those
  lie in the neighbouring block, the decoded colour of that pixel is projected onto this block's palette to get an index;
- BC7: the block is cut into the fields of the specification (mode, partition, rotation, index selector, endpoints,
  p-bits, indices; any 128-bit pattern round-trips), endpoints are predicted from the neighbours' endpoints normalised
  to 8 bit across modes, indices use the in-block neighbours.

Container (`include/noac/noac.h`): every mip level is cut into bands of 64 block rows (own model state and range
coder stream, so bands decode in parallel and can be read separately); if the model does not help, the data is stored
unchanged. Cost of the bands: +0.3 points at 128 rows, +0.9 at 32 rows (BC1, 2048x2048).

| Format | engine today | best Zstd (whole file) | xz -9e | **noac, 64-row bands** |
| --- | --- | --- | --- | --- |
| BC1 | 61.6 | 58.5 | 53.1 | **52.9** |
| BC4 | 67.6 | 65.8 | 63.3 | **57.4** |
| BC5 | 78.9 | 77.0 | 73.8 | **67.1** |
| BC7 | 74.8 | 70.5 | 66.7 | **69.2** |

Honest reading: against what the engine stores today the model is 14-24 % smaller (BC1 -14 %, BC4 -15 %, BC5 -15 %,
BC7 -7 %). Against Zstandard with big blocks, which needs no new codec, the gain is 9 % (BC1), 13 % (BC4), 13 % (BC5)
and only 2 % (BC7). xz is better than the BC7 model. The BC7 model is a first version: it does not use the pixels of the
neighbouring blocks for the indices and does not handle swapped endpoint order, so more is possible, but BC7 data
from cvtt is close to noise (indices are 47 bits and endpoints 72 bits of 128 in the most used mode).

Flat or tiled textures (Sign031A, Facade021A): the model is up to 2x *bigger* than Zstandard there (BC7 Sign031A 13.8 %
against 5.5 %) because Zstandard finds long repeats the model does not. The container therefore must be combined with a
Zstandard fallback per file, and the engine's rule "only keep it if clearly smaller" already does that; the library
itself only chooses between the model and stored.

## Speed (decode, one core, `-O2`, no SIMD)

| | MB/s per core |
| --- | --- |
| Zstandard (typical) | 1000+ |
| split fields + Zstandard | several hundred (copy loop + Zstandard) |
| noac model BC1/BC4/BC5/BC7 | 9-13 |
| noac, 4 threads on bands | 40 (3.5x) |

Where the time goes: about 60 coded binary decisions per BC1 block at roughly 6 ns each; the decoder is already
close to the cost of an adaptive binary range coder. A 10x faster design needs fewer, wider symbols (static or
semi-static tables with interleaved rANS, coarser contexts); it was **not** built. A quick test of the
cheap alternative (predictive transform + Zstandard instead of the range coder) gave 57.0 % for BC1, worse than the
plain split (54.7 %), so the model gain does not survive without the adaptive coder.
Practical statement for decisions: 10 GB of textures decode in about 15 minutes on one core, 1 minute on 16; the
model is an install-size / download tier, not a runtime-streaming tier.

## What is still open

- A semi-static rANS variant for the 100+ MB/s range (est. 2-3 weeks of work, expected 10-20 % worse than the adaptive model).
- BC7 improvements (swap-aware endpoint prediction, index contexts from decoded neighbour pixels), ASTC and ETC2 models
  (the corpus has them; xz is 5-9 points better than Zstandard there so a model has room).
- Cross-mip prediction (predict mip n+1 from the decoded mip n); mips are 1/3 of the data.
- BC6H (HDR), meshes, animations, lightmap atlases: what share of a real export they are is unknown; the engine's
  "Export Size" log (PR 410) answers it on Noa's PC.
- Real exports: the corpus is JPG-derived and smoother than typical shipped textures.
  `tools/pc/scan_ctex.py` measures noac and Zstandard on the `.ctex` files of a real project (numbers only).

## Fast tier (stage 2, 2026-12-26)

Question: does anything beat big-block Zstd 19 clearly at 100 MB/s and more per core?

Measured on the 13-material CC0 corpus, whole mip chains, % of raw:

| Format | engine today (Zstd 19, 256 KiB) | Zstd 19, mip-aligned up to 4 MiB (PR 541) | transform + Zstd 19 | noac model (10 MB/s) | xz |
| --- | --- | --- | --- | --- | --- |
| BC1 | 61.6 | 58.9 | 54.7 (endpoint/index halves split) | 52.9 | 53.1 |
| BC4 | 67.6 | 65.8 | 61.7 (byte planes) | 57.4 | 63.3 |
| BC5 | 78.9 | 77.0 | 73.1 (byte planes) | 67.1 | 73.8 |
| BC7 | 74.8 | 71.1 | **66.2** (per-mode field streams, indices as bytes) | 69.2 | 66.7 |
| ETC2 | 64.6 | 61.2 | 58.5 (split halves) | not built | 55.8 |

- BC7 is the case where the transform beats the model: parsing each block into mode, partition, endpoints, p-bits and
  indices and writing one byte stream per mode and field (indices unpacked to bytes, endpoints interleaved per
  channel) lets Zstd's matches find what the bit-packed layout hides. xz on the same streams: 64.3. Delta coding of
  the endpoints is worse (68.4).
- A semi-static rANS tier (`tools/bench/entropy_bc7.py`, estimate from the same field streams): static order-0 coding
  gives 80.2 %, static order-1 73.8 %, both clearly worse than Zstd's 66.2 %, because the gain of Zstd comes from the
  repeats (matches), not from the symbol statistics. To beat Zstd an entropy stage needs match or candidate modelling,
  which is what the noac model does at 10 MB/s (60 binary decisions per block). So: **no, a plain rANS tier does not
  pay**. The fast tier is "transform + Zstd" at Zstd decode speed (about 700 MB/s per core), worth about 4-5 points
  on top of the chunk fix.
- Not done: ETC2/ASTC models, BC6H, a decoder for the transforms in C++ (the transforms are cheap, byte shuffles), speed
  of the BC7 parse/pack (not measured, expected well above 100 MB/s).

## Transform tier, production version (`src/xt.cpp`, 2026-12-26)

Library: `include/noac/xt.h`. BC1, BC3, BC4, BC5, BC7, ETC2 RGB, ETC2 RGBA. A chunk = whole blocks (the engine's chunks
of PR 541: one chunk per mip level of 64 KiB and more, up to 4 MiB). Chunk = method byte, then either one plain
Zstandard frame or a table of frame sizes and one frame per stream of the transform; the encoder keeps the smaller,
so a chunk costs at most one byte more than plain Zstandard. Tests: `make fuzz` (round trips, damaged chunks,
random bytes into `inverse`, ASan + UBSan, and a build without 128 bit integers that must give the same bytes).

Same corpus as above, Zstandard 19, engine chunk plan, % of raw; decode = whole path (Zstandard frames + inverse
transform) on one core, Zstandard from the engine's thirdparty source built without its assembly (a release engine
build is a bit faster):

| Format | plain Zstd | transform + Zstd | plain decode | transform decode |
| --- | --- | --- | --- | --- |
| BC1 | 58.9 | 54.6 | 750 MB/s | 685 MB/s |
| BC4 | 65.9 | 61.1 | 1140 MB/s | 840 MB/s |
| BC5 | 77.1 | 71.5 | 940 MB/s | 680 MB/s |
| BC7 | 71.1 | 66.4 | 840 MB/s | 250 MB/s |
| ETC2 | 61.7 | 58.1 | 760 MB/s | 680 MB/s |

BC3 and ETC2 RGBA are covered by the tests but not measured (no such files in the corpus). The BC7 transform alone
runs at about 500 MB/s (both directions), the rest of the decode time is Zstandard on the larger stream (indices as bytes).
The shuffles of the other formats run at 5-6 GB/s as plain loops, so no SIMD path was written (nothing that could
differ between CPUs). BC7 is the one place where a faster inverse would still matter.

## Meshes (2026-12-26)

Test data: 112 primitives of 16 CC0 Poly Haven models (only used in the cloud, not stored in the repo). Layout like the
engine's: 24 byte vertices (float3 position, octahedral normal as two uint16, float2 UV), uint16 or uint32 indices.
`tools/bench/mesh_bench.cpp`; the engine already contains meshoptimizer (MIT) with its vertex and index codec.

| | as imported | after vertex cache + fetch optimisation |
| --- | --- | --- |
| Zstd 19 | 50.7 % | 49.3 % |
| byte planes + Zstd 19 | 49.6 % | 50.4 % |
| meshoptimizer codec alone | 59.5 % | 53.3 % |
| meshoptimizer codec + Zstd 19 | **41.4 %** | **39.9 %** |
| decode: Zstd / meshopt / both | 520 / 1930 / 670 MB/s | 520 / 2920 / 930 MB/s |

So for meshes no own transform is needed: the codec that is already in the tree, followed by Zstandard, is 9 points
smaller than plain Zstandard and decodes faster than plain Zstandard. What it would take in the engine: the exporter
has to write mesh arrays in this form (today `.scn`/`.res` carry them inside already-compressed resources, so
"Compress Files" gains nothing there) and the loader decode them; that is a change of the mesh resource format, to
be decided with the thread that owns mesh memory. Not measured: how large meshes are in a real export (needs the
"Export Size" log of PR 410 from the PC), and animations (no freely licensed animated model was available from the
allowed hosts; the keyframe tracks are float arrays, for which the same filter-plus-Zstandard approach applies, but I
have no number for them).
