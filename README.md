# Noa-Compression

Lossless compression specialised for the data a GodotN export consists of. First target: GPU
block-compressed textures (BC1, BC3, BC4, BC5, BC7, ETC2, ASTC), because they are the biggest part
of most exports and general-purpose compressors (Zstandard, xz, Brotli) treat them as noise.

Status: **study phase, nothing is wired into the engine.** See [docs/STUDY.md](docs/STUDY.md) for the
measured numbers and [docs/PRIOR_ART.md](docs/PRIOR_ART.md) for related work, licences and patent notes.
Maximum mode ("extra small", slow once): [docs/MAX_MODE.md](docs/MAX_MODE.md).

## Rules of this repository

- Everything is lossless and bit-exact; the decoder output must equal the input on every CPU.
- The decoder must be safe against damaged input (bounded loops, bounds-checked reads, fuzzed).
- Code, comments, commit messages and docs are English.
- Nothing from Noa's own projects is stored here. Test data are freely licensed (CC0 ambientCG textures);
  `tools/corpus` rebuilds the corpus from the public downloads.
- Licence: the same terms as GodotN's own additions ([LICENSE-NOA.md](LICENSE-NOA.md): free to use, copy, modify and distribute; training AI models on it needs Noa's permission). Decided by Noa on 2026-12-28; background in [docs/LICENSE_PROPOSAL.md](docs/LICENSE_PROPOSAL.md).

## Layout

- `src/rc.h` binary adaptive range coder (one code path for encoder and decoder)
- `src/cand.h` candidate prediction (exact copies of left / up / hashed history)
- `src/bc1.h`, `src/bc4.h` block models (BC4 also serves BC5 and the alpha half of BC3)
- `tools/bench` round-trip and size benchmarks, `tools/corpus` corpus builder
