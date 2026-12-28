# Licence proposal (decided: option 1, Noa, 2026-12-28; see ../LICENSE-NOA.md)

The repository has no licence file yet. Without one nobody may use the code, so the engine cannot take it.
Options, with a recommendation:

1. **Same terms as GodotN** (`LICENSE-NOA.md` in the engine: free to copy and use, AI/LLM companies excluded
   from training on it). Consistent with the engine and with the wish stated for it. Cost: a custom licence is not
   an OSI licence, so some people and tools will not touch it.
2. **MIT or zlib.** Maximum reuse and no friction when the engine (MIT upstream) links it, but it cannot keep
   AI companies from training on it.
3. **Dual**: the format specification and decoder under option 2, the encoder tuning under option 1. More work
   to keep apart; only worth it if the codec is meant to be used by other engines.

Recommendation: option 1 while the codec is part of the GodotN project, revisit if it is published separately.
Whichever is chosen, only the licence of the code written here is decided; test data keep their own (CC0).
