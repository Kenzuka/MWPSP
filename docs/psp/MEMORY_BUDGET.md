# PSP memory budget

## Evidence status

**No physical PSP-2000/3000 memory measurement is available (L4/L5 deferred).** PPSSPP values are emulator-only and
must not be treated as hardware capacity. The 64 MiB figure is physical RAM; loader, firmware, executable
configuration, VRAM reservations and fragmentation must be measured on target before an enforceable budget is set.
Largest usable user heap observed in PPSSPP is about **18 MiB in the 24 MB user partition** and about **50 MiB** when
the EBOOT requests `MEMSIZE=1` (64 MB mode; `PSP_LARGE_MEMORY=1`, now the Makefile.psp default). On a PSP-2000/3000
with ARK/CFW extra memory enabled, `MEMSIZE=1` requests the largest user partition; with extra memory off the console
falls back to 24 MB (the EBOOT logs a `64 MB mode not granted` warning in that case).

The full-island package now runs with ADR 0001 streaming and the current memory work:
- **64 MB mode (`MEMSIZE=1`), `out/full`, PPSSPP L3:** two-cell `ext_m2_m10` + `ext_m2_m9` loads with `0 missing, 0
  deferred` textures and **36,416 KB** linear free after entry (steady 55–56 fps); as the 3×3 neighbour set streams
  in, all 9 cells load with `0 missing, 0 deferred` and **19,824 KB** linear free (55–56 fps). Four repeated
  save/load reloads (`save-load=4`) leave **19,584 / 19,712 / 19,584 KB** linear free with `0 missing, 0 deferred` and
  no allocation failures/OOM. The **4 MiB reserve target is met** in the supported 64 MB configuration (PPSSPP L3;
  physical L4/L5 remains pending).
- **24 MB fallback (`MEMSIZE=2` or CFW extra memory off; PSP-1000 is unsupported):** the same workload runs at
  60 fps in PPSSPP and now leaves **3,648 KB** linear free after initial entry and **2,928 KB** after a save/load
  reload (up from 736/576 KB), with no allocation failures/OOM. It remains below the provisional 4 MiB target; the
  game logs the missing 64 MB mode at boot.
- Retained game data at the end of `gameLoad` is **4,697 KB** heap used (including the 1,664 KiB cell arena; measured
  `game: 81 objects, 632 scripts, 1721 topics, 620 journals, 217 sounds, 4360 voices, heap used 4697 KB`), down from
  the pre-work 5,388 KB. Static cell geometry is compacted once per cell by `pspCellGeometryPrecache`, after which
  the packed 16-byte source vertex buffers are released and the 5-byte/vertex relight metadata drives day/night and
  carried-light re-shading (`buildCellCache`, `relightCellCaches`).

## Verified runtime budgets (PPSSPP L3, current profile)

- Cell transient arena: **1,664 KiB** (`source/psp/cell_runtime.cpp`); collision load reserves the nine hidden-triangle
  floats up front so hiding/showing triangles never reallocates an exact-size collision vertex array. The cell table is
  reserved once, the UI theme ownership is transferred instead of duplicated, and the packed-texture index capacity is
  released on cache teardown. Static cell geometry is precached into the existing 2 MiB `s_frameGeometry` compact
  cache with per-cell blocks and 5 bytes/vertex relight metadata; packed source vertex buffers are freed immediately
  (`pspCellGeometryPrecache`, called after each cell load on the main thread), avoiding a both-cells source peak.
- Heap/runtime compaction on PSP: `Atom` strings use 64 KiB blocks and an open-addressed 4-byte pointer table (no
  per-string hash node); skeleton keys use compact 10-byte rotation / 8-byte per-track quantised translation / 4-byte
  scale keys (4 humanoid/monster skeletons loaded: 659 KB, was 884 KB); actor meshes store quantised 6-byte source
  positions and raw 8-byte influences (cell actors extra heap 504 KB, was 671 KB); view-model skeleton keys use the same
  compact encoding (195 KB). These reduce the 24 MB fallback pressure and keep the 64 MB mode reserve far above target.
- Texture budget per cell: **6,144 KiB** (`source/platform/console.cpp`), fixed-residency: runtime streaming is
  disabled on PSP (`cellTextureStreaming = false`); each cell loads nearest textures within budget and frees on cell
  unload. Explicit release fallback remains under memory pressure.
- Default converted texture edge: **128 texels**, 8-bit palettized PTX1 format 3 (8-bit index + 256-entry RGBA8888
  palette), half the memory of 16-bit formats. `tex.pak` reduces file-open/stat overhead, not payload bytes.
- Frame geometry arena: **2 MiB** (`kFrameGeometryBytes`); compact static cell cache limit is arena minus 128 KiB
  transient reserve. Cached 12-byte GE vertices plus per-cell model matrices and relight metadata; transient draws use
  the remainder. A 2.5 MiB arena was tried and rejected (starved exterior heap).
- Actor meshes: direct 24-byte GE layout caches; library actor meshes converted once at load; skinned/morph writes
  positions in place; blended/fading fallbacks expand transiently.
- Transparent draw queue: fixed capacity 512 entries (`kMaxTransparentDraws`); overflow skips a blended draw rather
  than aborting the frame. Sprite ring cap: 400 quads/frame.
- Weather precipitation scratch: one 64-quad batch = 6,144 B vertices + 768 B indices static `.bss`; particle state
  ~11.4 KB; weather particle textures are lazy (base set total ~131 KB; active Rain 68 KB, Ashstorm 33 KB; Bloodmoon
  adds snow/blizzard). Weather ambient loop sounds are cached by `soundCacheBytes = 1024 KiB` (rain 290 KB,
  ashstorm 207 KB). Long looping effects (>=128 KB) stream through four audio-driver loop rings: 4×8192 samples = 64 KB
  static `.bss`, 8 KB scratch, and transient open descriptors; this freed the large decoded loop cache
  (measured `sounds 44 KB` vs 866 KB). Actor dynamic-light base colours are stored as RGB565 (2 B/vertex; ~84 KB for 42,078 actor vertices, saving ~84 KB from RGBA8888). Default package linear free after two cells measured **864 KB** on
  `ext_m2_m9` (was 32–64 KB), and re-measured **528 KB** on the current `out/world` `ext_m2_m9` -> `ext_m2_m10`
  noon Clear (`textures 3303, cells 3057, actors 1341, sounds 44 KB`, steady `heap free 29–106 KB`); still below the
  provisional 4 MiB reserve; full-world content uses streamed record stores (see below).
- Record streaming (PSP, manifest `record_store` present): compact `MWRS` indexes only (concatenated ids + 24-byte
  metadata entries), loaded records for objects/actors/first-person items/enchantments/leveled lists; `gameLoad` ends
  at **4,697 KB** heap used including the 1,664 KiB arena. On world reload (`dropStreamedCaches`) transient stream
  caches are released. Streamed `Object` and `ActorDef` definitions are bounded: `GameData::trimStreamedCaches` and
  `ActorCollection::evictUnpinned` keep at most 256 objects / 64 actors of oldest-loaded unpinned records, pinning all
  live `Ref`/inventory ids and active stream worker records (`World::trimStreamedDefinitions` on the 5 s eviction
  tick). PPSSPP L3: natural ship→Seyda Neen `stream: evicted 149 objects, 0 actors (cache 256 objects, 61 actors;
  pins 240 objects, 21 actors)`; forced `stream-trim` `evicted 151 objects, 41 actors` (24 MB `150 objects, 41 actors`)
  with cells still 0 missing/0 deferred. The remaining fp-item/enchantment/leveled caches hold small full-content sets
  (3,063 / 573 / 330 records) and are released on reload; the 4 MiB reserve is met in 64 MB mode with the current
  full-island workload (the 24 MB fallback is below it and warns at boot).
- Static framebuffer/depth/GE reservations are source-derived; current PPSSPP presentation uses PSP framebuffers and
  scratch buffers. Measure actual PSP VRAM/GE offsets before claiming capacity.

## Current package measurements (PPSSPP, default package `out/world`)

| Item | Value | Notes |
|---|---:|---|
| Default package disk size | ~616 MiB | 167 cells; local converted data only |
| `cells/` | ~70 MiB | MWC1/MWZ1 compressed |
| `tex/` + `tex.pak` | ~36 + 29 MiB | 2,619 PTX1 textures; pack is optional loaded copy path |
| `snd/` | ~341 MiB | SND1 PCM16 + voice files |
| `music/` | ~102 MiB | streamed, not all resident |
| Seyda Neen cell texture load | 0 missing/0 deferred | both `ext_m2_m9` and `ext_m2_m10` in current pack build |
| Exterior linear free after 2-cell town | ~1 MB range | report actual `state:`/`cellmem` lines when profiling |
| Default package runtime heap high water | ~16 MiB of ~18 MiB | PPSSPP only; full package now streams tables |
| Full package (`out/full`) gameLoad heap | 4,697 KB | includes 1,664 KiB cell arena; streamed records + compact Atom table/blocks |
| Full package two-cell `ext_m2_m10` + `ext_m2_m9` (64 MB, `MEMSIZE=1`) | 0 missing/0 deferred, 36,416 KB linear free after 2 cells; 19,824 KB with all 9 neighbours loaded; 19,584–19,712 KB after 4 reloads | 55–56 fps PPSSPP; 4 MiB reserve met; no allocation failures |
| Full package same workload, 24 MB fallback | 0 missing/0 deferred, 3,648 KB linear free normal / 2,928 KB after reload | 60 fps PPSSPP; still below 4 MiB; boot logs `64 MB mode not granted` |

## Required physical probe (when hardware available)

The bootstrap logs post-load `mallinfo()` and probes largest allocatable `malloc` block (the probe can grow the C
heap, so do not use it as a free-memory total without isolating it). On hardware record: model/firmware/loader, CPU
clock, executable configuration, arena/used/free, largest free block, per-cell texture high-water, geometry arena
high-water, audio buffers/underruns and save/log writes. Test repeated A→B→A transitions and 30-minute soak. Until
then keep the 48 MiB planning envelope in `AGENTS.md` illustrative and provisional.
