# PSP memory budget

## Evidence status

The PSP EBOOT has cross-compiled and packaged, and a prior PPSSPP run loaded the converted opening cell and entered the update loop. No PSP-2000/3000 allocation measurement is available. The 64 MiB figure is physical RAM, not an application allocation limit. Loader, firmware, executable configuration, VRAM reservations and fragmentation must be measured on target before an enforceable CPU memory budget is set.

The local opening-area converter estimate for the heaviest exterior 3×3 spot was 34.8 MiB with the 256 texture cap and 22.9 MiB with `--max-tex 128`. This converter estimate is not measured PSP memory and does not include the full runtime, persistent world data, allocator overhead or all transient peaks. Keep it as a preprocessing comparison only; do not treat it as an approved resident-memory budget.

The 128-texel PSP profile is now the converter default. In the 2026-12-13 PPSSPP audit, `ext_m2_m9` loaded with **4,096 KB of cell textures, 0 missing, 28 deferred** (all farther than 400 units); the streaming pass then held **203 resident textures (3,965 KB) with 904 KB free**. The same cell at 256 had 76 deferred textures and pale/untextured roofs and walls. These are PPSSPP/runtime log figures, not a physical PSP heap or VRAM measurement; the 64 MiB hardware envelope and the 4 MiB reserve remain provisional until L4/L5.

The inherited `tools/test/native/README.md` documents an Old 3DS-oriented host allocator cap (39 MB) and a New 3DS profile. These figures are not PSP evidence and must not be copied as PSP available heap.

## Bootstrap reservation (calculated from source)

The bootstrap allocates two `512 × 272 × 4` framebuffer regions and one `512 × 272 × 2` depth region in GE VRAM. The current PPSSPP-verified presentation path leaves the first color page at offset `0` unused and draws/displays only the second page at `0x88000`; depth begins at `0x110000`. The allocation still spans `0` through `0x154000`, totaling `1,392,640` bytes (`1.328125 MiB`). It has no double-buffered rendering yet, and actual PSP GE offsets and usable VRAM remain unverified. Its CPU-side static buffers include a 64 KiB GU command list and a 1 KiB RGBA8888 checker texture. These are source-derived reservations, not a PSP free-VRAM/free-heap measurement.

The current `source/psp/cell_renderer.cpp` object has source-derived `.bss` scratch of 393,216 bytes for 16,384 `GuVertex` records, 212,992 bytes for 1,024 transparent draw records, and 2,048 bytes for their sort indices. `psp-nm -S build/psp/cell_renderer.o` reports these symbol sizes. This queue is fixed-capacity and fails rendering explicitly if a frame exceeds it. These figures are object-level static storage; they do not measure total executable RAM use or runtime heap availability.

The smooth interior fog adds one 32×32 RGBA4444 texture: 2,048 bytes of static `.bss` in `source/psp/cell_runtime.cpp` (`s_fogTexels`), no heap allocation and no per-frame allocation. The map-note markers use the existing 2D rectangle path. Neither changes the resident cell texture budget.

## Provisional accounting template

The project instructions give an illustrative 48 MiB envelope only if measurements support it. Every value below is presently **unmeasured**; no capacity is claimed.

| Region | Initial planning allowance | Measured PSP high-water | Notes |
|---|---:|---:|---|
| Core, executable and stacks | 8 MiB illustrative | NOT MEASURED | Separate static/loader use from heap if measurable. |
| World and gameplay | 8 MiB illustrative | NOT MEASURED | Persistent world state separate from render cache. |
| Texture cache | 10 MiB illustrative | NOT MEASURED | Track main RAM and VRAM copies independently. |
| Geometry and animation | 7 MiB illustrative | NOT MEASURED | Include GE-visible buffers and staging ownership. |
| Collision | 4 MiB illustrative | NOT MEASURED | Keep gameplay-critical state intact. |
| Audio | 2 MiB illustrative | NOT MEASURED | Include voices and streaming buffers. |
| Streaming and scratch | 3 MiB illustrative | NOT MEASURED | Bound concurrent reads and decode buffers. |
| Reserve | 6 MiB illustrative | NOT MEASURED | Keep within a verified application envelope. |
| **Total planning envelope** | **48 MiB illustrative** | **NOT MEASURED** | Revise explicitly from target measurements. |

VRAM is tracked separately. A PSP framebuffer/depth allocation and render resources must fit within measured usable VRAM; nominal capacity alone is not evidence. Track largest free block/fragmentation, allocation failures, cache occupancy, transient decode buffers, command buffers and GE resource lifetimes.

## Required probe

M1 should report successful/failed allocations across bounded request sizes and retain a reserve, while recording firmware/loader, PSP model, CPU clock, executable configuration and largest successful block. The bootstrap now logs a post-Session `mallinfo` snapshot and probes the largest real `malloc` request up to 128 MiB; that probe can expand the C heap and perturb allocator state. A previous search incorrectly bounded its request size by `mallinfo().fordblks`, and no post-Session measurement has yet been collected with the corrected probe. Do not exhaust memory in a way that risks unstable test conditions. Physical PSP measurements are required before updating this table with capacity claims.
