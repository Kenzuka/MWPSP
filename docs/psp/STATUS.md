# PSP port status

## Handoff 2026-12-13 (Fargoth's dialogue, a written save, and the draw cost that sorting did not move)

PPSSPP (L3) only; physical PSP (L4/L5) still **NOT RUN**.

**Dialogue with a walking NPC.** The harness gained `goto npc <id>` and `face npc <id>` (the live
position each frame, `World::findRefAnywhere`, waiting rather than "arrived" when the ref's cell is not
read) and `talk <id>` (the Use action on that reference, through the same `Session::playerActivate` the
ray calls; a dev step, not a player input). In Seyda Neen:

```
use: tap on 4 (fargoth), controls 1
profile state: screen 1 menu 1 dialogue 1 ... yaw -1.405
dialogue: the talk read 0 topics back whole (0 KB) and probed 6 (163 responses walked, 33 decoded), 2 reads of the card, 92 ms
```

Fargoth's greeting and topics render (PERSUASION, RING); DOWN + CROSS fetches the RING response.

**A save is written.**

```
save: ms0:/PSP/GAME/MWPSP/saves/save_001.json written (Seyda Neen): 11 KB in 54 ms
      (put together 3, packed 23, card 28), file 3 KB, 1 cells' changes kept, 24 refs changed
```

Loading it back in the same session is **not verified**. `TextureCache` had no destructor (a torn-down
session dropped its entry pointers and left their textures allocated); it now frees them, and the reload
drains after the destructor. The measured stages:

```
reload: free before shutdown            893 KB
reload: free after shutdown (cells)   3,072 KB
reload: free after the session        4,189 KB destructor
world: outside in Seyda Neen (0 cells loaded), linear free 32 KB
```

The reload's fixes so far: `cellLoad` now takes its texture budget from the heap it actually finds
(largest block + spare, less a reserve; 4 MB normally, 8 MB when a save is loading), and a save's load
frees the distant land before reading the cell and skips it for that session. The saved cell now loads
with 0 missing textures and the session starts:

```
cell: ext_m2_m9.cel: texture budget 855 KB of 3584 KB: the heap has 9047 KB for everything
cell: ext_m2_m9.cel: 336 batches, 85,438 tris, 13 actors, geometry 1,938 KB,
      textures 866 KB (0 missing, 196 deferred)
world: outside in Seyda Neen (1 cells loaded), linear free 688 KB
cellmem: Seyda Neen entered, 224 KB linear free: textures 1412, cells 1938, actors 1125, sounds 247 KB
frame 55.4 ms (update 30.2, draw 11.5)  [the first seconds, while the save's objects stream in]
```

The reloaded session **is at the saved position and playing**:

```
profile state: screen 0 menu 0 ... cell Seyda Neen grid -2,-9
               player=(-10826.65,-71259.99,187.08)
frame 55.4 ms (update 30.2, draw 11.5)   [first seconds after the load]
```

But the same save writes cell `ext_m2_m10` while the player stands in `ext_m2_m9` (the world's current cell
did not follow the feet on this start path), so the load enters `m2_m10` and then streams `m2_m9`: two
cells, 0 KB free, 196 deferred textures and 55 ms. The saved cell and the saved position must agree, and the
second cell must not load, before the reload meets the 30 fps and fidelity goals; that is the next fix.

**Draw cost did not move.** The batches now draw in a texture-sorted order (`Cell::drawOrder`) and a batch
whose nearest point is past the cell's fog end is skipped; at Fargoth's corner the frame stayed
**33.8-35.2 ms** (draw 14.4-14.8, actors 7.2-7.4) against 33.2-34.4 before. The converter already grouped
textures; the actor expansion of the two or three people in view is the remaining cost, and the square
can reach 54 ms with thirteen actors. 30 fps is still not met there.

## Handoff 2026-12-13 (Seyda Neen enterable on a texture budget; actors culled; the live-read palette fault)

PPSSPP (L3) only; physical PSP (L4/L5) still **NOT RUN**.

**The town cell loads and plays.** Seyda Neen's `ext_m2_m9` is 233 textures, 5,895 KB, beside 5.7 MB of game tables.
Loading all of them ran the heap dry (`18,331 KB in use`, `new` for 203 KB returned null) and the game stopped before
its first profile second. The loader now reads to `g_profile.cellTextureBudget` (3.5 MB on PSP, unlimited on 3DS),
nearest the player's feet first; the rest are deferred and drawn in their vertex colours:

```
cell: ext_m2_m9.cel: 336 batches, 85,438 tris, 13 actors, geometry 1,938 KB, textures 3,594 KB (0 missing, 80 deferred)
start: Seyda Neen, chargen skipped, feet -12104 -74572 364
bootstrap clean exit
profile body: swim 0 ground 1 vz 0 waterZ 0
```

**Actors no longer expand off-screen.** A box around each actor is frustum-tested before its meshes are expanded; in the
square that took actors from 19.8 ms to 1.0 ms a frame:

```
before  frame 54.5 ms  draw 27.3 (actors 19.8, expand 19.4)
after   frame 25.8-29.5 ms  draw 8.9-12.4 (actors 1.0, expand 5.7 with the player's body)
        standing in the square: 17-19 ms
```

**The heap probe is out of the streaming pass.** `heapLargestBlock()` (13 real mallocs, one a failed 128 MB request that
took a third of a second on a full heap) ran every half second and showed as 20-28 ms a frame of "stream". It is probed
every ten seconds now; steady state is 0.07-0.10 ms.

**The rainbow walls were a use-after-free, now fixed.** `cellFree` released *every* name in `cell.textureNames`. A
deferred texture has a name and no handle, so that release took a reference off a texture another cell or an actor still
held and freed it under the GE; the resident-bytes line's absurd totals (777,637 KB / 4,094,046 KB) came from the same
freed handles. `cellFree` now releases only slots that hold a handle, and streaming reads are clean:

```
tex: 157 resident textures (3,581 KB) across 1 cells, free 1,184 KB
tex: 179 resident textures (4,068 KB) across 1 cells, free   882 KB
```

`g_profile.cellTextureStreaming` is on: the town's textures follow the player (the screenshot at Fargoth's corner shows
the stone tower, timber walls, ground and people correctly textured; only the far end of town stays in vertex colours).
A 3.0 MB budget was tried for headroom and starved the view model instead (`no block of 227 KB`, 16 KB free), so 3.5 MB
stays. The worst spot measured in Seyda Neen is **33.2-34.4 ms** a frame (update 3.0, draw 14.4, vblank 15.3-16.8) — 29-30
fps, not comfortably above the line; the 336 batches' state changes and CLUT loads are the next draw-side target.

**Dialogue interaction.** The harness gains `face x y` (goto's steering without the walk) so a tap can be aimed. With
it, Ergalla's dialogue rows are selected with DOWN + CROSS, and TRAINING opens with his skills and prices
(SNEAK 5 → 6, 57G) — a dialogue row's branch rendered end to end. A live training purchase and save/load are **not yet**
exercised; Fargoth wanders from his reference position, so blind aiming cannot reach him (a `face npc <id>` step using the
live actor position is the next harness addition).

## Handoff 2026-12-13 (first cell crossing, dialogue and inventory verified; Seyda Neen's texture wall measured)

Verified in PPSSPP (L3). Physical PSP (L4/L5) still **NOT RUN**.

**A boundary crossing, on the ground.** On a region package whose walkable rectangle contains the cells (`--towns "Seyda
Neen" --margin 9`: 464 cells, 277 actors, 5.7 MB of game data, 2 interiors), a scripted walk south from `ext_m7_0` across
`y=0` logs:

```
world: outside in Bitter Coast Region (2 cells loaded), linear free 8448 KB
world: outside in Bitter Coast Region (-7 -1)
profile state: t28.0 grid -7,-1 player=(-52743.59,-44.64,212.18) ...
profile body: swim 0 ground 1 vz 0 waterZ 0
cellmem: Bitter Coast Region entered, 5040 KB linear free (visit 2): textures 1737, cells 2321, actors 706
```

Two cells resident, 16 actors inflated, standing on land (not swimming, no fall, no held-at-edge), frame 26.0 ms (draw
10.1: two full cells). The earlier failures were not steering: `MWPSP_START_CELL` had selected a horizon-ring cell whose
spawn lies outside the package's walkable rectangle, so `clampPlayerToBounds` pinned the feet to the rectangle's corner.

**Neighbours wait for room for their whole read.** `g_profile.streamMinFree` is 5 MB as before and 8 MB on PSP: a 3 MB
cell begun with 5.8 MB free ran the heap to its last kilobytes (`new` for 3 KB returned null, 18.3 MB in use) and stopped
the game mid-load.

**Dialogue and inventory.** In the census office, `tap` on Socucius Ergalla gives `use: tap on 2 (chargen class)` and
`screen 1 menu 1 dialogue 1`, with a wrapped greeting, service rows and the footer legend; `circle` held opens the
inventory (`INVENTORY`, `GOLD 100`, iron dagger / common pants, shirt, shoes, `WEIGHT 3`, control hints). Screenshot
review found and fixed three UI defects: `uiText` cut every string at 30 characters (the hints ended mid-word), the 5×7
font had no punctuation at all (`LEFT/RIGHT` drew as `LEFT RIGHT`, `FILTER:` as `?? TILTED OIL`), and the filter/weight
lines overlapped the item rows. The harness's `tap` also pressed nothing; it now sends CROSS.

**The blocker this exposed — Seyda Neen's town cell.** `ext_m2_m9` (336 batches, 85,438 triangles, 13 actors) needs
**5,895 KB of textures and 1,938 KB of geometry**; with the 5.7 MB of game tables the heap is left with **416 KB**. A
session that starts inside this cell hangs before its first profile second, and no neighbour can ever load. The cells
around it (`ext_m2_m10`, 152 KB) fit, so the town itself is the pressure point — exactly where the main quest begins.

This is a maintainer decision: keeping the original textures at full resolution does not fit beside the game tables on
the PSP. The options are (a) downscale the largest tiling textures (visual compromise, needs approval), (b) keep them and
stream textures per batch from the card (no visual loss, large renderer change), or (c) 4-bit palettes where the colours
allow it (measured: only 6 of 278 textures have ≤16 colours, so this buys little).

Reproduce: `MW3DS_PROFILE=psp MW3DS_OUT=out/region9 /tmp/mwpsp-conv/bin/python tools/convert/level.py --towns "Seyda Neen"
--margin 9 --interiors office --jobs 14`, then `python3 tools/convert/palettize.py out/region9`.

## Exterior renderer follow-up

The PSP world pass now draws visible loaded neighboring cells and fills gaps with coarse terrain
from `distant.bin` and a tiled sea surface. The coarse terrain uses a single reusable CPU scratch
cell and the detailed and coarse passes share the existing view distance. Distant static objects
still need a PSP draw path.

Terrain overlays keep the converter's layer order after opaque geometry has filled depth. The blend
pass writes depth for alpha-tested surfaces and honors an actor material's explicit depth-write
setting at full opacity. The static vertex cache retains the live index buffers so that a script or
item pickup can hide geometry immediately. A two-MiB staging buffer and the existing 64-KiB GU list
are reused only after GE completion when either fills. Regular PSP conversion includes eight indexed
water frames by default.

Final rendering verification was deferred at the maintainer's request. Visual camera sweeps, cell
transitions, underwater rendering and physical PSP execution remain unverified for this change.

## Current issue triage

See [RUNTIME_ISSUE_TRIAGE.md](RUNTIME_ISSUE_TRIAGE.md) for the active opening-scene issues and per-issue evidence. The user visually confirmed the lower hull stays visible without stripes, Jiub's eyes are red, and his face is upright. Source review found the opaque texture bug: PSP PTX RGB565 encoded red and blue in opposite bit positions from PSPSDK `GU_PSM_5650`. PTX1 is version 3 and the PSP conversion cache key is version 3. The user's existing original-derived package was converted in-place by swapping only those color bitfields; raw source reconversion was unavailable because Python `miniaudio` is missing.

## Handoff 2026-12-12 (8-bit paletted textures: two exterior cells resident)

Measured first, then fixed. `ext_m2_m10` needs **4.33 MB** of textures and its neighbour `ext_m2_m9` **11.06 MB** (8.6 MB of
them not shared) at 16 bits — every one of those textures is a 256×256×2-byte blob — so the neighbour could never fit and
outdoors stayed at one cell. Halving the bytes per texel is what makes two cells possible.

- `source/platform/ptx1_format.hpp`: PTX1 gains format 3, **8-bit indices plus a 256-entry RGBA8888 palette** at the end of
  the payload (palette offset aligned to 16, as the GE's CLUT load wants it). Old packages (formats 1 and 2) are still
  valid; the version stays 3.
- `source/platform/psp_texture.cpp`: format 3 becomes `GU_PSM_T8` with `texture->palette` pointing into the same block.
  `source/psp/cell_renderer.cpp` loads the CLUT (`sceGuClutMode(GU_PSM_8888, …)`, `sceGuClutLoad(32, palette)`) before
  drawing an indexed texture.
- `tools/convert/psptexture.py`: `encode_indexed`, palette by median cut on the colours actually present, pixels mapped
  through a 5-bit-per-channel lookup. On a real cell texture: 131,092 → 66,580 bytes, **PSNR 40.1 dB**, 0.1 s each.
  `tools/convert/palettize.py` re-encodes a converted package's textures (in place or `--dry-run`, `--cell` to choose).
- `source/mwrender/objects.cpp`: the cache's byte count is now one function (`platformTextureBytes`) used by both the add
  and the release. Before that the indexed size was added and the 16-bit size subtracted, so the count wrapped to 4 GB.

Result in PPSSPP (L3), same run as before: the 278 textures of the two Seyda Neen cells went **12.7 MB → 6.6 MB**, the
first cell's texture spend fell `4,435 → 2,314 KB`, and **`ext_m2_m9` now loads whole** — `336 batches, 85,438 tris, 2 doors,
3 sky, 13 actors, collision 15,706 tris, textures 4,444 KB, 0 missing` — where before it ended at 0 batches. A screenshot of
the paletted exterior looks the same as the 16-bit one (no banding, HUD intact).

What this exposed, measured on the next run: with **both** cells in, the heap is at 48 KB, and a build that *starts* in the
bigger cell (`MWPSP_START_CELL=ext_m2_m9`) fails outright — `cell: ext_m2_m9.cel: 336 batches … textures 5895 KB` then
`world: failed to load ext_m2_m9`, `16276 KB of heap used, biggest free block 48 KB`. So the port now has two cells in the
worst case and needs the next step on memory (4-bit paletted textures, eviction of cells behind the player, or a smaller
distant-land/sound budget) before a grid boundary can be crossed in this area.

Scripted-run harness additions (`MWPSP_AUTOINPUT=1`, dev builds only): a `tap <button>` step (one frame, so the game sees
a Use tap rather than a hold) and a `goto <x> <y>` step that steers the pad toward a world point using the player's pose
(`pspAutoInputPose`, provided by the runtime). With them the door path is instrumented end to end:

```
use: tap on 8 (ex_nord_door_01), controls 1
door: ex_nord_door_01 is shut (lock 100, gate 0)
```

That door is the census office's, locked at 100 until chargen ends — faithful to the original. The office has three other
doors to Seyda Neen (unlocked), and the ship has `chargen_shipdoor`; none of those transition runs completed yet because
straight-line pursuit keeps meeting furniture and NPCs inside the office, and the exterior walk needs the memory headroom
above. That is the next task.

## Handoff 2026-12-12 (exterior check: Seyda Neen loads and renders)

Built with `MWPSP_START_CELL=ext_m2_m10` (a Seyda Neen grid cell) and run in PPSSPP. `World::load` found the cell by its
file stem, the exterior loaded (**177 batches, 51,701 triangles, 3 sky batches, 6 actors, 11,854 collision triangles,
0 missing textures**), the player stood at `(-12104.00,-74572.00,272.91)` with controls on, and a screenshot shows the
coast, trees, terrain and the HUD. Draw was 0.84 ms of cell plus 1.73 ms of actors; collision queries visited 857–1,667
triangles a frame (exteriors are larger than interiors, still far below the 5,100 the ship had before the grid change).

## Handoff 2026-12-12 (PSP allocation: cells' arena, bounded `new`, resilient log)

The port had three allocation defects that only show once a second cell has to stream in. All three are fixed; the
first two were what kept exteriors to a single cell.

- **The cells' arena was never created.** `cellArenaInit` was only called from the 3DS `engine.cpp`, so on PSP every
  cell block came from the heap and `CellScope` did nothing. `pspCellRuntimeInit` now creates a 2 MB arena before
  `World::load` (`arena: 2048 KB for the cells`). It is deliberately modest: a cell's textures are the larger half of its
  memory and must come from the heap because the GE wants them 64-byte aligned while the arena aligns to 8.
- **`new` had no PSP implementation.** The 3DS `operator new` loops until memory comes back, which on PSP is a hang.
  `source/platform/new_psp.cpp` gives PSP the same routing (cell arena while a `CellScope` is open, then the heap, then
  the arenas' spare, then the reserve once) and, if all of that fails, **logs the size and returns null** instead of
  waiting for ever. `delete` returns a block to whichever arena holds it.
- **`cellLoadHasRoom` asked the wrong question outdoors.** Its PSP branch required `pspHeapFreeBytes() > 5 MB`, but that
  function is `mallinfo().fordblks`: the free space *inside the arena newlib has already taken*, which is ~100 KB after
  the first exterior cell while 5 MB could still be allocated. It now measures `heapLargestBlock() + fordblks + the
  cells' arena's largest`.
- **The boot log disabled itself on one failed sync.** `pspLogVf` called `sceIoSync` per line and set `s_log_disabled` if
  it ever failed, which silently ended logging mid-run (a run looked crashed when it was still playing). Writes now go
  out immediately and the main loop syncs once a second (`pspLogFlush`).
- **A cell read textures before its geometry.** `cellLoad` read each batch's texture as it went, so a cell that could
  not fit its geometry had already spent megabytes of the cache. It now reads the texture names, then the geometry, then
  (only if the room is there) the textures, and asks the cache whether the room it has would hold the textures it does
  not already share: `181 of its 233 textures are new and want about 8277 KB, 3654 KB can be had: it waits`.

What is still open (R11): a neighbouring exterior cell is refused or skipped, and the reservation now says exactly why.
With the arena at 1 MB so the 5 MB gate lets the cell start: `cell: ext_m2_m9.cel: 181 of its 233 textures are new and
want about 8277 KB, 3654 KB can be had: it waits` — the cell's geometry is read and then thrown away rather than
spending the texture cache on it (before the reorder, that cell left **4,494 KB of textures in the cache, 0 batches and
48 KB of heap**). `cellmem` at the first cell reports `textures 1761, cells 1083, actors 216, distant 1, sounds 575 KB`,
so the ~14 MB in use is mostly game data plus allocator overhead, and one Seyda Neen cell's texture set (4.4 MB by the
cache's own count) is what a second cannot fit beside. The next step is texture eviction for cells out of sight (past the
fog, they cannot be seen) and a smaller exterior texture footprint in the PSP conversion profile; both need their own
measurement.

Verified after these changes: the scripted opening still runs end to end — name `"AAA"` committed, `CharGenWalkNPC`
enables the controls, and the player walks `(61.00,-135.00)` → `(67.65,-59.30)` → `(36.98,-3.48)` — with no `memory:`
line and a steady 46 ms frame.

## Handoff 2026-12-12 (collision grid, second performance pass)

Measured with `MWPSP_PROFILE=1` plus a new `profile collision per frame` line (floors, rays and the triangles the
collision grid handed them). In the prison ship the body asked the grid eight times a frame and was handed **5,100
triangles**, because the converter's grid is one cell per 128 world units (right for the land, far too coarse for an
interior whose 3,198 collision triangles then land ~200 to a cell).

`collisionRefineGrid` (`source/mwphysics/physicssystem.cpp`, called after `collisionRead` in `source/mwrender/objects.cpp`)
rebuilds the buckets at about one cell per 16 world units, at most 64×64 cells, each triangle in every cell its XY bounds
touch — the same triangles, so every query answers what it did before. `source/components/debug/profile.hpp` gains
`g_collisionTrisVisited` for the measurement.

| | Before | After |
|---|---|---|
| Collision triangles visited per frame | 5,100 | ~500 |
| Player update | 4.6 ms | 0.76 ms |
| Update | 10.7 ms | 5.3 ms |
| Frame (PPSSPP, vblank-paced at ~20 fps) | 53.4 ms | 46.4 ms |

`tools/test/psp_collision_grid.cpp` (+ `.py` runner) proves the equivalence on the host: a 876-triangle room on the
converter's 128-unit grid, refined to 16, then 1,230 floor and ray answers compared — all bit-identical, every sphere
contact flag the same, and the centre identical wherever the sample is a body's own position. It also reports the
triangles visited (10% of before). The 36 samples where a sphere is buried in a wall from outside the room push out
through whichever face each grid meets first; that ordering was never part of the behaviour.

A scripted PPSSPP run afterwards still walks the player out of the hold (`(61.00,-135.00)` → `(57.97,-95.49)` at
`moveY` 1.0, feet on the floor at -105.26), so the refined grid did not change what the body does. L4/L5 remain
**NOT RUN**.

## Handoff 2026-12-12 (performance pass, message boxes, name entry, scripted runs)
**State:** the opening is playable end to end in PPSSPP under scripted input: Jiub's greeting, the name panel, the guard's walk and tutorial messages, `EnablePlayerControls`, and walking with the nub. Frame time in the same opening scene is 51–54 ms (19 PPSSPP FPS) against 94–101 ms before. **This is emulator (L3) evidence only; L4/L5 physical PSP is NOT RUN.**

Changes since `4678025` (all on `psp/render-texture-correctness`):

- `source/psp/cell_renderer.cpp`: a cell's unchanging batches are expanded once per cell into the front of the 4 MiB frame arena and reused every frame; animated (flipbook/scrolling), transformed, tinted and overflowing draws keep the old per-frame path with a bounded fallback. 116 of 117 opening-ship batches are cached (2,360 KB), leaving 1,735 KB a frame. Draw submission fell from ~35 ms to ~6 ms.
- `source/platform/audio_psp.cpp`, `source/mwsound/soundmanager_psp.cpp`: music is handed to the mixer through a lock-free ring (`pspAudioStreamSubmit` no longer takes the voice mutex), the mixer mixes in 128-frame chunks, and the music file is read 8 blocks at a time. The sound part of the update fell from 11.5–19 ms to ~0.02 ms.
- `source/psp/cell_runtime.cpp`: new native message-box screen (script `MessageBox` text, L/R scroll, CROSS to answer) — without it the chargen escort script froze at its `MenuMode` guard and player controls never came back; name entry redrawn (letters in their own grid, SPACE/DELETE/DONE as wide buttons, cursor that enters the button row) and the 3D scene skipped while it is up; a `profile state`/`profile scripts` line for run diagnosis.
- `source/psp/autoinput.c/.h`, `MWPSP_AUTOINPUT=1`, `host0:/mwpsp-input.txt`: scripted pad input for reproducible runs (never compiled into a normal build).
- `MWPSP_PROFILE=1`: the per-second update/draw breakdown is now opt-in; the counters stay, the report does not, because it filled the 64 KiB log within a minute.
- `source/mwscript/controlextensions.cpp`: logs which script disables/enables player controls.
- `source/mwsound/soundmanager_psp.cpp`: logs each spoken line (ref, voice file, duration, subtitle).

Measurements (one PPSSPP instance per run, closed after each):

| | Before | After |
|---|---|---|
| Frame | 94–101 ms | 51–54 ms |
| Update | 18–25 ms | ~11 ms (player 4.5, world 0.7, scripts 0.3, sound 0.02) |
| Draw | 34–35 ms | ~6 ms (cell 0.7, actors 5.2, expand 3.8, deform 0.9) |
| vblank | ~41 ms | ~37 ms (now the bound) |

Remaining known costs and gaps:

- Update's largest item is the player update (~4.5 ms) followed by the interior scene/aim path (~0.9 ms); draw's is actor skinning plus submission (~5.2 ms). The frame is vblank-bound, so the next meaningful step is a hardware measurement before more micro-optimization.
- The music `fread` is still on the game thread. It costs ~0.02 ms in steady play but spikes to a few ms when refilling after a stall; moving it to its own thread is the clean fix if hardware shows it.
- The guard's visible walk-out (R7) is not yet confirmed by screenshots; his script reaches every state through `AIEscort` in the logs.
- PPSSPP shows a 6–8 s `sceDisplayWaitVblankStart` stall once after the cell loads (shader compilation); it is treated as an emulator artifact and the scripted harness ignores single frames over 100 ms so it does not corrupt a run.
- `docs/psp/BUILD.md` documents `MWPSP_AUTOINPUT` and `MWPSP_PROFILE`.

## Current handoff (2026-12-12)

**Do not treat the engine as ready for PSP release.** The latest PPSSPP run validates the specific hull edge and Jiub face/color fixes, but performance, sound/animation pacing, guard behavior, input after dialogue, name-entry layout and physical PSP compatibility remain open. PPSSPP was closed after the run.

Latest commits on `psp/render-texture-correctness`:

- `3648667 psp: establish native runtime and gameplay port baseline` — commits the existing PSP runtime port and related docs/tools that had been uncommitted in the worktree.
- `431545e psp: encode alpha textures in GE channel order` — fixes PTX1 RGBA4444 packing to PSP GE ABGR nibble order and bumps the converter cache key.
- The PTX1 schema/version follow-up bumps PTX1 and the manifest's `texture_version` to 3; runtime rejects v1/v2 assets because their RGB565 order has red and blue reversed. The matching converter/runtime fixtures and documentation are updated.

The renderer fixes already in the committed baseline include removal of GU clip-plane state that caused vertical red stripes; per-draw vertex/index storage in a bounded 4 MiB frame arena with CPU cache writeback and frame-boundary reset after GE synchronization; explicit texture-coordinate mode, unit UV scale and zero offset; sky depth-state handling; PSP CPU skinning instead of interpreting PICA packed skin vertices as float vertices; opaque/decal depth comparison adjustments; and near-plane adjustment. The user confirmed screenshots where stripes were absent, but textures/background remained corrupted. These changes have **not** produced confirmed correct final output.

Remaining rendering work should focus on measured CPU draw submission (34–35 ms/frame), actor CPU skin/pose, scene batch/object reduction and correct visibility. PTX1 v3 is visually confirmed for the eye-color symptom, but full texture/background parity and physical PSP output still need checking. Preserve source game assets; do not recolor them.

Verification for the pending PTX1 version follow-up:

- L0 source review: **PASS** for synchronized encoder, runtime decoder, manifest validator and fixtures.
- L1: **PASS** — `python3 tools/test/psp_texture_profile.py` (4 tests), `python3 tools/test/psp_asset_manifest.py` (3 tests), `python3 tools/test/psp_cell_collision.py` (1 test); strict host C++ PTX header and import fixtures both pass.
- L2: **PASS** — strict PSP build with `-Wall -Wextra -Werror`, command: `make -f Makefile.psp PSP=1 BUILD=build/psp-host0-renderfix TARGET=build/psp-host0-renderfix/mwpsp-bootstrap MWPSP_DATA_ROOT=host0:/data`; output `build/psp-host0-renderfix/EBOOT.PBP`.
- L3: **PARTIAL PASS** — one PPSSPP run using PTX1 v3; user confirmed hull clipping, no stripes, red Jiub eyes and upright face. The same run measured 10–11 FPS with long update/vblank stalls, audio underruns increased during stalls, and the user confirmed the guard still does not walk out.
- L4/L5: **NOT RUN**; physical PSP unavailable.

Next owner: continue from the issue-by-issue evidence in `RUNTIME_ISSUE_TRIAGE.md`: optimize update and draw CPU cost; profile physics, actor animation and audio; fix guard escort animation and post-dialogue controls; redesign name entry and reduce its input lag. Test a coherent set of changes once per PPSSPP run, close the instance afterward, then validate on PSP hardware. Do not claim smooth performance from emulator timing.

**Texture rendering lifetime fix:** The PSP world/actor renderer reused one expanded vertex array for every `sceGumDrawArray`. GE draw commands retain vertex pointers until `sceGuSync`, so later batches could overwrite positions, UVs and vertex colors before earlier batches were consumed. It now allocates each draw's vertices and indices from a bounded 4 MiB frame arena, with cache writeback, and resets the arena at the start of the next frame after the previous frame's GE sync. Textured draws explicitly select UV coordinates with unit scale and zero offset; sky geometry no longer writes or tests world depth. These source/build fixes are committed, but their final texture and geometry appearance remains unverified.

**2026-12-12 rendering follow-up:** The user screenshot after removing `GU_CLIP_PLANES` shows the red stripes are gone, while actors and distant ship surfaces remain visibly broken. Source inspection found that the PSP build still enabled the inherited PICA GPU skinning format, which the PSP renderer interpreted as float vertices. PSP now uses the shared CPU deformation path; the latest PPSSPP log confirms 15 CPU-skinned meshes and zero GPU-skinned meshes in the opening ship. Opaque depth comparison now uses `GU_GREATER`, decals use `GU_GEQUAL`, and the world near plane is 5 units as in the inherited renderer. A strict PSP build and PPSSPP startup passed; the appearance after these actor/depth changes is awaiting visual confirmation. PPSSPP was closed after the run.

**State:** PSP EBOOT builds and links Session start/update, shared gameplay systems, synchronous cell loading, exterior streaming, and a GU world renderer. Native UI covers guard arrest decisions, death recovery/save selection/new-game restart and end-of-game continuation, plus name entry, race/head/hair selection, class quiz/result and class-list selection, birthsign and review, basic dialogue/topic/choice, Persuasion, Barter, Travel, spell buying and spellmaking, a magic menu for learned spells/powers/enchanted items, a top-down local map with interior fog-of-war/pan/zoom, the enchanter Enchanting service, Training, smith Repair and companion Share services, container transfer and pocket looting, inventory list with inherited All/Weapon/Apparel/Magic/Misc filters and item ordering, equip/consume, single-item and counted-stack drops, repair-tool use, alchemy brewing, filled-soul-gem self-enchant and recharge actions, L+D-pad quick-key assignment, character stats with summary/attribute/skill pages, a book/scroll reader with artwork, picture tags, pagination and skill-book progression, and journal entries with questline filters/search, linked-topic navigation, and a browsable topic index/detail reader from the pause menu, including manual Save As slot creation. The native Options screen persists gameplay/audio values and applies look speed, radial dead zone and inversion; a native global world-map view draws converted base/detail PTX1 assets, saved undiscovered-cell fog and known-place labels. The user’s PPSSPP capture confirms the converted Imperial Prison Ship and player meshes render, but the single-page build flickers and shows red striping, dark/missing textures and malformed distant geometry. The green reference triangle shown in an earlier diagnostic run has been removed. The CPU-side PPM capture reads stale/incorrect framebuffer contents and is not visual evidence. The latest EBOOT uses standard GU double buffering (`sceGuSwapBuffers`) and loaded the same cell/update loop in PPSSPP; visual stability and artifact changes from that build are not yet confirmed. Other screens still need implementation; all native screens need runtime verification. UI, save/load, audio and Session gameplay have L2 build evidence. Controller-driven gameplay, UI workflows, save/load and physical PSP behavior remain unverified.

PSP cell rendering now applies inherited world-time flipbook UV offsets and per-axis scrolling, including the local map path. Host checks cover loop timing, repeat wrapping, invalid values and very large finite times (`g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/psp_uv_animation.cpp -o /tmp/mwpsp-uv-animation`, then `/tmp/mwpsp-uv-animation`); PPSSPP and physical PSP validation of the UV animation path remain unverified.

The optional bootstrap capture is enabled with `MWPSP_CAPTURE_FRAME=1` and writes the display and alternate VRAM page as PPM. Those PPMs contain only the initial clear color and are not valid visual evidence. The user’s PPSSPP screenshot confirms that the converted ship and player meshes are visible, with flicker, red striping, dark/missing textures and malformed distant geometry in the single-page build. The temporary green diagnostic triangle has been removed. The frame loop now uses the SDK’s standard two-page setup and `sceGuSwapBuffers`; its visual stability and artifact changes remain pending review. Real PSP behavior is unverified.

When a converted cell starts successfully, the bootstrap records the post-Session newlib heap arena, used/free bytes, and largest successful allocation block. The largest-block probe now tests real malloc requests up to its fixed 128 MiB ceiling instead of incorrectly capping the search at `mallinfo().fordblks`; it can grow the C heap and perturb allocator state. The 2026-12-12 PPSSPP run recorded post-startup heap and linear-memory values; no physical PSP measurement has been collected. The current PSP build includes first-person view-model and VFX sprite passes and emits a 2,402,752-byte EBOOT.PBP (2026-12-12).

The PSP GU renderer now submits the inherited first-person actor meshes after world transparency. It positions the animated rig at the camera bone, uses the shared CPU deformation and bone transforms, preserves mesh visibility/fade and weapon visibility, uses the view-model texture table, and keeps only the shield-bone mesh for the inherited idle-torch case. This is cross-build evidence only; arm orientation, depth behavior, and appearance have not been checked in PPSSPP or on PSP. The renderer also evaluates driven first-person mesh tracks and bounded first-person particle sprays; these additions have compile/link evidence only.

The cell renderer draws spell/world VFX meshes and particle sprites, creature spray sprites, and resolves magic-effect PTEX overrides through the Session texture cache. Sprites share the bounded back-to-front transparent queue and a 400-quad frame cap; adjacent sorted quads with the same texture and blend mode are submitted together. The PSP build passes, emitting a 2,402,752-byte EBOOT.PBP. The host math helper check passed earlier; VFX pixels, sorting quality and GE cost remain runtime-unverified.

A fresh local PSP-profile conversion completed on 2026-12-12 (57 cells, 2,051 PTX1 textures, local audio and manifest). The current 2,402,304-byte host0 EBOOT was then launched from `/tmp/mwpsp-host0/` beside that package in PPSSPP 1.20.4. Its log confirms converted-world startup and the Imperial Prison Ship update loop; VFX appearance and render correctness remain unverified.

## Verified checkout

- Repository HEAD: `73354ee2882c9d628471d826a953aec022e958d1` (`main`, 2026-12-06); local baseline tag: `mw3ds-baseline-73354ee`.
- Git remotes: `origin` (`git@github.com:Kenzuka/MWPSP.git`) for MWPSP and `upstream` (`https://github.com/3ds-conspiracy/mw3ds.git`) for MW3DS.
- Upstream baseline verification: local `HEAD`/`origin/main` is `73354ee2882c9d628471d826a953aec022e958d1`; queried upstream main at `6058182206fd6a7fe5425c5aad57a7ac3e879f1b` and fetched that exact SHA without merging; `git merge-base` returned `73354ee2882c9d628471d826a953aec022e958d1`. The baseline tag pins that commit. No upstream changes were merged.
- Submodules: `morrowind-optimization-patch` at `fb6e075d952c5ff659d4583a1afbf60a0dc59533`; `project-atlas` at `68a838650fb177afb5e6a63c558dc4ae6bf29b56`.
- `Makefile` requires `DEVKITARM`, includes `3ds_rules`, defines `__3DS__`, uses ARMv6K options and links Citro2D, Citro3D and libctru.
- Runtime entry is `source/main.cpp` → `appMain()` in `source/engine.cpp`. The engine and broad runtime directly use 3DS graphics, input, filesystem, timing and memory APIs.
- Shared ESM, world-store, projectile and UI-theme headers now use portable fixed-width aliases from `source/components/misc/types.hpp`; PSP GCC syntax-check passed for that header set without 3DS includes.
- Local conversion is configured through `MW3DS_MORROWIND_DIR`; the ignored `.env` points to `/mnt/nvme_games/steamapps/common/Morrowind`. The path and its `Data Files/Morrowind.esm` were verified, and the converter resolves `Morrowind.bsa`. Compiling the asset-free engine does not require game data.
- Cell arena ownership was traced: `CellScope` routes temporary cell-load allocations into a coalescing cell arena, `CellScopeOff` keeps shared caches outside it, and cell/script arenas can supply overflow allocations. The lock and thread-ID needs now have a PSP compile path; heap integration and runtime behavior remain unverified.
- Added `source/platform/cellarena_sync.hpp` for cell-thread identity and `source/platform/mutex.hpp` for PSP lightweight mutexes while retaining 3DS implementations. The allocator and zfile reader use the mutex boundary, and portable log declarations remove their direct debug-header dependency. PSP GCC builds the allocator and file-reader objects; real lock lifecycle, heap behavior, and file access remain unverified.
- `make -f Makefile.psp PSP=1` builds the PSP gameplay archive and EBOOT with collision, ESM, zfile, scripting, world state, AI, mechanics, combat, magic, Session, actor/cell rendering, save metadata, PSP input, audio services and the native UI overlay. The active EBOOT calls `Session::start` and `Session::update`; PSP GCC compiles every `source/mwmechanics/*.cpp` and `source/mwscript/*.cpp` translation unit with warnings as errors. Runtime behavior remains unverified.
- PSP input snapshots map to shared `PlayerInput` actions. The Session update path drives shared movement, scripts, AI, combat, activation, streaming and quick-key actions. The native pause menu uses START, D-pad, Cross and Circle; save and load actions are connected to the Session save/list/restart paths, but none have runtime validation.
- PSP save replacement writes a completed temporary file first and now has a recoverable `.bak` swap path for filesystems that refuse overwrite rename. Session startup and save-list scans recover the backup when the primary file is missing. The host regression test passes for backup restoration and failed-replacement preservation; Memory Stick rename and power-loss behavior remain unverified.
- The interned string pool (`Atom`) is now part of the PSP archive and uses the existing platform mutex boundary instead of importing the 3DS `LightLock` API. It compiles for PSP, but its allocation behavior and lifetime have not yet been measured on hardware.
- The shared dialogue filter, manager, journal, keyword search and topic store now compile into the PSP gameplay archive. Dialogue spill/cache files use the platform cache path, elapsed-time measurements use the monotonic timer, and topic reloads request memory reclamation when the largest available block is too small. These modules compile only; PSP file creation, memory-pressure behavior and actual dialogue are not yet exercised.
- The converter now accepts `MW3DS_PROFILE=psp` for cell and particle textures, emits profile-specific `.ptx` names, uses the PTX1 encoder and cache, caps texture dimensions at 512, and includes the profile in the cell-cache key. It writes a versioned `MWPSP` manifest identifying MWC1 cell versions, PTX1 texture version and SND1 PCM; PSP loading validates the manifest before parsing game data. The profile writes global map/detail assets as PTX1, skips 3DS-only UI/art/movie assets and no longer requires `tex3ds` for world conversion. A full local opening-area conversion produced 57 MWC1 cells, 2,051 PTX1 textures and the manifest; all 108 opening-ship texture references resolve. The output stayed under `/tmp`; conversion does not prove PSP runtime compatibility.
- The shared cell loader and texture cache compile and link for PSP with a PTX1 reader, aligned CPU-side texture storage, cache writeback, format/length validation and deferred frees after GE synchronization. `World::load` invokes them for the configured starting cell; exterior loads use the synchronous PSP path. Deferred resource retirement runs at EBOOT shutdown but remains unmeasured on device.
- M0 source audit now traces PSP audio sample and music-block ownership, save-image/write/backup lifetimes, and cell geometry/texture/GE-buffer retirement in `PORTING_MATRIX.md`. This confirms source structure only; Memory Stick and GE/audio runtime behavior remain unverified.
- `source/psp/cell_renderer.cpp` provides a libGU renderer for ordinary cell batches, shared static placements, loaded actor meshes, swinging-door meshes and the converted sky domes. It converts packed/legacy vertices, applies the shared camera convention, binds PTX1 textures, handles basic alpha test, blending, culling and clamp state, and draws placements with transforms, baked colors and `maxDist` cutoff. It filters hidden/moved placements and actors, applies actor rigid-bone transforms, deforms skinned/morph meshes with the shared CPU path, honors actor mesh visibility/fade and weapon visibility, and uses the loaded cell's actor texture table. Door meshes use the current ref position, rotation, scale and shared World door angle. Linear GU fog uses cell/weather ranges and colors; visual parity with inherited rendering is unverified. Transparent cell batches, shared placements, actor meshes, and swinging doors now enter a 1,024-item bounded back-to-front queue keyed by view-space center; intersecting meshes may still have sorting artifacts and queue overflow fails the render; texture glow, animated particles, lights, dynamic sun/moon bodies, cloud scrolling and visual parity remain unverified. The player body is now rendered for the race preview using shared body meshes and textures; the preview has only cross-build evidence.
- The configured EBOOT initializes PSP audio and calls `Session::start(dataRoot, cellFile)`, loads the first-person view model when its converted skeleton exists, and calls the inherited `Session::update`. PSP input reaches shared movement, scripts, AI, combat, activation, streaming, weather/audio state and gameplay actions. The PSP draw path adds native resource bars, crosshair and pause/save/load menu overlays to the cell renderer. Character creation and most other screens remain unavailable, so the opening is not playable end-to-end. The shared console profile uses current free user memory and remains provisional. Converted-world startup and the Session update loop now have partial PPSSPP evidence; save-load restart, controller interaction and hardware behavior remain unverified.
- The inherited `zfile.cpp` now compiles for PSP and is included in the archive. Raw reads and whole-file `MWZ1` decompression use the PSP stdio/zlib path; it does not yet have the 3DS incremental cookie stream and can need a large contiguous buffer.
- `source/mwworld/scene.cpp` is included in the linked PSP World path. PSP cell loads are synchronous, and the room check uses PSPSDK's free-user-memory query plus largest-block/cell-arena checks. Exterior cell streaming follows the player; cross-cell door and paid-travel arrivals now call shared `Session::finishTravel` through the PSP update loop. Transition behavior and memory limits have not been run on target.
- Session-only cell-memory management lives in `source/mwbase/sessionmemory.cpp`. The PSP linker uses function/data sections and garbage collection while `source/psp/nid_keep.ld` retains import stub/NID pairs for PSPSDK's import fixup. The linked EBOOT now includes `Session::start` and `Session::update`, plus first-person resource load/free, actor equipment selection, compressed text helpers, shared player movement preparation and cell-boundary clamp. PSP drawing/UI remains outside the Session renderer path.
- The PSP target compiles and links the inherited NPC step/gravity and projectile collision/damage logic into the active Session update path. The current link map includes `Session::update`, VFX lifecycle, weather timing, ambient sound and projectile update symbols.
- PSP Session services include inherited interior map-fog reveal, visited-cell bookkeeping, queued script-menu transitions, rest handling, magic-effect flags, camera updates, cycling and quick-key use. L + D-pad dispatches quick keys from the active Session frame loop. Nearby-water ambience, region sounds, weather sounds and thunder timing now update through `Session::update`. Dynamic celestial layers and dynamic lighting report explicit unsupported-feature diagnostics; tracked spell/world VFX meshes and spell/world particle sprites now have PSP renderer paths. Creature spray sprites now share that path; magic-effect PTEX overrides are wired through the Session texture cache.
- `source/mwrender/animation.cpp` compiles for PSP using the shared cache-writeback and mutex contracts; its actor/skeleton data loader and CPU deformation path are linked into World loading/rendering. `source/mwrender/objectpaging.cpp` uses `platformCachePath` for distant-land caching, bounds grid and static-record ranges before allocation, and uses the PSP small-heap file-backed path without a full-memory fallback if cache preparation fails. Actor/door/distant rendering and runtime loading are unverified.
- Shared cell/world declarations use an opaque `TextureHandle` (an alias for `C3D_Tex` on 3DS) and `TextureCache` uses `PlatformMutex`. The PSP texture-resource implementation is in `source/platform/psp_texture.cpp`. This removes Citro3D resource definitions from the shared world header so the interpreter translation unit compiles for PSP.
- Dialogue `Word` no longer carries an unused `C2D_Text` member; its only declaration was removed after searching for all readers/writers. Widget input/list/grid/page state and save-list records live in device-header-free state headers. Shared session state uses `PlatformTexture`; the PSP texture loader and cell renderer consume its GE resource representation, while map/UI textures remain unported.
- World helper, state serialization, cell record/state, inventory, weather and global/local script translation units no longer import 3DS headers just for an unused heap symbol or unused graphics libraries. The MWC1 parser, PTX1 cache, World loader and synchronous cell lifecycle are linked into the EBOOT; broad gameplay and runtime behavior remain unverified.
- `/opt/pspdev/bin/psp-gcc` (GCC 15.2.0) and PSPSDK tools are available. `make -f Makefile.psp PSP=1` emits an ELF, map and EBOOT.PBP. The latest build links and calls both `Session::start` and `Session::update`; the current EBOOT also loaded a converted cell and ran the shared update loop in PPSSPP, with visible output and interaction still unverified.
- The bootstrap configures 480×272 GU framebuffer/depth buffers, reports free/largest heap, reports frame count with a monotonic timer, and exits on START in the renderer fallback or through the system exit callback. In a loaded game, START opens/closes the native pause menu. The bootstrap submits a synthetic indexed triangle with a generated 16×16 RGBA8888 checker texture through libGU/libGUM.
- `source/psp/input.c` samples held/pressed/released button masks and a normalized radial-dead-zoned nub vector. `source/psp/input_game.cpp` maps snapshots to shared `PlayerInput`; the Session frame loop consumes those actions for movement and gameplay. The native pause menu uses D-pad up/down, Cross to select, Circle to return and START to open/close; other UI navigation and focus remain unimplemented.
- `source/psp/log.c` writes bounded diagnostics to `ms0:/PSP/GAME/MWPSP/logs/boot.log`, rotates the prior run to `boot.previous.log`, synchronizes only per emitted diagnostic (startup and once-per-second status), and stops at 64 KiB or on write/sync failure. Logging reports unavailable storage visibly; hardware persistence is unverified.
- The bootstrap queries and displays firmware devkit version, CPU MHz, and bus MHz at startup; these are code paths only until run on a PSP.
- PPSSPP 1.20.4 offscreen ran the current asset-free EBOOT and synthetic GE fixture for at least eight seconds at 58–60 emulated frames/s (PSP 6.60; emulator reports 222/111 MHz). This is L3 bootstrap execution only; no converted game data or input was exercised, and emulator timing is not PSP performance evidence.
- PPSSPP reports 764 KiB total and 512 KiB largest through the system-memory APIs; bounded direct allocations from `PSP_MEMORY_PARTITION_USER` also max out at 512 KiB, with 1 MiB and larger requests returning `SCE_KERNEL_ERROR_MEMBLOCK_ALLOC_FAILED` (`0x800200d9`). `mallinfo()` reports a 17 KiB arena with 13 KiB used and 3 KiB free before Session starts. These pre-Session probe values do not explain the successful world load and are not a usable gameplay heap measurement. The linked PSPSDK `pspSdkTotalFreeUserMemSize` implementation stalls in PPSSPP; memory capacity and high-water marks remain unverified until allocation accounting is corrected and hardware is measured. A one-off `MEMSIZE=1` SFO build reported the same 512 KiB user-partition block and PPSSPP exited with status 139 after the synthetic fallback; the standard `MEMSIZE=2` package was restored. Large fixed heap requests also faulted and were reverted.
- The persisted PPSSPP boot log for the December 11 standard EBOOT confirms that run never attempted a converted cell: it looked for `ms0:/PSP/GAME/MWPSP/data/manifest.json`, reported the manifest absent, then ran the synthetic fixture. The local Memory Stick data directory has no PSP manifest and contains legacy `.pms`/`.pfc` cells rather than MWC1 `.cel` and PTX1 `.ptx` assets. The documented converter environment has since been restored under `/tmp`; the opening-area conversion produced a 551 MiB PSP package with 57 cells and 2,051 textures, and the host runtime manifest validator **PASS**ed against it. The generated package remains outside the normal `ms0:` tree, but was made available through PPSSPP `host0:/data` for a separate converted-world run.
- A separate `build/psp-host0/EBOOT.PBP` was cross-built with `MWPSP_DATA_ROOT=host0:/data`; `/tmp/mwpsp-host0/data` points to the converted package. A later offscreen PPSSPP launch using `host0:/data` created a complete EBOOT log and is counted as partial L3 runtime evidence. Flatpak reports an active PPSSPP instance, but this execution environment cannot attach to it (`flatpak enter` reports no such PID), and another `flatpak run` cannot allocate an instance ID. The standard `ms0:` EBOOT and saved PPSSPP Vulkan/model settings remain intact.
- The earlier temporary EBOOT copy from PPSSPP's virtual Memory Stick reached the startup probe and synthetic fallback, then PPSSPP exited with status 139. Passing the `ms0:` virtual path directly to its CLI is unsupported. The temporary copy was removed; the saved PPSSPP Vulkan/model settings were restored.
- The bootstrap SFO uses PSPSDK defaults for firmware 6.60 (`MEMSIZE=2`, expanded-memory request); physical loader/firmware behavior has not been confirmed.

## Port milestone

M0 remains incomplete because no reproducible inherited 3DS baseline build has been produced. The inherited build was probed with `make -n`; it stops at the Makefile prerequisite because `DEVKITARM` is unset, and `arm-none-eabi-gcc` is unavailable on `PATH`. The repository baseline itself is confirmed: `HEAD`/`origin/main` is `73354ee2882c9d628471d826a953aec022e958d1`, `upstream` is configured, and the local tag `mw3ds-baseline-73354ee` records the merge base with pinned upstream SHA `6058182206fd6a7fe5425c5aad57a7ac3e879f1b`. No upstream changes were merged.

M2 has an L2 cell-package loader/render integration path plus the PTX1 converter profile. A host test loads a synthetic MWC1 mesh and its sharded PTX1 texture through shared `cellLoad`, checks geometry, indices, texture data and collision, verifies shared-cache references and last-release accounting, rejects a malformed collision grid, and confirms caller cleanup releases the imported texture after rejection. The PSP PTX1 importer and host cell harness stub GU cache writeback, so GE sampling and hardware cache behavior remain unverified. PPSSPP has now loaded the converted Imperial Prison Ship cell and entered the shared game loop; visual correctness, controller actions, transitions and hardware cache behavior remain unverified.

Next: correct and measure the PSP application heap, verify controller input and visible cell rendering in PPSSPP, verify audible PCM/music behavior, then test opening-scene interactions and transitions. Use a fresh `BUILD` directory (or clean) after shared-header changes: a stale incremental object set produced an impossible inventory vector size, while a clean build loaded the same package and ran normally. No physical PSP run has occurred. The local map draws current-cell static geometry from above, uses saved interior fog-of-war, shows the player arrow, and supports D-pad panning and L/R zoom; outdoor local view is limited to the current cell and nearby doors; the global view uses converted PTX1 base/detail tiles, discovered place labels and saved explored-cell state, but is not runtime-verified. The native magic menu lists learned spells, racial/birthsign powers and usable enchanted items; Cross readies a selection, while L+D-pad assigns it to a quick key. The native race flow now selects race, sex, and inherited race/sex-specific head and hair body-part IDs before continuing. The journal filters entries by inherited questline prefixes, searches entry text/topic names from a PSP character keyboard, opens inline topic links, and shows a browsable Topics index with full topic logs; D-pad selection and L/R text scrolling are wired. The class quiz uses the inherited class scoring rule through a shared helper. The native dialogue overlay uses shared topics, dialogue choices and script callbacks, with L/R history scrolling; the native dialogue list exposes Persuasion, Barter, Travel, Spells, Spellmaking, Enchanting, Training and smith Repair when offered by the speaker; Training calls the shared ranking, pricing, skill progression, gold, and time rules, and Repair lists damaged weapons and armor and calls the shared price and repair transaction. The PSP Enchanting service supports enchanter purchases with shared item eligibility, known effects, effect-target choices, capacity/chance/price calculation and item creation rules. The inventory opens this same enchantment editor from a selected filled soul gem. Persuasion applies the shared chance, disposition, fight/flee and bribe rules. The book/scroll reader uses shared text substitutions and skill-book progression; it draws converted book/scroll artwork and picture tags, paginates two-page books, and supports page turns, take and close actions. Native inventory supports inherited All/Weapon/Apparel/Magic/Misc filters and item ordering, equip, consume, drop, stack counts, repair tools, alchemy, self-enchant, recharge and L+D-pad quick-key assignment; additional item actions may remain. The stats screen displays player resources, attributes, and all 27 skills with progress across pages. These native routes are compile-verified only. The pause menu includes magic, stats, local map, rest/wait, journal, save, save selection/loading and save-and-quit. Rest progression is shared with the desktop UI; PSP rest offers wait, rest and until-healed, cancellation, health/magicka/fatigue status, outdoor interruption and the native level-up attribute picker. These routes have only cross-build evidence. Save As allocates a fresh PSP slot while preserving the previous current slot if the new write fails; ordinary Save updates the selected slot; load reconstructs Session and tries the configured start cell if loading fails; all UI and persistence paths have only cross-build evidence. The converted Imperial Prison Ship startup completed in PPSSPP and the shared update loop logged repeated emulator frames at about 11 FPS with the audio mixer active; visible rendering and controller-driven gameplay remain unverified. Physical PSP evidence remains required before hardware readiness can be claimed.

Session integration progress: the EBOOT calls `Session::start` and `Session::update`, and now loads view-model assets when present. The update path connects shared movement, scripts, AI, combat, activation, streaming, effects state, audio state and quick-key actions. `source/psp/session_effects.cpp` carries bounded world/spell/ability/creature VFX state; tracked spell/world VFX meshes and spell/world particle sprites are drawn with animated tracks and blended sorting; sprite work is capped at 400 quads per frame and includes creature spray particles; magic-effect PTEX overrides use the Session texture cache. Native GU UI covers name/race/sex/head/hair selection with a shared-body face preview, class list/custom editing/questionnaire/result, birthsign and review; basic dialogue topics/choices and all inherited dialogue service rows, including companion Share; native Barter with staged deals/stack counts/haggling, spell buying, Spellmaking, a magic menu for learned spells/powers/enchanted items, enchanter Enchanting, Training and smith Repair; container and pocket item transfer using shared theft, ownership, weight-capacity, companion-share and corpse-disposal rules; inventory inherited filters and sort order, equip/unequip, potion/ingredient consume, single-item and counted-stack drops, L+D-pad quick-key assignment, player repair tools through shared Armorer repair rules, mortar-opened alchemy brewing, filled-soul-gem self-enchant/recharge; character stats summary/attributes/all skills with skill progress; top-down current-cell map with interior fog-of-war, panning and zoom plus global world-map PTX1 base/detail tiles, saved unexplored-cell shading and discovered place labels; book/scroll reading with converted artwork, picture tags, pagination, take/close and skill-book progression; journal quest entries with questline filters/search/inline topic links plus a browsable topic index/detail reader; and rest/wait with shared progression and the native level-up attribute picker; guard arrest pay/jail/resist, death save recovery/save selection/new chargen restart and release/end continuation. The pause menu provides magic, stats, local map, rest/wait, journal, options, save, Save As, save selection/loading and save-and-quit. All UI and persistence behavior is unverified at runtime. Dynamic sky and lights explicitly report unsupported rendering. The latest strict PSP cross-build completed on 2026-12-12 and emitted a 2,402,304-byte host0-configured EBOOT.PBP. The current PPSSPP log confirms converted-ship startup, initial scripts and repeated shared update-loop frames; rendering correctness and controller-driven gameplay remain unverified. The installed Flatpak CLI lacks `--root`, so the EBOOT was staged beside `data/` and launched on Wayland, with Vulkan falling back to GLES. Travel service selection and door/travel arrival use shared prices, time, follower handling and cell loading. These routes have cross-build evidence only; face appearance, transitions and frame cost have not been checked in PPSSPP or on hardware.

## Verification levels

- L0 source inspection: **PASS** for current source/build facts.
- L1 host checks: **PASS** for PSP manifest generation and runtime validation (`python3 tools/test/psp_asset_manifest.py`, host-compiled `tools/test/psp_asset_manifest.cpp` against both fixtures and the real converted package), synthetic world-map conversion (`python3 tools/test/psp_map_profile.py`), PTX1 pixel encoding (`python3 tools/test/psp_texture_profile.py`), PTX1 header validation (`g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/psp_texture_format.cpp -o /tmp/mwpsp-ptx1-format`, then `/tmp/mwpsp-ptx1-format`), actual PTX1 memory/file import (`g++ -DPSP -std=c++11 -Wall -Wextra -Werror -Itools/test/psp_texture/stub -Isource source/platform/psp_texture.cpp tools/test/psp_texture_import.cpp -o /tmp/mwpsp-ptx1-import && /tmp/mwpsp-ptx1-import`), MWC1 triangle-list validation (`g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/mwc1_format.cpp -o /tmp/mwpsp-mwc1-format && /tmp/mwpsp-mwc1-format`), synthetic MWC1 textured-triangle writer output (`python3 tools/test/psp_cell_profile.py`), and shared MWC1 `cellLoad` plus collision-reader valid/corrupt fixtures (`python3 tools/test/psp_cell_collision.py`: the host loader decodes a textured batch, indices, PTX1 dimensions/format/payload through the actual PSP importer and cache, confirms two cells share one allocation until the last release, verifies caller cleanup releases imported texture bytes when malformed collision data rejects the cell, and checks collision). The host harness stubs GU cache writeback; actual GE rendering and hardware cache behavior remain unverified. The `physim` executable for this run was built with system g++; the configured Zig runner could not be exercised because the `ziglang` Python module is absent. PSP save replacement/recovery also passes (`g++ -DPSP -std=c++11 -Wall -Wextra -Werror -I source tools/test/psp_save_replace.cpp source/mwstate/savemeta.cpp -o /tmp/mwpsp-save-replace && /tmp/mwpsp-save-replace`); Python syntax compilation passed for `asset_manifest.py`, `worldmap.py` and `level.py`; `tools/test/data_path_safety.cpp` rejects traversal in cell and texture paths. MWC1 and MWD1 distant-land parsing bound dimensions, file ranges and count-derived allocations; MWC1 rejects incomplete drawable triangle index lists and validates vertex indices, non-finite geometry and collision grids. These parsers still lack broader malformed-file host fixtures. PTX1 host fixtures verify RGB565/RGBA4444 byte order, stride, bounds, payload sizes, malformed headers, aligned memory/file payload copies, truncation and trailing-byte rejection. Game-data rendering and Memory Stick behavior remain unverified.
- L2 PSP cross-compile/package: **PASS**. `make -f Makefile.psp PSP=1 BUILD=build/psp-host0-current TARGET=build/psp-host0-current/mwpsp-bootstrap MWPSP_DATA_ROOT=host0:/data` completed with `-Wall -Wextra -Werror` on 2026-12-12 and emitted a 2,402,752-byte EBOOT.PBP, ELF and map. The shared `MWZ1` inflater now streams compressed files through a 16 KiB input buffer on PSP and 3DS; runtime memory savings remain unmeasured. The linked target calls `Session::start` and `Session::update`; native name/race/sex/head/hair preview/class-quiz/class-list/result/birthsign/review, basic dialogue topic/choice, Persuasion, Barter, Travel, spell buying and spellmaking, magic spell/power/enchanted-item selection and quick-key assignment, local top-down map rendering with interior fog/pan/zoom and global PTX1 map/detail rendering with saved discovery overlays, the enchanter Enchanting service, Training and smith Repair services, container transfer/pocket looting, filtered/sorted inventory list/equip/consume/drop/stack-count/repair-tools/alchemy/self-enchant/recharge/quick-key assignment, character stats summary/attributes/skills/skill progress, companion Share service, book/scroll reader with artwork/picture tags/pagination, journal entry/topic index/detail/filter/search/links, custom class editor, travel list and cell-arrival path, rest/wait and level-up paths, guard arrest/death recovery/end screens, pause menu, native gameplay/audio/look-control options, multi-slot Save As, save list, load restart and view-model setup compiled and linked.
- L3 PPSSPP: **PARTIAL** for visible converted-cell output and Session update. The user’s screenshot shows the Imperial Prison Ship and player geometry, but reports flicker; the image also has red vertical striping, dark/missing textures and malformed geometry in the distance. The latest double-buffered EBOOT loaded the manifest, 57 cells and game tables; entered the ship with 117 batches, 82,894 triangles, 3 actors, collision and no missing textures; ran startup scripts and continued the Session update loop for over 20 seconds at about 11 PPSSPP FPS. The renderer logged 117 cell draw submissions. That build’s visual stability has not been confirmed. CPU PPM capture is stale/incorrect and cannot be used to judge output. Controller input, UI, persistence, transitions and hardware performance remain unverified; emulator heap/FPS values do not establish PSP capacity or performance.
- L4/L5 PSP hardware: **NOT RUN**.
