# PSP memory budget

## Evidence status

**No physical PSP-2000/3000 memory measurement is available (L4/L5 deferred).** PPSSPP values are emulator-only and
must not be treated as hardware capacity. The 64 MiB figure is physical RAM; loader, firmware, executable
configuration, VRAM reservations and fragmentation must be measured on target before an enforceable budget is set.
Largest usable user heap observed in PPSSPP is about **18 MiB**. The full-island package now runs with ADR 0001
streaming: retained game tables are **5,260 KB** on `out/full` (objects, actors, first-person items, enchantments and
leveled lists streamed from compact `.mwrs` stores; distant terrain grid kept on card). Full-package two-cell exterior
`ext_m2_m10` + `ext_m2_m9` loads with `0 missing, 0 deferred` textures and 60 fps in PPSSPP: **736 KB** linear free
after entry on a normal load, **688 KB** after one save/load reload, and **688 / 592 / 576 / 592 KB** across four
repeated reloads (`save-load=4`), with no allocation failures or OOM. This resolves the previous reload failure, but
remains well below the provisional 4 MiB reserve.

## Verified runtime budgets (PPSSPP L3, current profile)

- Cell transient arena: **1,664 KiB** (`source/psp/cell_runtime.cpp`); collision load reserves the nine hidden-triangle
  floats up front so hiding/showing triangles never reallocates an exact-size collision vertex array. The cell table is
  reserved once, the UI theme ownership is transferred instead of duplicated, and the packed-texture index capacity is
  released on cache teardown. This removed the full-package reload allocation failures; measured reload results are
  above.
- Texture budget per cell: **6,144 KiB** (`source/platform/console.cpp`), fixed-residency: runtime streaming is
  disabled on PSP (`cellTextureStreaming = false`); each cell loads nearest textures within budget and frees on cell
  unload. Explicit release fallback remains under memory pressure.
- Default converted texture edge: **128 texels**, 8-bit palettized PTX1 format 3 (8-bit index + 256-entry RGBA8888
  palette), half the memory of 16-bit formats. `tex.pak` reduces file-open/stat overhead, not payload bytes.
- Frame geometry arena: **2 MiB** (`kFrameGeometryBytes`); compact multi-cell static cache limit is arena minus
  128 KiB transient reserve. Cached 12-byte GE vertices plus per-cell model matrices; transient draws use the
  remainder. A 2.5 MiB arena was tried and rejected (starved exterior heap).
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
  metadata entries), bounded by loaded records for objects/actors/first-person items/enchantments/leveled lists;
  no `CardText` heap for dialogue had been spilled; full-package retained tables measured **5,260 KB**. On world
  reload (`dropStreamedCaches`) transient stream caches are released. Bounded eviction/pinning of loaded record
  definitions is still open; the provisional 4 MiB reserve is not met.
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
| Full package (`out/full`) retained game tables | 5,260 KB | streamed objects/actors/items/enchantments/leveled |
| Full package two-cell `ext_m2_m10` + `ext_m2_m9` | 0 missing/0 deferred, 736 KB linear free normal / 688 KB after reload / 576–592 KB repeated reloads | 60 fps PPSSPP; no allocation failures; still below 4 MiB reserve |

## Required physical probe (when hardware available)

The bootstrap logs post-load `mallinfo()` and probes largest allocatable `malloc` block (the probe can grow the C
heap, so do not use it as a free-memory total without isolating it). On hardware record: model/firmware/loader, CPU
clock, executable configuration, arena/used/free, largest free block, per-cell texture high-water, geometry arena
high-water, audio buffers/underruns and save/log writes. Test repeated A→B→A transitions and 30-minute soak. Until
then keep the 48 MiB planning envelope in `AGENTS.md` illustrative and provisional.
