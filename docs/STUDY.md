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

## Idea 2: a context model with the block structure built in (strong tier)

Implemented for BC1, BC4 and BC5 (BC3 = BC4 + BC1 on the two halves), bit-exact round trip verified on all files:

- one adaptive binary range coder, two-rate probabilities;
- per block, flags for "exact copy of the left / upper / previously seen neighbourhood block", separately for the
  whole block, for the endpoint pair and for the index word (finds tiling and flat areas);
- endpoints: median prediction from the neighbours, with the colour-channel residuals feeding each other
  (green and blue follow red, the second endpoint follows the first);
- indices: each pixel is coded with the indices of the pixel left and above as context, and where those lie in the
  neighbouring block, the *decoded colour* of that pixel is projected onto this block's palette to get an index.

| Format | engine today | zstd 19 whole | xz -9e | **noac model** | vs engine today |
| --- | --- | --- | --- | --- | --- |
| BC1 | 61.6 | 58.5 | 53.1 | **51.5** | -16 % |
| BC4 | 67.6 | 65.8 | 63.3 | **55.4** | -18 % |
| BC5 | 78.9 | 77.0 | 73.8 | **65.5** | -17 % |

It beats xz on the noisy photo-like maps by 5-15 % and loses a little on nearly flat textures (Sign031A: 7.9 vs
3.5 % zstd; the per-block floor of the model is too high there, fixable with a run mode).

**Cost: decode speed.** The first version decodes at about 6 MB/s per core (`-O2`, no tuning), roughly 1/200 of
Zstandard. Blocks of a texture are independent after the model state is reset, so tiles decode in parallel, but
100 MB of textures would still need seconds on a 16-core machine. Realistic use: optional "Maximum" tier for
download packs and install size, the fast tier (Idea 1) for load-time-sensitive data. Tuning (table-driven
contexts, fewer coded decisions per block, SIMD for the projection) should give 2-3x, not 100x.

## What is still open

- BC7 (cvtt picks mostly mode 1: 81 % of colour blocks, normal maps mode 4 44 % / mode 1 26 %), ASTC and ETC2 need a
  parsed field model; the generic byte transforms gain nothing there. Expected gain unknown until built.
- Cross-mip prediction (predict mip n+1 from the decoded mip n) is not used yet; mips are 1/3 of the data.
- BC6H (HDR), meshes, animations, lightmap atlases.
- Real exports: everything here is a synthetic corpus. The PC thread should run the benchmark on real `.ctex` data.
- Decoder fuzzing and a scalar/SIMD split are not written yet; the code is portable C++ without SIMD so far (identical
  output everywhere by construction; integer arithmetic only).
