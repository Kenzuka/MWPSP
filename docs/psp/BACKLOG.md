# PSP backlog (prioritised)

Derived from the current code and L3 evidence, not the stale PORTING_MATRIX. One item per commit/branch; keep
`docs/psp/STATUS.md` as the handoff and this file as the ordered work list. Status: **OPEN**, **PARTIAL**, **DONE**.

## P0 — correctness and visible defects

### P0-0 Real PSP-3000 report: low FPS with audio, white rendering — fixes in, hardware re-test pending
Clock 333/333/166, audio mixer soft-float `double`/23-voice scan/priority fixes, per-frame D-cache writeback and
always-on texture residency diagnostics are in (2026-12-15 handoff in STATUS.md). 2026-12-16: static-cache hit,
swizzled textures, minimap VRAM cache (one frame delay + no mid-map list split), texture budget 6144 KB (Seyda Neen
243/243 bound), sound cache 1024 KiB (voices + boat waves load), mixer/music thread priorities 0x14/0x18 above the
game thread. **Acceptance:** the staged EBOOT runs on a PSP-3000 at 333 MHz with audio no longer dominating the frame;
the boot log's `cell textures X/Y bound` / `deferred` / `missing` lines explain any remaining white rendering; the
profile build's per-second `draw` / `expand` split guides the next optimization.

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

### P2-0 Walking in a 2-cell exterior re-expands too much geometry every frame — OPEN
(Also: the HUD local-map cache renders only the current cell, so the neighbour's half of the minimap is dark near a
border; draw loaded cells in `pspRenderLocalMapRect`.)
`ext_m2_m9` (336 batches) needs 2,139 KB of 24-byte `GuVertex` expanded, more than the 2 MB frame arena: 130 batches
(598 KB) are over the 1.5 MB static-cache limit and re-expand per frame, and a loaded neighbour cell's batches are
never cached (`s_cachedCell` is one cell). PPSSPP walking frames: `expand` 25-28 ms in `ext_m2_m9`, 70-90 ms with
`ext_m2_m9` as the neighbour in `ext_m2_m10` (10-20 fps while walking; 60 fps standing). Options: pack cached
vertices to s16/12-16 bytes with a per-batch scale matrix (the town would fit the cache), or index the static cache
by (cell, batch) and let the neighbour use the unused part, or a smaller per-cell budget. **Acceptance:** walking in
Seyda Neen stays above 20 FPS PPSSPP with `expand` < 5 ms and no static-cache wipe; measure on PSP-3000 (L4/L5).

- **Minimap caching**: `drawPspHud` re-renders the whole cell into the 84x84 minimap every frame (a second full GE pass
  plus a mid-frame `pspFlushDrawList` sync). Render it into a small VRAM target when the player/cell/doors change and
  draw that texture each frame.
- **Actor/viewmodel vertex expansion**: 5.2 ms in PPSSPP (scalar float `makeVertex`); profile on hardware first.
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
