# P0-A full-world object/actor streaming — evidence and proposal

Status: proposal for maintainer/architecture review. Slice 1's standalone record-store module/tests exist
(`tools/convert/recordstore.py`, `tools/test/psp_recordstore_test.py`); nothing is wired into the converter/runtime or
manifest yet, and nothing in this note is claimed implemented.

## Measured blocker (PPSSPP profile builds, `out/full`, 2026-12-22)

- `out/full` conversion: 3,290 cell files (all 2,538 ESM `CELL` records + 752 generated terrain grid tiles),
  3,524 textures, `tex.pak` 40,853,648 B, 1.5 GiB on disk, 956 s; `psp_render_audit.py --data out/full` reports
  `NO ISSUES FOUND`.
- Game data load (`gameLoad`) after parsing: `game: 9972 objects, 632 scripts, 1721 topics, 620 journals, ... heap used
  11161 KB` (generated package totals: 9,972 objects, 2,885 actors, 1,721 topics, 20,883 speaker-filtered responses,
  620 journals). Section deltas from the log: base cell/JSON tables ~5.6 MB, actors +~2.5 MB, objects +~2.4 MB,
  scripts ~0.5 MB, dialogue ~1.2 MB, journal/spells/voices/firstperson/ui/factions ~1 MB.
- Interior start (`imperial_prison_ship`) loads and runs 57–60 fps, but with only 74–127 KB heap free and compressed
  reads failing during viewmodel/hand pieces.
- Door travel to `ext_m2_m9` fails: `world: failed to load ext_m2_m9`, `17871 KB heap used, biggest free block 32 KB`,
  `travel: failed to load Seyda Neen (linear free 32 KB)`.
- Direct exterior start at `ext_m2_m9` loads only 191 KB textures (216 deferred, 19 within 400 units), leaves 64 KB
  linear free, and cannot load neighbour `ext_m2_m10` (`cannot read ...ext_m2_m10.json`, `failed to load ext_m2_m10`).
- A temporary probe skipping dialogue/journal parsing (~1.2 MB saved, reverted) let `ext_m2_m9` load (989 ms travel,
  352 batches, 13 actors) but still only with 384 KB textures / 200 deferred textures and 160 KB largest free block.
  This shows trimming dialogue/journal alone cannot solve P0-A.
- A temporary experimental object-store integration (object tables loaded lazily from `records_objects.mwrs`;
  changes reverted, not committed) reduced boot game tables to `heap used 8812 KB` vs `11161 KB`, let `ext_m2_m9`
  reach `textures 2223 KB (0 missing, 42 deferred)` vs 191 KB / 216 deferred, but still left `64 KB` linear free and
  `world: failed to load ext_m2_m10`; the first frame did not complete in the test window (after `post-start newlib
  heap ... free 96 KiB`, lazy object materialisation for the 352 drawn batches exhausts the remaining heap and the
  out-of-memory path stalls). This confirms object streaming helps materially but actors, bounded eviction/pinning
  and neighbour streaming must be integrated together before first-frame load is viable.
- Default `out/world` two-cell town route currently reports `528 KB` linear free (`textures 3303, cells 3057,
  actors 1341, sounds 44 KB`), below the provisional 4 MiB P2-G reserve. P2-G therefore shares the P0-A requirement.

## Requirements

1. Load the full-island package without OOM on PSP-2000/3000 (64 MiB RAM, user heap measured ~18 MiB in PPSSPP;
   physical hardware L4/L5 deferred).
2. All 2,538 ESM cells/content reachable and usable: objects, NPCs/creatures, dialogue, journals, quests/scripts.
3. Preserve object identity, ref positions, stolen/owned/gold/journal/quest state and save/load semantics; never silently
   drop gameplay-critical objects or actors.
4. Keep bounded queues/caches and report high-water marks; no unbounded streaming threads.
5. Preserve full textures for visible cells (no systematic texture deferral as a solution).
6. Asset-free public CI; game data remains local-only.

## Options

### Option A (recommended): on-demand object/actor record streaming with a compact package index
- Converter emits a versioned compact record store (e.g. `records.bin` + offset/id index) for object and actor
  definitions, in addition to current JSON for 3DS/host compatibility (manifest version bump, profile-specific).
- Runtime `GameData` keeps lightweight id→record references; loaded cells pin the object/actor records their refs
  need. Global lookups (`game.object(id)`, actor lookups, script/dialogue item/actor references) load through a
  bounded single-job/cache; eviction never removes records pinned by loaded cells, player inventory/spells, active
  dialogue/scripts, or pending saves.
- Requires replacing `Ref::obj` raw pointer lifetime assumptions with stable per-cell record ownership or handles,
  and auditing `g.objects`/`g.actors` direct access sites (few direct map loops observed; most access goes through
  `game.object(...)`/`actor(...)`).
- Use the existing bounded `StreamJob`/worker pattern and `CardSlices`-style checksums; failures must be explicit
  (missing/corrupt record) rather than silently dropping.
- Risks: large refactor of `esmstore`/`worldimp`/`livecellref`, save compatibility (save by id/state, not pointers),
  boot-time index memory (~hundreds of KB, not currently in the 11 MB resident tables).

### Option B: regional/full-world package segmentation swapped on travel
- Split the island into packages loaded on door/travel transitions; smaller per-package tables.
- Rejected for now: changes traversal semantics, requires load boundaries/hysteresis and cross-package persistent state,
  and makes seamless exterior cell borders harder; still needs a bounded object/actor cache for large regions.

### Option C: compress/trim resident tables without streaming
- Compaction of strings/structs and dropping unused fields could save maybe 1–2 MB at best; direct needs ~4–5 MB
  plus texture headroom. Does not meet full-world acceptance.

## Proposed implementation slices (incremental, each testable)

1. Converter emits `records.bin` (+ index) for object and actor definitions; keep current JSON output unchanged;
   add synthetic round-trip/checksum tests and manifest version validation. Prototype format/module and synthetic
   round-trip/checksum/determinism tests are in `tools/convert/recordstore.py` + `tools/test/psp_recordstore_test.py`.
   An optional `MW3DS_RECORD_STORE=1` path is wired in `level.py` (off by default; not in the manifest/runtime
   contract, pending approval) and was verified locally on `out/world`: 3,545 objects -> 1,221 KB, 274 actors -> 130 KB;
   on `out/full`: 9,972 objects -> 2,363 KB, 2,885 actors -> 1,417 KB; the package audit remained clean. The full
   object/actor record blobs are ~3.8 MB on disk, confirming that the resident 11.2 MB JSON tables cannot simply be
   duplicated: runtime integration needs an index/cache with pinning and streaming, not whole-store preload. A
   standalone C++ reader (`source/platform/record_store.{hpp,cpp}`) with bounds/CRC/raw-length/zlib checks and host
   test `tools/test/psp_record_store.cpp` exists (PSP cross-compile clean). It keeps the index in its compact on-disk
   bytes (24-byte entry metadata; no per-id std::string allocations): full-island index estimate is ~511 KB raw index
   bytes + ~308 KB entries (~0.8 MB), not the 11.2 MB JSON tables, while record payloads stay on card (~2.4 MB objects
   + 1.4 MB actors). A bounded LRU cache prototype (`source/platform/record_cache.{hpp,cpp}` +
   `psp_record_cache.cpp` host test) tests pin/unpin, byte budget and eviction; both are PSP-cross-compile clean and
   not wired into GameData/World yet. Cross-language interoperability is checked in CI: a store written by
   `tools/convert/recordstore.py` is opened/validated by the C++ `RecordStore` reader CLI (`psp_record_store.cpp`
   path/id mode, `iron_dagger` must return the expected JSON). Not wired into `manifest.json` or runtime yet.
2. PSP runtime loads only index/metadata at boot; implement bounded record cache + pin set; unit/host tests for
   eviction/pinning and save identity; measure boot heap delta on `out/full` (target: reduce resident game tables from
   ~11 MB toward base ~5.6 MB + index).
3. Wire cell loading/ref materialization to pin records for loaded cells; verify `out/full` interior start and
   `ext_m2_m9`/`ext_m2_m10` travel with 0 missing/0 deferred textures and positive reserve; test repeated
   A→B→A and save/load.
4. Extend to main-quest/faction chains on full package; validate counts against ESM (2,538 cells, 11,927 objects,
   2,675 NPCs, 2,358 dialogue records, 23,693 INFO) and update `STATUS`/`MEMORY_BUDGET`.
5. Only after P0-A, re-evaluate P2-G reserve target (4 MiB provisional) and P3-B full-content scenario coverage.

## Open questions for maintainer

- Acceptable record store layout/versioning and whether to generate it for all profiles or PSP only.
- Whether Option A's index/cache overhead or Option B segmentation is preferred if Option A cannot reach the reserve
  target.
- Target reserve after hardware measurements (L4/L5 deferred); do not lower the provisional 4 MiB target silently.
