# PSP backlog (prioritised)

Derived from current source and L3 evidence. One item per commit/branch; keep [STATUS.md](STATUS.md) as the short
handoff and this file as the ordered open work list. Status values: **OPEN**, **PARTIAL**, **DONE**.
Completed work is recorded in git history, not duplicated here.

## P0 — correctness, content and visible features

### P0-A Full Morrowind content: cells, objects, NPCs, dialogue, quests — OPEN
Current default package (`out/world`) covers 167 cells (63 interiors, 104 exteriors), 3,545 objects, 274 actors,
632 scripts, 581 dialogue topics / 7,544 responses, 307 journal entries. Full base game requires **2,538 cells,
11,927 objects, 2,675 NPCs, 2,358 dialogue topics / 23,693 responses**, including all quests/interiors outside the
default level.
- **Blocker:** default package already uses ~16 MiB of the ~18 MiB PSP user heap after an exterior load; plain
  `--world` does not fit.
- **Work:** add bounded ESM/cell object+actor streaming and shared-world persistence so all cells/objects can load on
  demand; extend converter/cell scope to the full island; validate every cell and main-quest chain. Preserve save state
  and object identity. No asset data in git.
- **Acceptance:** full-game package loads/travels without OOM; all main quest chapters and representative side quests
  are traversable; object/NPC/dialogue/journal counts reconcile against ESM; audit clean on every cell.

### P0-C Dynamic lights — PARTIAL
Implemented on PSP for world/cell geometry: equipped light contribution (per-vertex OpenMW falloff, radius/colour ×0.8)
and Night Eye (`0.7 × min(1, effectTotal(43)/100)`) baked into expanded/cached vertex colours. Carried light relights
only cached batches/vertices inside the current/previous sphere and refreshes on ≥8-unit movement (57–58 fps PPSSPP
with a 128-radius lantern). World library actor meshes also relight dynamically at 15 Hz from their stored GE-layout
base colours (RGB565, ~84 KB for Seyda Neen's 42,078 verts): `Session::updateLights` collects nearby lamps/other torches into `Actor::lampNow`
and the renderer applies day/night actor tint, ambient/Night Eye, `heldLight`, owner lamps and carried light; updates
are skipped when tint/ambient/carried state is unchanged, far actors skip per-vertex carried-light transforms, and
only visible-state changes write back. PPSSPP night lantern: `light: actors relit 343 meshes, 42078 verts`, 464 KB
linear free, 60 fps steady / 57–58 walking, draw actors 0.01 ms after initial relight. Night Eye forced via
`mwpsp-force-nighteye.txt` (real active effect, magnitude 100, midnight Clear): `force-nighteye magnitude 100`,
`light: Night Eye ambient add 0.70`, `light: actors relit 312 meshes, 39174 verts`, 480 KB free, 60 fps
(`/tmp/nighteye.png`). Cached door batches relight in world space through their composed door transform (a coarse
placement sphere test per door first), verified in the Census office walking with the lantern:
`light: relit 1/2/4 cached door batches` near the door, 60 fps. Per-frame expanded piece meshes (race-preview/player
body and `npcDress` dressed actors) and the first-person `ViewModel` now receive `dynamicActorTint` through the
tinted `drawBatch`/`drawOrDefer` path; race preview relit 56 piece meshes (`light: piece meshes tinted 56`) at 60 fps,
first-person night lantern tinted 32 viewmodel meshes (`light: piece meshes tinted 32`, 496 KB linear free with RGB565 actor bases, 60 fps
steady / 57–58 walking), and `npcDress` frees library `baseColors` with its old meshes. Remaining: the 3DS per-pixel
torch path (OpenMW per-vertex falloff is used on PSP) and hardware cost measurement.
- **Acceptance:** torch/equipped light visibly lights nearby world, actors and doors; Night Eye brightens world and
  actors consistently; PPSSPP capture/logs + profile cost; no release-only hooks.

### P0-E Werewolf view and hand-to-hand icon — DONE
PSP draws the converted `werewolf_overlay` fur edges full-screen in first person (under the HUD/blind fader), the
`werewolf_hand` claw in the weapon box when unarmed, and widens the world FOV to `firstPerson.werewolfFov` (the shared
ViewModel already switches to the converted Bloodmoon werewolf first-person skeleton/skin when present); converter
already gates these HUD assets on `bloodmoon()`. Missing art skips explicitly (`hud: werewolf_overlay art unavailable` /
`hud: werewolf_hand art unavailable`). PPSSPP with real converter-generated Bloodmoon art (`MW3DS_BLOODMOON=1`):
`hud: werewolf_overlay 256x256 loaded`, `hud: werewolf_hand 32x32 loaded`, wider FOV + fur/claw visible, 384 KB linear
free, 56–60 fps (`/tmp/werewolf-view.png`); without art, forced werewolf logged both unavailable messages and ran 60 fps.
Full Bloodmoon package conversion (first-person werewolf piece/skeleton) was not exercised in this package.

### P0-G Pickup/platter hardware crash diagnostics — PARTIAL / hardware dependent
Hardware report: crash picking up Census Office platter. PPSSPP reproduced full pickup/theft/confiscation lifecycle
with no crash. 256 KiB default log cap, breadcrumb flushes (`pickup:`, `theft:`, `hide:`, `show:`, `confiscate:`),
stack logs and per-second `state:` lines are in place. Custom exception import was rejected by firmware and removed.
- **Next:** user must run current EBOOT on PSP-3000 and return `logs/boot.log` + `boot.previous.log` if it recurs.

## P1 — GUI fidelity (remaining original-layout work)

Current native screens exist and are reachable, but several still use port layout/procedural styling. Reference:
[research/M4_UI_GAP.md](research/M4_UI_GAP.md) and [research/M4_UI_REFERENCE.md](research/M4_UI_REFERENCE.md).

| Item | Where | Remaining work |
|---|---|---|
| Inventory | `drawPspInventory` | Original thick frame, five-tab row, gold + encumbrance load header, selected-item WT/VAL and original 8-column icon grid with equipped/magic cell backgrounds now used (L/R tabs, D-pad grid navigation, selection outline, stack counts); equipment-doll/icon styling remain; keep filters/actions. |
| Journal | `drawPspJournal` | Original thick frame and Century Gothic body text now used; book skin/Daedric where appropriate remains; preserve filters/search/links. |
| Dialogue | `drawPspDialogue` | Parchment history page art and persuasion/barter inline rows; Century Gothic history text is now routed; topic/service semantics stay. |
| Map | `drawPspMap`/`drawPspWorldMap` | Original thick frame and original `menu_compass_large` player arrow marker now used (fallback triangle if missing); compass/scroll-zoom chrome and converted map marker icons remain; keep panning/discovery/fog. |
| Book/scroll | `drawPspBook` | Original art, inline pictures and Take(lit)/Close/Prev/Next button art done; `_pressed` states (no touch) and continuous scroll remain. |
| Services | barter/container/travel/training/repair/spellmaking/enchanting/recharge/persuasion/spell-buying | Shared transactions/rules stay; barter/persuade/spellshop/training/repair/container/alchemy/recharge/inventory/journal/travel/spellmaking/enchanting now use original thick frame; headers/rows/scrollbars still port styling. |
| Rest/wait, level-up, arrest, death, end | `drawPspRest` etc. | Rest/wait, arrest, death and end now use the original thick border frame (arrest text also shortened to fit inside the frame without button-word substitution); level-up metrics/frames and shared dialog metrics remain port styling. |
| Options | `drawPspOptions` | Numeric options now draw sliders and booleans draw checkboxes; full original pages, key rebinding and menu transparency remain; keep settings persistence. |
| Message/confirm boxes | `drawPspMessage` | Adaptive 3DS-derived layout done: left-aligned word wrap, bottom full-width original-frame buttons when text fits, right-hand button column + proportional scrollbar for long text; confirm boxes use thick frame. Original HUD_Box fill details remain minor styling. |
| Widgets/fonts | UI | Scrollbars, sliders, checkboxes/dots, spinners, `_pressed`, cursors, map markers; Century Gothic big/Daedric routing. |
| Tooltips/quick keys | UI | Four HUD quick-key slots left of the minimap now show direction letters and assigned item icons/spell initials (assignment stays SELECT+D-pad); effect/skill tooltips and a dedicated quick-key overview screen remain. |
| Movies/credits | `Session::playMovie` | Converted/decoded Bink frames + sound or explicit unavailable message; title menu video loop and credits. |

## P2 — memory, streaming, rendering performance and converter

### P2-A Async cell streaming and transition latency — OPEN
PSP cell loads are synchronous under the splash; default package transitions still read many files and first-visit
cell geometry/actors load synchronously. Implement a bounded worker/preload path only after measuring current
`tex.pak` times on target; preserve cancellability, ownership and main-thread GE safety.
- **Acceptance:** transition latency measured before/after; no unbounded queue or memory growth; A→B→A reclamation.

### P2-B Object/shared-placement budget — OPEN
`world: N objects in memory over the budget of 196` appears on exterior cells; expand/stream persistent object state
with the full-world content work instead of silently truncating scripts/quests/NPCs.
- **Acceptance:** no silent object drop; budget/eviction policy explicit and tested.

### P2-C Far texture deferral and terrain texture-layer edges — OPEN
Textures beyond ~400 units can remain deferred until approached (with fixed-residency policy) and converter terrain
texture-layer seams still show on some cells. Decide documented budget/streaming behavior; improve conversion edge
blending without modifying users' original data.
- **Acceptance:** visual audit on representative exterior cells; deferrals logged and bounded.

### P2-D Compressed cell inflate failure — OPEN
`zfile: inflate failed (-4)` (`Z_MEM_ERROR`) seen on exterior neighbor streaming (`ext_m2_m10`). Reproduce, measure
scratch requirement, reserve/retry clearly instead of silently skipping a neighbor.
- **Acceptance:** repeated exterior transition logs no inflate failure; malformed input still reports explicit error.

### P2-F Weather art lazy-load hitch and Bloodmoon snow/blizzard — PARTIAL
Weather particle art loads lazily on first precipitation to leave heap room for the weather ambient loop sounds (base
package: rain sheet 65 KB, rain/splash 68 KB total; ash/blight cloud 33 KB). The first rain frame cost ~40 ms in
PPSSPP (host/emulator read); hardware hitch and whether `rainExtras`/far sheet/splash should use a memory threshold
when linear free is tiny are unmeasured. Bloodmoon snow/blizzard are now verified with real converter art
(`MW3DS_BLOODMOON=1`): forced Snow logged `weather: precipitation Snow ...` + `weather: snow_flake texture loaded`
(496 KB free, 57–60 fps, `/tmp/weather-snow.png`); forced Blizzard logged snow_flake + `blizzard_cloud texture loaded`
(480 KB free, 57–60 fps, `/tmp/weather-blizzard.png`). `tools/test/psp_weather_art.py` now also covers synthetic
Bloodmoon snow_flake/blizzard_cloud output. Preserve explicit missing-art log/skip behavior.
- **Acceptance:** measure first-rain latency on target; preload/cache strategy keeps reserve >= 64 KB with all
  precipitation layers; rain/thunder/ash/blight clear-run + snow/blizzard (Bloodmoon) screenshots/audit. (Snow/blizzard
  and host converter test now PASS; hardware first-frame latency/reserve measurement remains.)

### P2-G Default package heap headroom — PARTIAL
Streaming long ambient loops freed ~822 KB: default `out/world` now reports ~864 KB linear free after two cells on
`ext_m2_m9` clear (`sounds 44 KB`; ~752–800 KB with dynamic sky textures), the original `ui/menu.ptx` atlas loads,
save/load/weather work, and open-menu theme-copy crash is gone. Still short of a comfortable hardware reserve and far
short of full-world ESM/NPC streaming (~6 MB game tables + cells/textures).
- **Work:** reclaim/stream enough resident data (cell/object caches, distant stats, adaptive load policies) for a safe
  reserve on physical PSP; do not silently drop gameplay/quest state. Weather art lazy-load first-frame hitch and
  dynamic sky/caustics still need headroom budgeting.
- **Acceptance:** repeatable two-cell town route with reserve >= the agreed hardware budget; save/load, weather,
  menu/UI and repeated A→B→A transitions have zero allocation failures; measured on real hardware.

### P2-E PSP renderer/audio architecture follow-ups — OPEN
Remaining measured levers: 16-bit indexed draws/vertex format choices if profiling justifies; mipmaps if memory/cost
permit; alpha-batch sorting beyond center sort (per-triangle or depth partitioning); actor mesh draw merging; cell
geometry LOD; viewmodel/PlayerBody fp-piece expansion on hardware; sprite ring budget (currently 400 quads/frame) for
heavy spell scenes; sound cache pressure only if measured; hardware GPU/VRAM/cache-coherency validation.

### P2-H Dropped items / projectiles residual — PARTIAL
Base dropped-item and arrow/bolt/thrown-item fp-piece drawing is implemented and verified in PPSSPP
(`force-worlditem`). Spell bolts with no model now draw a bounded untextured additive glow fallback with a short fading
trail (`projectile: additive glow fallback`), PPSSPP forced run logged it and stayed 57–60 fps; modelled bolts also get
the trail. Remaining: projectile particle sprays shed along flight, fp piece `track`/billboard animation for bolts, and
preloading frequently used item pieces to avoid first-draw read hitch.

## P3 — verification and release

- Extend PPSSPP behavioral runner over inherited `tools/test/cases/` semantics (combat, magic, AI, dialogue,
  persuasion/barter/services, crime/theft, escort, pathfinding, quest chains); do not weaken assertions.
- Add/complete main-quest and Faction quest scenario coverage using local converted data; record findings in
  `docs/psp/`.
- CI: reproducible pinned PSPDEV cross-build + host tests + asset-free audit; public CI never uses game data.
- Physical PSP-2000/3000 L4/L5 (deferred until hardware): boot/model/firmware/clock/memory, buttons/nub, audio output,
  Memory Stick saves, suspend/resume, GE/VRAM, repeated transitions, 30-minute soak and frame pacing.
