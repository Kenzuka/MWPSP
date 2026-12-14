# PSP port roadmap

This roadmap tracks evidence gates for PSP-2000/3000. A source file compiling is not runtime integration, and an EBOOT package is not device validation. The inherited 3DS target remains available as a regression reference.

## M0 — Baseline and dependency audit

**State: INCOMPLETE.** The upstream MW3DS remote is configured, and the local base commit `73354ee2882c9d628471d826a953aec022e958d1` is confirmed as the merge base with the pinned upstream main commit `6058182206fd6a7fe5425c5aad57a7ac3e879f1b`; local tag `mw3ds-baseline-73354ee` preserves it. Submodules, build boundary, converter entry point, runtime entry path, and initial platform dependencies are recorded in STATUS.md, ARCHITECTURE.md, and PORTING_MATRIX.md. Source-level audio, save-image, and renderer-resource ownership/lifetime traces are recorded in PORTING_MATRIX.md. Still needed: record a reproducible inherited 3DS baseline build; the required DEVKITARM toolchain is unavailable in this environment.

## M1 — Native PSP bootstrap

**State: L2 bootstrap PASS; L3 bootstrap PARTIAL; remaining runtime gates NOT RUN.**

- **Existing:** Separate PSPDEV target, debug ELF/map and EBOOT.PBP; GU synthetic indexed textured triangle; button edge/nub sampler; logging, exit callback, clock and memory probes.
- **Next acceptance:** Resolve the application-heap measurement, then PPSSPP verifies synthetic cell loading, rendering, input edges, log write/rotation and exit (L3). Physical PSP-2000 and PSP-3000 boots verify controller, storage, clean exit and suspend/resume, with model/firmware/loader/clock and memory evidence (L4).
- **Dependencies:** PPSSPP 1.20.4 is installed as a system Flatpak. The synthetic fixture has a retained boot log, and the current converted-world EBOOT ran on Wayland with Vulkan falling back to GLES. The installed binary lacks the newer host0 `--root` option, so the EBOOT must be staged beside its `data/` root; offscreen/dummy SDL still fail. The free-user-heap measurement is unresolved. Physical PSP-2000/3000 access is required for L4.

## M2 — PSP data profile and mesh slice

**State: converted ship geometry is visible in PPSSPP, but presentation and visual quality are incomplete.** The user’s screenshot shows the Imperial Prison Ship and player meshes, with flicker, red vertical striping, dark/missing textures and malformed geometry in the distance. The single-page path caused flicker; a fresh EBOOT now uses the SDK’s standard double-buffer swap, loaded the same scene in PPSSPP, and awaits visual confirmation. CPU-side PPM capture is stale/incorrect and cannot judge output. PSP-2000/3000 behavior is unverified.

- **Implemented at L1/L2:** the converter emits a versioned `MWPSP` manifest for MWC1 cells, PTX1 textures and SND1 PCM; the PSP loader validates it before loading the game database. Synthetic schema, PTX1 pixel/header/import, world-map, MWC1 triangle-list validation and textured-triangle writer checks pass. A host test loads a synthetic MWC1 textured mesh through shared `cellLoad`, checks decoded geometry, indices, collision and imported PTX1 data, verifies shared-cache references and cleanup on malformed collision. A full local opening-area conversion passes. PPSSPP visually confirms synthetic and converted-cell geometry; the single-page path flickers, and the new standard double-buffer path needs visual review.
- Convert one synthetic textured indexed mesh into a GE-supported texture/vertex representation; validate bounds, endian layout, stride, UV orientation, alpha and alignment on host.
- Review the double-buffered converted ship in PPSSPP; fix flicker, red striping, texture/geometry artifacts and verify controller movement, then validate the cell on PSP hardware.
- **Acceptance:** deterministic synthetic conversion checks; valid package rejection on malformed inputs; visible synthetic and original mesh on PPSSPP and PSP-2000/3000 with stable presentation. Preserve original .t3x 3DS output.

## M3 — Shared runtime and world exploration

**State: Session start/update and new-game script startup pass partially in current-build PPSSPP; controller-driven gameplay remains unverified.** The current-build log confirms the converted Imperial Prison Ship completed initial scripts and entered the shared update loop for over 20 seconds at about 11 emulator FPS. The EBOOT initializes PSP audio, starts a shared Session, maps controller input and runs inherited `Session::update`, connecting shared movement, scripts, AI, combat, action handling, streaming and audio/weather state. The PSP path draws native HUD, character creation, dialogue topics/choices and travel destinations, inventory, book, journal, rest/level-up and pause/save/load screens. Door and paid-travel destinations call the shared cell-arrival path. The user screenshot confirms visible ship/player rendering on the single-page build, with flicker and artifacts; the latest double-buffered build completed the same runtime startup/update but awaits visual review. CPU-side captures are stale. Controller-driven interaction, persistence and transitions remain unverified. PPSSPP performance is not a PSP performance result.

- Establish PSP lifecycle, clock, input and storage contracts at actual call sites.
- Implement the PSP renderer/UI handoff for Session screens and verify semantic input, shared movement and bounded streaming at runtime.
- Verify the interior, door transitions, travel destinations and bounded A→B→A cell transitions; then continue to Seyda Neen.
- **Acceptance:** controller-only walk-through, door transition, collision checks and repeated transitions with bounded memory evidence on PSP hardware.

## M4 — Playable opening

**State: PSP-native HUD, pause menu and Options screen for gameplay/audio/look controls, magic selection, character stats, local map, save list/load and multi-slot Save As path, partial character creation, basic dialogue topics/choices, Barter with staged item deals/stack quantities/haggling, Travel, spell buying, Spellmaking and enchanter Enchanting, Training, smith Repair and companion Share services, container and pocket item transfer, inventory actions including L+D-pad quick-key assignment and mortar-opened alchemy brewing, a book/scroll reader with artwork, picture tags and pagination, journal entries with questline filters/search/inline topic links and a browsable topic index/detail reader, a native rest/wait plus level-up flow, and guard arrest/death recovery/end screens implemented; runtime evidence PARTIAL (PPSSPP L3), physical L4/L5 NOT RUN.** Existing UI uses Citro2D/Citro3D, raw libctru key masks, touch and two-screen assumptions. The native screens cover name entry, race/sex/head/hair selection and shared-body face preview, class-list selection and quiz/result, birthsign and review; the stats screen shows resources, attributes, all 27 skills and their progress; the magic screen lists known spells, powers and usable enchanted items, lets the player ready a selection or assign it to a quick key; the local map draws current-cell geometry from above with saved interior fog-of-war, panning and zoom; a native global map reads PTX1 base/detail tiles and saved discovery state; runtime verification remains pending; the inventory supports inherited All/Weapon/Apparel/Magic/Misc filters and ordering, equip/unequip, consume, single-item and counted-stack drops, Armorer repair tools, alchemy brewing from a carried mortar, self-enchanting from a filled soul gem, recharging from a filled gem and quick-key assignment; the container screen transfers items through shared ownership/theft, capacity, companion-share and corpse rules; Spell buying uses the shared merchant stock, racial-spell exclusion, known-spell filtering, barter pricing and purchase transaction; Spellmaking uses learned effects and the shared effect, cost and purchase rules; Training uses the shared trainer ranking, price, skill progression, gold and time rules; rest/wait reuses shared healing, time, fatigue, effect, recharge and outdoor interruption logic and the native level-up picker applies the shared attribute progression. The native class creator edits its name, description, specialization, favored attributes and major/minor skills using the shared class draft; duplicate skills and attributes exchange positions. Settings navigation now covers gameplay, audio and analog look controls; other screens remain unconnected. Audio effects/music and weather sound logic are wired through the Session update but playback is unverified.

- Extend the native screen path and logical button contract. Verify the dialogue services, including companion Share, and complete remaining opening screens without touch; verify book/scroll artwork, picture tags, pagination and take/close behavior at runtime.
- **2026-12-13 L3:** the census office ↔ Seyda Neen route now passes with shared door activation, exact arrival positions, saves/reloads on both sides, movement and collision after reload, one resident cell and a clean exit. A repeated outdoor arrival held only 1,614 KB of town textures (73 of 233) as the heap fragmented, down from 3,104 KB on the first arrival; no crash or unbounded growth. Physical L4/L5 remain pending.
- Verify save selection, Session restart, safe save replacement on Memory Stick, and audio through platform-specific output while preserving shared semantics.
- **Acceptance:** complete opening sequence with PSP controls alone, including save/load, on hardware.

### M4-UI — Original-fidelity menus, popups and main menu

**State: PARTIAL (2026-12-13).** The original title/game menu structure and button art are L3-verified on the pre-font build. All static original GUI assets are now converted for PSP: four fonts, 39 frame pieces, 737 item icons, 39 attribute/skill/HUD icons, all 130 menu/HUD textures, title logo, book/scroll art, loading splashes, level-up art and birthsign constellations. The runtime uses Magic Cards globally in menus, 9-slice frames in message/confirm/Options/save, the original title logo, `_over` button art, and original HUD bar/target textures. The per-window layouts/icons, HUD boxes/minimap, font routing, scrollbar/checkbox widgets and Bink menu video/credits still need work; the font/frame/HUD change has **L2 only, no emulator or hardware run**. `MWPSP_BOOT_MENU=0` keeps direct start-cell builds. See `STATUS.md`, `research/M4_UI_REFERENCE.md` and `research/M4_UI_GAP.md`.

- **Reference:** OpenMW `apps/openmw/mwgui/` (menu implementations, `.layout` XML files under `files/mygui/`, and the fallback/OEM layout selection) plus the original game's observed screens for behaviour the layouts do not encode. Record file paths and revisions in the task evidence; do not vendor OpenMW assets wholesale. Where MW3DS already mirrors original screens, prefer its behaviour over a new design.
- **Scope:** main menu, pause/game menu, options, load/save, dialogue windows and topic lists, inventory/barter/container windows, journal, map, book/scroll reader, character creation, messages/popups/confirmation dialogs, rest/wait and level-up. Preserve shared gameplay semantics; this is a presentation and navigation task, not new gameplay.
- **Constraints:** 480×272 output, no touch or second screen; keep every action reachable with PSP controls; keep fonts legible; reuse the existing native drawing path unless a screen needs a fidelity-specific element. Do not block the M4 door/save slice on this task.
- **Acceptance:** side-by-side comparison against the original/OpenMW layout for each screen; no re-invented structure or wording where the original defines it; controller-only navigation on emulator and hardware.

## M5 — Vanilla gameplay

**State: Shared gameplay integration is underway; behavioral validation NOT STARTED.** PSP GCC builds the inherited mechanics, scripts, AI, combat, magic, quests and persistence paths into the EBOOT, but their behavior has not been exercised on PPSSPP or PSP hardware. The current native UI exposes only a subset of those systems.

- Integrate shared scripts, AI, combat, magic, quests and persistence; adapt the inherited scenario harness transport without weakening assertions.
- **Acceptance:** inherited gameplay scenarios pass or have accurately tracked failures; main quest progression is demonstrated on hardware.

## M6 — Performance and release candidate

**State: NOT STARTED.** There are no PSP hardware performance, memory or soak measurements.

- Profile representative interior, Seyda Neen and Balmora scenes; address measured CPU, GE, memory and storage bottlenecks.
- Verify suspend/resume, saves, lifecycle cleanup and repeated transitions.
- **Acceptance:** agreed measured budgets and a 30-minute physical-device soak; document supported features, reproducible build and local conversion without commercial assets.

## Immediate implementation sequence

1. Establish M0 baseline evidence and verify the PSP bootstrap under PPSSPP/device.
2. Run M2's converted-cell/loader/render path using a local package; fix package or rendering issues from observed evidence.
3. Complete the missing character-creation choices, then add dialogue and the remaining Session screens. `Session::start` and `Session::update` now link and are called; the target includes inherited state, movement, scripts, AI, combat, activation, streaming, weather/audio updates, projectile simulation, VFX state, menu state, camera, rest, cycling and quick-key actions. The cell renderer now draws spell/world and creature VFX particles, including PTEX overrides, but its latest changes have L2 compile/link evidence only. Dynamic sky and lights remain unavailable; movie playback and debug-console cell jumps are also explicitly unavailable. Load the rebuilt package in PPSSPP, verify controller input and capture the rendered cell before expanding the world slice.
4. Verify controller movement, scripts, interaction, doors and bounded cell transitions, then expand by the gates above.

Do not treat the linked Session tick or packaged EBOOT as runtime validation: UI rendering/navigation, audio playback, converted-world behavior and physical PSP execution have not been verified.
