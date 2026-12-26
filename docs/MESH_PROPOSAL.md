# Proposal: smaller meshes in exports (not built)

Status 2026-12-26. Measurements in `docs/STUDY.md` ("Meshes"). Nothing in the engine changes with this text.

## What we know

- On 112 primitives of 16 CC0 models, in a layout like the engine's (24 byte vertices, 16/32 bit indices):
  plain Zstd 19 gives 50.7 % of the raw size, the meshoptimizer codec (already in the engine tree, MIT) followed by
  Zstd 19 gives 41.4 % (39.9 % when vertex cache and fetch order are optimised first). Decoding is faster than plain
  Zstd (670-930 MB/s against 520 MB/s).
- Where the bytes are: an `ArrayMesh` keeps its surfaces as `vertex_data`, `attribute_data`, `skin_data` and
  `index_data` (plus the same for LODs) inside binary `.res` / `.scn` files. Those files can be RSCC-compressed (Zstd in
  small blocks) or not; "Compress Files" then gains little on top (it only keeps files that shrink by 10 %).
- What we do not know: how large meshes are in a real export. The log of an export (PR 410, in master) shows it per
  file type; see "Command" below. Meshes inside `.scn` scenes are counted under `.scn`.

## Proposed change (small steps)

1. **Resource level, export only.** An export plugin loads each `.res`/`.scn` that contains an `ArrayMesh`, and saves
   it with the surface byte arrays encoded by the meshoptimizer vertex and index codec, then Zstd. The project on disk
   and the editor are not touched. New dictionary keys in the surface (`vertex_data_codec`, `index_data_codec`, and the
   decoded sizes); the loader (`ArrayMesh::_set_surfaces`) decodes them on the loading thread into the arrays it has
   today. Nothing else in the engine sees a difference.
2. **Compatibility.** Existing projects and existing packs are unaffected: the keys are only written by an export with
   the option on (off by default, a stronger level of "Compress Files"). An older engine finds the unknown key and
   fails on that resource with a clear error (needs a version check like the pack v5 one). Packs from before the
   change load as before.
3. **Optimising the order** (vertex cache, vertex fetch) is a second, separate option: it changes the order of
   triangles and vertices, so it is not bit-identical (same geometry, different order); gains 1.5 points.
4. **Not proposed:** quantising positions or UVs (lossy, would be a visual setting, and Godot already has compressed
   vertex formats), and anything for animation tracks until we have numbers.

## Expected gain

`share of mesh bytes in the pack x (1 - 0.41 / x)` where x is how compressed they are today (1.0 if raw, about 0.5
with RSCC). A pack with 10 % raw meshes gets about 6 % smaller; with RSCC meshes about 2 %. So the first thing to know
is the share.

## Command (PC, any project, current master)

    <godot editor> --headless --path <project> --export-pack "<preset name>" /tmp/size_check.pck 2>&1 | grep -A40 "Export Size"

It prints "N files, X in the pack. The biggest files: ..." and "Size by file type:" with `.scn`, `.res`, `.mesh`,
`.ctex`, ... The numbers (not the file names) are what we need.
