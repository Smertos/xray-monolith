# R5 R4 Gameplay Shader Corpus Census

Generated from the immutable canonical R4 archive and the tracked engine R3
overlay. The CSV ledger is an audit and migration artifact, not a runtime
manifest or a declaration that two pipelines are compatible.

## Provenance

- Canonical archive: `~/.local/share/xray-shared/Anomaly/db/shaders.db0`
- Archive SHA-256: `f18413b82890ea43bc55ec50df2c6477d451c8dabfe09cc4b5c040f0ee8de669`
- All extracted shader files (R1/R2/R3/shared): 948
- Archive R3 files: 440
- Tracked overlay files: 29
- Layered selected files: 459
- Recipe pass associations: 83
- Runtime `r_Pass`/`r_TessPass`/`r_ComputePass` identities: 269
- Shader-affecting renderer settings inventoried: 214

The ignored extraction manifest records both archive and overlay hashes. A
tracked overlay wins only for the selected layered view; the archive bytes and
hash remain separately recorded.

## Closure gate

- Ledger rows: 1025
- Row kinds: {"recipe-association": 83, "renderer-setting": 214, "runtime-pass-identity": 269, "source": 459}
- Mapped: 954
- Excluded with evidence: 71
- Unclassified: 0
- Unresolved include references: 0

Target-family row counts: {"atmosphere": 16, "common": 12, "effects": 98, "excluded": 71, "fluid": 39, "forward": 182, "geometry": 112, "lighting": 153, "post": 91, "settings": 214, "shadow": 37}

Every selected source and every parsed recipe `shader:begin` association has a
terminal Phase-1 classification. Exclusion is limited to ordinary 2D UI,
fonts/video, crosshair/indicator, editor paths, and explicit SSFX runtime pass
identities already outside the approved gameplay rewrite. HUD-world, scope,
PDA, night-vision, weapon, and non-SSFX gameplay overlay paths remain mapped.

## Evidence and limitations

- `docs/rendering/r5-r4-gameplay-shader-ledger.csv` is the tracked row-level map.
- `_build/r5-shader-migration/r4-reference/extraction-manifest.json` records byte provenance.
- `_build/r5-shader-migration/analysis/semantic-inventory.json` records include closures, recipes, exact duplicates, C++ pass identities, and console settings.
- `tools/r5_shader_corpus_inventory.py` regenerates the inventory and ledger from the extracted snapshot and tracked overlay.
- Regex extraction preserves source spelling and line evidence but does not execute Lua recipes or the HLSL preprocessor. Ordered runtime recipe branches are therefore explicitly marked for source review rather than guessed.
- Unresolved include references can be compiler/system includes or source gaps; they are listed verbatim in ignored evidence and must be resolved before the affected representative shader passes Phase 2.
- Family assignment is architectural intent. Pipeline merging remains gated by reflected ABI, fixed state, topology, attachment/output, sample-count, and parity evidence.

Regenerate after refreshing the serialized archive extraction:

```text
python3 tools/r5_shader_corpus_inventory.py
```
