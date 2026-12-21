
## 2026-12-21 default-level content check
- Built/verified default 167-cell package (`out/world`): 3545 objects, 274 actors, all 632 scripts, 581 dialogue
  topics/7544 responses, 307 journals; Caius house + Arkngthand + Seyda Neen exterior load 0 missing/0 deferred in
  PPSSPP; tex.pak superset verified. Full-world `--world` (2538 cells/11927 objects/2675 NPCs) not converted and
  exceeds current heap without ESM/cell streaming; weather sky/lights/caustics/werewolf remain omissions.

## 2026-12-21 texture loading pack / audio fix merged
- DONE (L3 PPSSPP): music reader track-wrap starvation fixed (pumpMusic no longer gated on open fd; short synthetic
  tracks loop with underruns=0). DONE: optional `tex.pak` archive + converter tool + fallback + host test; removes 340
  per-texture `stat()` calls and per-texture PTX opens for cell loads. Pack-only PPSSPP package loaded both cells
  with 0 missing/0 deferred. Hardware L4 pending; staged EBOOT/tex.pak in /tmp/mwpsp-psp-import/.

## 2026-12-21 audio underrun fix
- DONE (L3 PPSSPP): music reader no longer gates `pumpMusic()` on an open fd; track-end pending blocks drain and the
  next playlist track opens. Verified with short synthetic tracks looping for 30 s at underruns=0. Hardware L4 pending.

## 2026-12-18 tutorial text pass
- DONE: PSP tutorial message substitutions updated to the new nub/L/R/D-pad/Cross/Circle/Square/START mapping; full
  opening/journal/bed/weapon/magic/captain/dagger messages replaced; "UP/DOWN SELECT" action hint fixed.
- Branch merged to main and pushed; next hardware test covers new controls + text; audio/transition/20fps open items.

## 2026-12-18 movement/badge pass
- CHANGED (pending hardware test): nub=look, L=forward, R=backward, D-pad=quick keys 1-4, Cross tap/hold =
  activate/attack, Circle tap/hold = cast/sneak, Select+D-pad assigns quick keys; host input test PASS.
- FIXED: START/SELECT badges now STA/SEL; scaled hint lines use icon badges; literal "O"/"X" hints and mixed-case
  prose false positives fixed; Options Controls lists the layout. Evidence `/tmp/options-controls3.png`.
- STILL OPEN: music track-wrap starvation/16k underruns, 14-20 s cell texture transitions, 20 fps borderline in town.
# PSP backlog (prioritised)

Derived from the current code and L3 evidence, not the stale PORTING_MATRIX. One item per commit/branch; keep
`docs/psp/STATUS.md` as the handoff and this file as the ordered work list. Status: **OPEN**, **PARTIAL**, **DONE**.

## P0 — correctness and visible defects

### P0-0 PSP-3000 hardware performance/audio — PARTIAL (2026-12-18)
Guard-band hardware run: Seyda Neen 11–15 FPS (CPU draw 27–36 ms, GE sync 20–41 ms; 511/511 static batches cached
1786 KiB, 261 KiB transient left; 243/243 town, 186/186 office, 108/108 ship textures bound). Resolved graphical
regressions (old entries removed for brevity): depth clear now `GU_FALSE`; near plane inherited 5; runtime texture
streaming disabled (fixed-residency); water depth bias 4; guard-band clipping/eye-relative transforms. Known visual
improvements confirmed by user hardware test (popping/missing geometry substantially improved). Still open:
- CPU submission/GE workload: preserve/review prior uncommitted fallback/distant/clip optimizations; measure with
  `EBOOT-profile.PBP` (`profile draw per frame`, guard triangles checked/clipped/culled, GE list flushes). Indexed
  16-bit draws and no mipmaps are architecture candidates; do not lower correctness/fog. **Acceptance:** new hardware
  profile log and a measured frame-time improvement in the town walk.
- Audio underruns start at first track end (220 s) and grow ~43/s: music reader stack 16→32 KiB and a thread-status
  restart/watchdog + bounded starvation log are in; hardware log must show loop/restart and underrun recovery.
- Transition latency `travel: Seyda Neen in 18181 ms` is dominated by per-file texture open/read (243 + 97 textures,
  ~10 s + ~4.5 s); texture archive/pack or bounded async preload needed (converter/profile contract).
- **Verification:** L1/L2 PASS; L3 PPSSPP; L4/L5 needs the staged EBOOT run and `boot.log`; SD untouched pending
  authorization.

### P0-0f Opening quest blocked: dialogue topic selection off by one — DONE (2026-12-18)
`pspDialogueRows()` puts services before topics, but topic selection used `rows[focus - serviceCount]` (offset applied
twice), so every NPC offering Persuasion dispatched the preceding row: selecting Morrowind answered Background, so
`duties` was never learned; selecting duties answered the wrong topic. Fixed to use `dlg.topics[focus - serviceCount]`
with bounds check and focus clamp for changing row lists; other dialogue focus uses audited. Verified in PPSSPP on the
converted office: Morrowind → learns duties; duties → journal `A1_1_FindSpymaster` 1, package + directions + 87 gold
(100→187), topics unlock; no scripts bypassed. L1/L2/L3 PASS.

### P0-0g Crash picking up the census-office platter — OPEN (crash log needed)
`misc_lw_platter` ref 34 at (191,-483,301), owned by "a shady smuggler"; user crashed attempting pickup on PSP-3000.
PPSSPP reproduced the full lifecycle without crash: `worldPick` ref 34; unwitnessed theft hidden/carried/bounty 0;
witnessed bounty 650 → guard greeting → confiscation/bounty 0; repeat activation no-op. Added 256 KiB default log cap,
bounded exception handler (registers, flush/close, screen dump) via local `ExceptionManagerForKernel` stub, stack
total/free logs, pickup/theft/hide/show/confiscate breadcrumbs and logFlush, plus hidden-degenerate clip skip. **Next:**
authorized install of staged diagnostic EBOOT, reproduce, return `logs/boot.log`/`boot.previous.log`; root cause not
claimed yet.

### P0-0c Exterior shadowed triangles / facets popping while walking; upside-down race preview face — DONE (2026-12-16, fourth pass)
The "shadowed triangle" was the baked vertex light: raw gamma-space bytes on the NIF's dark corners (0.1..0.9 vcol ×
ambient/sun) left near-black facets on the large low-poly wall/terrain triangles that slid/flickered as the camera
moved; the lift is now applied to all cells before the day/night tint (interiors unchanged, nights still darkened).
The race preview face (and all converted geometry) was V-mirrored: the converter flips V for PICA, the GE samples
V=0 at the top; all converted geometry is now flipped back at expansion, runtime sprites/sea untouched. Evidence in
STATUS.md (fourth pass). Physical PSP L4/L5 pending.

### P0-0a PPSSPP UI pass (2026-12-16) — DONE
Title plates, full-screen splash, name-entry panel/letters, single-screen race (Face/Hair counts, 2-column skill
bonuses, measured word wrap), class-create keyboard keys, review overlap, journal hint, enchanting/spellmaking
panels, quiz wrap, hint "SELECT"->"CHOOSE". Evidence in STATUS.md (screens + PPSSPP logs). Remaining: runtime check
of barter/persuade/travel/spells/training/repair/container/save-load screens (previously cross-build only).

### P0-0b Seyda Neen border: neighbouring cell cannot load under linear/heap pressure — DONE for loading (2026-12-16), performance follow-up P2-0
With 8-bit palettized textures (converter default, `palettize.py` for old packages) and PSP skeleton key
simplification, `ext_m2_m10` loads beside `ext_m2_m9` with 0 missing / 0 deferred and ~1 MB heap free: `cell:
ext_m2_m10.cel: 177 batches … textures 1210 KB (0 missing, 0 deferred)`, `cellmem: Seyda Neen entered, 1008-1072 KB
linear free`. Verified in PPSSPP; physical PSP remains untested.

### P0-1 Music never opened by the reader thread — DONE (2026-12-14)
`source/mwsound/soundmanager_psp.cpp`. A fresh PSP thread has no working directory; PPSSPP refuses every path there
(`SCE_KERNEL_ERROR_NOCWD`), so `fopen`/`sceIoOpen` failed for all tracks (`audio: missing music`). The game thread now
opens and validates the SND1 header/size and hands the descriptor to the reader (`requestMusicOpen` /
`serviceMusicOpen`), which reads with `sceIoRead`. Evidence: `audio: music … 22050 Hz, … samples`, `underruns=0`.
**Follow-up:** verify playlist advance/loop and title music, and real Memory Stick reads (L4).

### P0-2 Dialogue window chrome — DONE (2026-12-14)
`drawPspDialogue` now follows `openmw_dialogue_window.layout`: framed `MW_Window`, the left history page (`MW_Box` +
`MW_BookPage`) with the original `MW_VScroll` track/thumb, the right column's disposition bar (`N/100`), the topic list
(clipped, focus kept in view) and the `sGoodbye` button, with word-wrapped page text. Evidence: `/tmp/mwpsp-dialogue.png`
(`force-dialogue: … ref 0`, `screen 1 … dialogue 1`). Remaining refinements: the history page's parchment art, the
journal font (Century Gothic) and the inline persuasion/barter rows of the original window.

### P0-3 Werewolf view and hand-to-hand icon
3DS: `Session::drawWerewolfView` (`source/mwgui/hud.cpp`), `werewolf_hand` (`art/hud`). PSP has neither, and the PSP
converter does not emit `werewolf_overlay`/`werewolf_hand` (`tools/convert/artassets.py`, PSP branch skips 3DS art).
**Acceptance:** overlay drawn in first person while `stats.werewolf`, claw icon in the hand box, both from converted art,
and memory reported; falls back explicitly if the art is absent.

### P0-4 Save/load window and save pictures
`drawPspSaveList`/save code in `source/psp/cell_runtime.cpp`; reference `openmw_savegamedialog.layout`.
**Acceptance:** original dialog frame/rows, save time/level/location, scrollbar, confirmation, and no regression in the
`.tmp`/`.bak` replacement path.

### P0-5 Outdoor fog of war — NOT A GAP (reviewed 2026-12-14)
The reference (`source/mwgui/mapwindow.cpp`) draws the 32×32 fog grid for **interiors only**; outdoors it relies on the
saved per-cell discovery set, which the PSP already dims on the world map. Keep the per-cell dimming; no fog texture.

### P0-6 Weather precipitation
Only weather fog/colour/sounds are ported; the 3DS `source/mwrender/sky.cpp` draws rain/snow/ash/blizzard/dust and
lightning. **Acceptance:** precipitation quads with the same density/wind rules, within the sprite budget, and a
verified clear/rainy/ashstorm capture.

### P0-7 Dynamic sky and dynamic lights
`Session::updateSky`/`updateLights` are explicit stubs (`source/psp/session_platform_services.cpp`): no sun/moon/stars/
clouds, no carried lights or per-actor light tints. **Acceptance:** sky layers and light terms match the 3DS reference,
or a documented, tracked visual limitation with a feature flag (never a silent stub).

### P0-8 Enchantment caustics
`source/mwstate/statemanagerimp.cpp` logs “enchantment caustics are unavailable”. **Acceptance:** the caustic frames
animate on enchanted armour/clothing as on the 3DS, or an explicit, documented omission.

## P1 — GUI fidelity (port's layouts still used)

| Item | Where | Done when |
|---|---|---|
| Inventory tabs/equipment/weight/gold | `drawPspInventory` | original window chrome + icons, filters preserved |
| Journal book skin + Century Gothic | `drawPspJournal` | original journal art/font, quest filters unchanged |
| Dialogue page parchment + journal font | `drawPspDialogue` | `MW_BookPage` page art and Century Gothic history text |
| Map window chrome | `drawPspMap`/`drawPspWorldMap` | original frame/compass/scroll, local/world parity |
| Book/scroll buttons + `bookart/` pictures | `drawPspBook` | take/close/next/prev art and picture tags drawn |
| Services windows | barter/container/travel/training/repair/spellmaking/enchanting/recharge/persuasion/spell buying | original frames/headers/rows/scrollbars |
| Rest/wait, level-up, arrest, death, end | `drawPspRest` etc. | original dialog metrics |
| Options: full pages + key rebinding | `drawPspOptions` | controls/display/audio pages, rebinding, menu transparency |
| Controls/display/console screens | `pspScreenImplemented` | implemented (console may stay explicitly unavailable) |
| Message boxes/confirmations | `drawPspMessage` | original `HUD_Box` fill/wrap/button row |
| Widgets | UI | scrollbar, slider, checkbox/dots, spinners, `_pressed`, cursors, `menu_map_*` |
| Fonts | UI | Century Gothic big and Daedric routing |
| Tooltips + quick-keys menu | UI | effect/skill tooltips; quick-keys screen |
| Title/credits movies | `Session::playMovie` | Bink frames + sound converted for PSP, or explicitly unavailable |

## P2 — memory, streaming, converter

### P2-0 Walking in a 2-cell exterior re-expands too much geometry every frame — DONE in PPSSPP (2026-12-17); L4/L5 pending
`ext_m2_m9` (336 batches) needed 2,139 KB of 24-byte `GuVertex`, more than the 2 MB frame arena, and only one cell was
cached; every frame expanded 70-900k vertices (PPSSPP `expand` 25-98 ms, 9-20 fps walking, 60 fps standing).
Now (`source/psp/cell_renderer.cpp`, `source/mwrender/animation.cpp`):
- **Compact multi-cell static cache**: the current cell and up to 3 loaded exterior neighbours are cached as 12-byte
  GE vertices: s16 positions quantised over a per-cell box (drawn with the box transform in `GU_MODEL`), RGBA4444
  colour, and nonnegative 16-bit texture coordinates baked from each batch's UV range with an integer repeat shift
  and a per-batch affine `sceGuTexScale`/`sceGuTexOffset` (12-byte GE stride verified: `GU_TEXTURE_16BIT |
  GU_COLOR_4444 | GU_VERTEX_16BIT`). 501 of 501 static batches in the two Seyda Neen cells = **1,643 KB**, leaving
  404 KB of the frame arena for transient draws (limit `kFrameGeometryBytes - 128 KB`). Blended cached batches draw
  through the transparent queue using the cache matrix; `sceGuUpdateMatrix` is pushed once at frame start and all
  draws use `sceGuDrawArray` with explicit `sceGuSetMatrix`.
- **Direct actor libraries**: PSP actor-library meshes are converted once at load to the GE's 24-byte layout
  (`u,v,colour,x,y,z`, V already flipped, interior floor + c^(1/2) lift + placement tint baked; `source/platform/
  psp_light.hpp` shares the light LUT), and draw directly with a per-mesh `GU_MODEL` transform; skinned/morph CPU
  deformation writes positions at the new offset. Blended/fading library meshes queue for sorting and expand through
  a fallback; first/third-person `fp` pieces (race preview, view model, human PlayerBody) keep the inherited layout.
- **Minimap across cell borders**: `pspRenderLocalMapRect` now draws every loaded exterior cell (neighbour first,
  current cell last), so the cached HUD minimap is no longer dark on the neighbour's half near a border.
**Measured in PPSSPP 1.20.4 (57-cell `/tmp/mwpsp-psp128`, 333 MHz profile):** Seyda Neen walk route `goto
-11600 -69500`: **56-60 frames/s**, `profile draw per frame` cell 0.1-0.9 ms, shared 1.0-1.9 ms, actors 0.0-1.4 ms,
`expand` **1.9-2.1 ms/frame**, **0 flushes**, 1 cache build on the cell transition; office interior 60 fps, expand
0.87 ms. Static cache rebuild on a cell change builds 1,643 KB once; screenshots visually match the float-cache build
(`/tmp/ui-remap.png`, `/tmp/ui-remap-walk.png`, `/tmp/ui-office-new.png`, `/tmp/ui-race-new.png`). Physical PSP-3000 L4/L5 remains NOT RUN; hardware timing/VRAM/cache behaviour is unverified.

- **Minimap caching**: `drawPspHud` re-renders the whole cell into the 84x84 minimap every frame (a second full GE pass
  plus a mid-frame `pspFlushDrawList` sync). Render it into a small VRAM target when the player/cell/doors change and
  draw that texture each frame.
- **Viewmodel/PlayerBody fp-piece vertex expansion**: library actors now draw directly (P2-0); first-person hands/
  weapons and human PlayerBody pieces still expand through float `makeVertex` (~small when the view model is shown
  only; measure weapon-ready/subsequent passes on hardware).
- **Sound cache limit**: `sound_fx_envrn_boat_waves.snd` (625 KB) refused (`audio: cache limit prevents loading`).
- **Object budget**: `world: 262 objects in memory over the budget of 196` on the ship.

- **Far texture deferral** (>400 units): decide the budget policy or stream earlier (measured memory first).
- **Terrain texture-layer edges**: converter representation; soften on the conversion side, not in the renderer.
- **Exterior neighbour inflate failure**: `zfile: inflate failed (-4)` (`Z_MEM_ERROR`) when a door/arrival streams a
  neighbour; reproduce, measure the scratch need and either reserve it or fail with a clear re-try.
- **Async cell streaming**: PSP loads synchronously under the splash; a bounded worker with explicit ownership if the
  measured load time justifies it.
- **Sprite ring**: 400 quads/frame cap; measure a heavy spell scene before changing it.

## P3 — verification

- M5 behavioural validation (combat/magic/AI/quests/main quest) with the inherited case semantics.
- PSP gameplay test adapter (PPSSPP) that reuses `tools/test/cases/` assertions without weakening them.
- CI job for the PSP cross-build + asset-free checks (no game data).
- Physical PSP L4/L5: boot, GE/VRAM, Memory Stick saves, audio, suspend/resume, 30-minute soak. **BLOCKED** (no hardware).
- Reproducible 3DS baseline build (DEVKITARM absent here).

## 2026-12-18 update (performance/race-preview pass)
- DONE (PPSSPP verified, hardware pending): PSP adaptive fog/view distance now runs (`adaptView`, three tiers for PSP);
  static batch `maxDist`, terrain-layer 4000 cutoff, actor detail mesh skip, apparent-size cull; per-frame `linearRetire`
  stops race-preview piece/texture linear-memory accumulation; race preview loads head/shoulders slots only (6-8 meshes
  instead of 27); minimap readback uses uncached EDRAM; release logs `state:` and minimap recenters.
- OPEN: hardware-verify the remaining walking crash (next run's `state:`/`hud: minimap recenter` logs), and measure
  hardware FPS/race-change/transition/audio after this build. Remaining perf levers if 20 fps is unmet: batch/UV-transform
  merging, actor mesh draw merging, cell geometry LOD, texture-archive transition reads (18 s travel), music reader
  track-wrap starvation (underruns after first track still present in the 2026-12-18 log despite 32 KiB stack).

## 2026-12-18 late update (from 12:57 hardware log)
- DONE (PPSSPP + hardware log): no walking crash on 3b0feb9; exterior 19-29 fps; race preview 6 pieces; minimap
  uncached readback fine; save/load and office transitions exercised.
- FIXED in next build: view Auto fog ping-pong (PSP hysteresis + backoff); inventory 4 fps page-cache thrash replaced by
  32x32 tile cache (48 tiles/96 KB). Pending hardware verification.
- STILL OPEN: music track-wrap starvation (16,123 underruns after first track; fd=-1 pending=8512 state=0, 32 KiB stack
  not the cause); 14-20 s cell transition texture reads; long frame spikes; 20 fps target borderline in loaded town.
