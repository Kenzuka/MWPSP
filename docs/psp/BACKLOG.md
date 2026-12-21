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

### P0-C Dynamic sky and dynamic lights — OPEN (stubs)
`Session::updateSky`/`updateLights` in `source/psp/session_platform_services.cpp` are explicit stubs. Current PSP draws
converted static sky cells only; no moving sun/moon/stars/clouds, no carried lights or per-actor dynamic light tints.
- **Art:** `out/world/tex/` already contains `tx_sun_05`, `tx_sun_flash_grey_05`, `tx_masser_*`, `tx_secunda_*`,
  `tx_mooncircle_*`, `tx_stars*`, weather cloud textures (`tx_sky_*`, `tx_ash_cloud`, `tx_blight_cloud`).
- **Work:** reuse the math in 3DS `sky.cpp` (sun arc, moon phases/paths, star fade, cloud blending, `weatherColour`,
  `stormDirection`) and render through PSP GU with appropriate blend/additive/depth state; implement dynamic carried
  light attenuation/tints without changing shared gameplay rules; update sky bodies when weather/time changes.
- **Acceptance:** PPSSPP captures at sunrise/day/sunset/night + weather transition match reference layout/colour
  ordering; carried torch/light changes nearby geometry tint/blending; profile cost measured; feature flag/log if any
  source art is missing.

### P0-D Enchantment caustics — OPEN
`source/mwstate/statemanagerimp.cpp` logs that enchantment caustics are unavailable on PSP. Converted caustic frames
exist in art; animate/apply on enchanted equipped items as in 3DS, or keep an explicit documented flag if unsupported.
- **Acceptance:** equipped enchanted item shows animated caustic shimmer in PPSSPP; texture frames cached/freed with
  item; no release-only debug hooks.

### P0-E Werewolf view and hand-to-hand icon — OPEN
3DS has `Session::drawWerewolfView` (`source/mwgui/hud.cpp`) and `werewolf_hand` art. PSP has neither; PSP converter
does not emit `werewolf_overlay` / `werewolf_hand`.
- **Work:** convert Bloodmoon art only when the relevant profile/content is requested; draw first-person overlay/claw
  from converted art when `stats.werewolf`; explicit fallback if art absent.
- **Acceptance:** werewolf state screenshot in PPSSPP and fallback log without art; no regression for non-werewolf.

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
| Inventory | `drawPspInventory` | Original tabs/grid/equipment/weight/gold layout, icon styling; keep filters/actions. |
| Journal | `drawPspJournal` | Original book skin/frame and Century Gothic/Daedric font routing; preserve filters/search/links. |
| Dialogue | `drawPspDialogue` | Parchment history page art, original fonts, persuasion/barter inline rows; topic/service semantics stay. |
| Map | `drawPspMap`/`drawPspWorldMap` | Original window frame, compass/markers, scroll/zoom chrome; keep panning/discovery/fog. |
| Book/scroll | `drawPspBook` | Original art/buttons/picture tags/close-next-prev states. |
| Services | barter/container/travel/training/repair/spellmaking/enchanting/recharge/persuasion/spell-buying | Original frames/headers/rows/scrollbars; keep shared transactions and rules. |
| Rest/wait, level-up, arrest, death, end | `drawPspRest` etc. | Original dialog metrics/frames. |
| Options | `drawPspOptions` | Full original pages, key rebinding, menu transparency; keep current settings persistence. |
| Message/confirm boxes | `drawPspMessage` | Original `HUD_Box` fill/wrap/button row. |
| Widgets/fonts | UI | Scrollbars, sliders, checkboxes/dots, spinners, `_pressed`, cursors, map markers; Century Gothic big/Daedric routing. |
| Tooltips/quick keys | UI | Effect/skill tooltips; quick-keys assignment screen. |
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

### P2-F Weather art lazy-load hitch and Bloodmoon snow/blizzard — OPEN
Weather particle art loads lazily on first precipitation to leave heap room for the weather ambient loop sounds (base
package: rain sheet 65 KB, rain/splash 68 KB total; ash/blight cloud 33 KB). The first rain frame cost ~40 ms in
PPSSPP (host/emulator read); hardware hitch and whether `rainExtras`/far sheet/splash should use a memory threshold
when linear free is tiny are unmeasured. Snow/blizzard flake-sheet and cloud paths are implemented but require a
Bloodmoon conversion to verify. Preserve the explicit missing-art log/skip behavior.
- **Acceptance:** measure first-rain latency on target; preload/cache strategy keeps reserve >= 64 KB with all
  precipitation layers; rain/thunder/ash/blight clear-run + snow/blizzard (Bloodmoon) screenshots/audit.

### P2-G Default package heap headroom and menu atlas — OPEN
The 167-cell default package (`out/world`) leaves only ~0-64 KB linear free after two exterior cells (32 KB observed
during rain; a reload frees back to ~800 KB before the cell reloads). Opening the game menu under this pressure
previously crashed copying `UiThemeDef`; fixed by referencing the parsed theme. Opening the menu now trims non-playing
audio cache entries (~45 KB) and frees HUD/stat-icon textures/tiles (~60 KB), which reload lazily on resume; the 131 KB
`ui/menu.ptx` atlas still cannot get a contiguous block under the current default-package headroom, so the game menu
falls back to text buttons (explicit log: `ui: could not load the menu button atlas ...; text buttons instead`). Save
now succeeds via streaming + arena zlib.
- **Work:** reclaim/stream enough resident data (cell/object caches, distant stats, adaptive load policies) to keep a
  safe reserve so the original menu/UI chrome, weather art, save images and future dynamic sky/caustics load without
  OOM; measure on target. Do not silently drop gameplay/quest state.
- **Acceptance:** repeatable two-cell town route with reserve >= the agreed memory budget; menu atlas loads; save/load,
  weather and repeated A→B→A transitions have zero allocation failures; measured in `state:`/`cellmem` logs.

### P2-E PSP renderer/audio architecture follow-ups — OPEN
Remaining measured levers: 16-bit indexed draws/vertex format choices if profiling justifies; mipmaps if memory/cost
permit; alpha-batch sorting beyond center sort (per-triangle or depth partitioning); actor mesh draw merging; cell
geometry LOD; viewmodel/PlayerBody fp-piece expansion on hardware; sprite ring budget (currently 400 quads/frame) for
heavy spell scenes; sound cache pressure only if measured; hardware GPU/VRAM/cache-coherency validation.

## P3 — verification and release

- Extend PPSSPP behavioral runner over inherited `tools/test/cases/` semantics (combat, magic, AI, dialogue,
  persuasion/barter/services, crime/theft, escort, pathfinding, quest chains); do not weaken assertions.
- Add/complete main-quest and Faction quest scenario coverage using local converted data; record findings in
  `docs/psp/`.
- CI: reproducible pinned PSPDEV cross-build + host tests + asset-free audit; public CI never uses game data.
- Physical PSP-2000/3000 L4/L5 (deferred until hardware): boot/model/firmware/clock/memory, buttons/nub, audio output,
  Memory Stick saves, suspend/resume, GE/VRAM, repeated transitions, 30-minute soak and frame pacing.
