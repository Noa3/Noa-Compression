# Prior art, licences and patents

Rule for this repository: build only on ideas that are free to use, and write down where each idea comes from.
"Read" means the page was fetched in this study; "seen" means only the title or a search hit was seen.

| Source | What it shows | Status here |
| --- | --- | --- |
| Oodle Texture / BC7Prep (RAD Game Tools), [cbloom blog](https://cbloomrants.blogspot.com/2020/06/oodle-texture-bc7prep-data-flow.html) (read) | Lossless bit rearrangement of BC7 in front of Kraken/zlib. Their BC7 test set: Kraken 1.387:1, BC7Prep+Kraken 1.530:1 (about 10 % better), with RDO 1.650:1. Internals are not described. Proprietary, commercial. | Used only as a yardstick. We do not copy it, and do not know its internals. |
| [bc_crunch](https://github.com/Geolm/bc_crunch) (read) | Lossless BC1/BC3/BC4/BC5: zigzag block order, endpoint deltas from left/up, frequent-index table with nearest-match, adaptive range coder. Claims BC1 1.59:1 versus zlib 1.44:1. Licence not visible on the page. | Same family of ideas as ours (neighbour prediction, range coder). Not used as code. Our BC1 gain over a strong LZ is in a similar range. |
| [Texture Compression in 2020, Aras Pranckevicius](https://aras-p.info/blog/2020/12/08/Texture-Compression-in-2020/) (read) | Survey of lossy GPU codecs; mentions Oodle Texture and Binomial Basis as RDO tools. Gives no lossless numbers. | Background only. |
| Crunch / Basis Universal (Binomial, Rich Geldreich) (seen) | Lossy-RDO or transcoding supercompression; different goal (smaller *and* altered pixels). The engine already ships Basis Universal for its own purpose. | Out of scope: we stay lossless. |
| GST: GPU-decodable Supercompressed Textures, UNC GAMMA group (seen, not read) | Supercompression of block textures that can decode on the GPU. | To read before the GPU-decode question comes up. |

## Patents (not a legal opinion)

A search turned up US patent applications in exactly this area, among them one titled "Pre-conditioning of block-based
compression blocks for lossless codecs" (US 12731294) and one on RDO by bit-rate reduction (US 12725311). I could
**not read their claims or find their owners** (the full text did not load). Until someone has read them:

- this repository must be treated as *not cleared* for shipping;
- the ideas used so far are generic (split fields, neighbour prediction, adaptive range coding, match flags),
  which have long public prior art in lossless image coding (JPEG-LS/LOCO-I median predictor, CALIC, LZMA range
  coder) but that is not a clearance;
- before the codec goes into a released engine build: read those claims, and if in doubt ask a patent lawyer. Noa's
  decision, not ours.

Algorithms we rely on and their origin: LZMA-style range coder with carry propagation (public domain, Igor Pavlov's
LZMA SDK); median edge predictor (LOCO-I / JPEG-LS, Weinberger et al., 1998); two-rate probability averaging (common
in context-mixing coders, e.g. lpaq family); the encoders from the engine tree (etcpak, cvtt, astcenc, each with its own licence in
`thirdparty/*/LICENSE*`) only to build the test corpus, not part of the codec.

## Design history (dates, sources of each idea)

- 2026-12-26: range coder with two-rate probabilities: from the LZMA family and lpaq-style mixers; no code copied.
- 2026-12-26: exact-copy candidate flags: a match model at block level (the idea behind LZ77 and the match model of
  context-mixing coders such as lpaq), keyed by hashes of the left/upper blocks.
- 2026-12-26: median predictor and colour-channel residual coupling for endpoints: LOCO-I/JPEG-LS (1998, public) and
  the green-from-red correlation known from lossless image coders.
- 2026-12-26: indices conditioned on the decoded colour of neighbouring pixels projected onto the block palette: own
  idea, no source known; it is the same family as bc_crunch's palette-aware index modelling, which is public.
- 2026-12-26: BC7 field layout and partition/anchor tables from the BC7 format specification (Microsoft Learn), tables
  as listed in the MIT-licensed cvtt kernels of the engine tree.
- 2026-12-26: compared against, but not built on: BC7Prep/Oodle Texture (proprietary), crunch/Basis (lossy).
