# PSP architecture

## Current observed data flow

- **Entry/lifecycle:** `source/psp/main.c` initializes PSPSDK services (display/GE, input, clock/power, audio, log,
  filesystem), probes memory, calls the shared `Session` lifecycle/update, drives the PSP frame loop, and exits cleanly.
  The inherited 3DS entry `source/main.cpp`/`source/engine.cpp` is retained unchanged for the 3DS target.
- **Shared gameplay:** `source/mwworld/`, `source/mwscript/`, `source/mwmechanics/`, `source/mwphysics/`,
  `source/mwdialogue/`, `source/mwstate/`, `source/mwsound/` keep platform-neutral game rules, scripts, AI, dialogue,
  inventory, quests, persistence and movement/collision. PSP-specific code is isolated in `source/psp/` and
  `source/platform/`.
- **Assets:** local converter (`tools/convert/level.py`, PSX profile `MW3DS_PROFILE=psp`) emits versioned `MWPSP`
  manifest, MWC1 compressed cells, PTX1 palettized textures (and optional `tex.pak`), SND1 PCM audio, UI/art/weather
  assets. `source/mwrender/objects.cpp`/`source/platform/psp_texture.cpp` load/validate PTX1 and own texture caches;
  `source/platform/asset_manifest.*` validates manifests before database load.
- **Rendering:** `source/psp/cell_renderer.cpp` draws converted world cells/static placements/actors/doors/sea/distant
  terrain/sky/weather fog/VFX through libGU/GUM fixed-function state, using compact 12-byte vertex caches, direct
  24-byte GE actor meshes, guard-band software clipping, eye-relative transforms, adaptive fog/view scaling and
  cached GE state to keep the 64 KiB display list within one frame. `source/psp/cell_runtime.cpp` draws the native
  single-screen HUD/menus/dialogue/inventory/map/books/services/creation screens through the same GU 2D path.
- **Input/UI:** `source/psp/input_game.cpp` maps PSP buttons/nub to shared `PlayerInput`; `cell_runtime.cpp` routes
  menu focus/navigation and modal state. No touch, second screen, gyro or extra shoulder buttons are assumed.
- **Audio:** `source/platform/audio_psp.cpp` owns the lock-free mixer/stream ring; `source/mwsound/soundmanager_psp.cpp`
  owns SND1 decoding/cache, game-thread music descriptor handshake, reader thread and track wrap/restart watchdog.
- **Storage/saves:** `source/platform/paths.cpp` and `psp/saves_psp.cpp` use PSP paths (`ms0:/PSP/GAME/MWPSP/...`) with
  configurable overrides for verification; saves use `.tmp` + rename/`.bak` recovery; logs are bounded under `logs/`.
- **Threading/synchronization:** narrow platform boundaries (`platform/mutex.*`, `cellarena_sync.hpp`, `platform/time.*`,
  `linear.*`) provide PSP mutex/clock/cache/GE-safe allocation behavior. Cell loads are currently synchronous in the
  PSP path; the music reader is the primary PSP worker thread.

## Boundaries and rules

1. Preserve shared gameplay semantics; adapt platform services at narrow contracts rather than scattering
   `#ifdef __PSP__` through mechanics.
2. Keep the inherited 3DS backend buildable as a regression reference where practical; PSP target links no 3DS libs.
3. Explicit ownership: GE-visible allocations stay valid until `sceGuSync`; `lockedLinearFree` retires through
   `linearRetire`/`pspCellRuntimeRetire`; textures/caches free on cell unload; runtime streaming is disabled in favor
   of fixed-residency cell budgets.
4. No silent fake-success stubs: unsupported operations log/flags explicitly and stay tracked in BACKLOG (weather,
   dynamic sky/lights, caustics, werewolf, movies, full-world streaming).
5. All verification-only hooks (`AUTOINPUT`, capture/profile/force files) compile out of release builds.

## Open architecture questions

- Bounded async cell/object/NPC streaming for full-world content without unbounded queues or breaking quest state.
- GE-visible buffer lifetimes and VRAM high-water measurement on actual PSP-2000/3000.
- Whether additional vertex formats/mipmaps/alpha partitioning are worthwhile only after hardware profiling.
- Remaining 3DS-specific UI/widget/font contracts to migrate for full original GUI fidelity.
