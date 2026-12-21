# PSP porting matrix

Current source/status map. Historical investigation details are in git history; completed items are not repeated.
Baseline: upstream MW3DS commit `73354ee2882c9d628471d826a953aec022e958d1` (tag `mw3ds-baseline-73354ee`);
pinned upstream main reference `6058182206fd6a7fe5425c5aad57a7ac3e879f1b` inspected for ancestry only. Local
converted data, saves, logs and screenshots stay out of git.

| Area | Key sources / consumers | PSP implementation | Verification / open items |
|---|---|---|---|
| Build/entry | `Makefile.psp`, `source/psp/main.c`, inherited `source/main.cpp`/`engine.cpp` | Separate PSPDEV build; no 3DS libraries in PSP target; strict `-Wall -Wextra -Werror`; asset-free bootstrap fallback | **L2 PASS**. Incomplete: reproducible inherited 3DS build (DEVKITARM unavailable here). |
| Lifecycle/timing | `source/psp/main.c`, `source/psp/cell_runtime.cpp`, `source/platform/time.hpp` | PSP services init, monotonic clock, clean exit, adaptive view/retire hooks, per-frame/profile counters | **L2/L3 PASS** for sampled flows; L4/L5 hardware lifecycle/suspend-resume deferred. |
| 3D rendering | `source/psp/cell_renderer.cpp`, `source/psp/guard_band.hpp`, `source/mwrender/`, `source/psp/psp_light.hpp` | Native GU/GUM fixed-function renderer; 12-byte compact multi-cell static cache + cell model matrix; direct 24-byte actor layout; cached doors/sea/distant terrain/sky; guard-band clipping; eye-relative transforms; depth clear mask fixed; near plane 5; decal/water depth offsets; adaptive view/fog scaling; cached GE texture/draw state | **L1/L2/L3 PASS**. Alpha sorts by batch center; no mipmaps; sprite ring 400 quads; sky static only; weather precipitation, dynamic sky/lights, caustics open. Physical GE/VRAM timing not measured. |
| 2D/UI | `source/psp/cell_runtime.cpp`, `source/mwgui/`, `source/components/misc/cardslices.*` | Native GU single-screen HUD/menus/creation/dialogue/inventory/map/journal/book/services/save/options/messages/rest/level-up/arrest/death/end; Magic Cards/Century Gothic font textures; item/attribute/skill icons; 9-slice frames; badge/tutorial text aligned to PSP controls | **L3 PASS** for reachable flows; original window chrome/widgets/fonts/`_pressed`/menu video still open (`research/M4_UI_GAP.md`, BACKLOG P1). |
| Input | `source/psp/input.c`, `input_game.cpp`, `cell_runtime.cpp`; shared `mwinput/playerinput.hpp` | Buttons/nub sampler; semantic gameplay mapping (nub look, L/R move, D-pad quick keys, Cross tap/hold activate/attack, Circle cast/sneak, Square ready, Triangle jump, Select POV, START menu; Select+D-pad quick-key assignment); menus use D-pad focus/Cross/Circle | **L1 input mapper PASS; L3 scripted/nub checks PASS**. Physical button feel/deadzone L4 deferred. |
| Audio | `source/platform/audio_psp.cpp`, `source/mwsound/soundmanager_psp.cpp` | SND1 PCM16 converter output; lock-free game→mixer stream ring; bounded effect cache; 32 KiB reader stack; game-thread descriptor handshake; reader track-wrap drain + next-track open; starvation/status logs + restart watchdog | **L2/L3 PASS**: synthetic short tracks loop 30 s with `underruns=0`. Physical speaker/suspend-resume L4 deferred. |
| Filesystem/storage | `source/psp/log.c`, `platform/paths.cpp`, `components/files/zfile.cpp`, `platform/datapath.hpp`, `psp/saves_psp.cpp` | Configurable PSP data root under app storage; bounded logs (256 KiB default, rotation, breadcrumb flushes); path-component traversal rejection; MWZ1/raw cell reads; `.tmp`→rename→`.bak` save replacement and recovery | **L1/L2/L3 PASS** for host read/save-replace and PPSSPP save/load. Physical Memory Stick rename/power-loss/full-storage L4 deferred. |
| Memory/allocation | `source/platform/cellarena.*`, `linear.*`, `memstat.hpp`, `platform/cache.hpp` | Cell/script arenas with heap overflow; PSP aligned linear allocations; `sceKernelDcacheWritebackAll/Range`; delayed GE-safe frees retired per frame; 2 MiB frame arena; 6,144 KiB cell texture budget; no runtime texture streaming on PSP | **L1/L2/L3 PASS** for host checks/scene memory; physical heap/VRAM/fragmentation unmeasured. Full-world content does not fit ~18 MiB heap without object/NPC streaming. |
| Threading/sync | `platform/mutex.hpp`, `cellarena_sync.hpp`, `platform/thread*`, `musicThread` | Platform mutex boundary; PSP thread ID initialization; main thread runs gameplay/cell loads; music reader worker | **L2/L3 PASS** for sampled audio/play. Suspend/resume, stack limits and concurrency on hardware unverified. |
| Gameplay/scripts | `source/mwworld/`, `mwscript/`, `mwmechanics/`, `mwdialogue/`, `mwstate/`, `source/platform` adapters | Shared ESM/world/scripts/AI/combat/magic/dialogue/quest/persistence logic; native Session update; tutorial controller strings map PSP controls | **L3 sample PASS**: opening duties topic/journal/gold, dialogue/services, pickup/theft/confiscation, race/class, save/load. Full-game content/quests outside default package remain (BACKLOG P0-A), broad behavioral suite pending. |
| Asset conversion/profiles | `tools/convert/level.py`, `psptexture.py`, `pack_textures.py`, `palettize.py`, `artassets.py`, `asset_manifest.py`, `uiassets.py`, `worldmap.py` | Versioned `MWPSP` manifest; MWC1 cells; 128-texel palettized PTX1 format 3; SND1 audio; optional `tex.pak`; UI/art/weather outputs | **L1 converter tests PASS; L3 default package audit NO ISSUES**. Weather art conversion partly incomplete; full-world scope/objects need extension; Bink movies not converted. |
| Save/load | `source/mwstate/savemeta.cpp`, `source/psp/saves_psp.cpp`, shared state | Slot allocation, metadata, `.tmp` + `.bak` commit/recovery, shared Session restart | **L1/L2/L3 PASS** for host replacement and PPSSPP reload; original save-dialog chrome open (P0-F); hardware L4 deferred. |
| Tests/verification | `tools/test/psp_*`, `tools/test/data_path_safety.cpp`, inherited `tools/test/cases/` | Host format/geometry/input/audit/guard-band/VFX/UV/save tests; PPSSPP scripted runner/audit hooks (non-release); default package audit | **L1/L2/L3 PASS** as listed in BUILD.md. Missing: broad gameplay/quest PPSSPP scenario adapter, CI job, physical L4/L5. |

## Dependency audit boundaries (current)

- 3DS-only APIs survive in the inherited 3DS target (`3ds.h`, Citro3D/Citro2D, tex3ds, HID, NDSP, RomFS/SD paths).
  PSP code does not link those libraries; platform-specific services are reached through `source/psp/`,
  `source/platform/` and shared fixed-width/type headers (`components/misc/types.hpp`, `<cstdint>`).
- Shared math/gameplay headers avoid device renderer types (`PlatformTexture` is a PSP GE descriptor on PSP; UI
  state/save records are platform-neutral). UI window drawing is handled by the PSP native GU path while gameplay
  state/rules remain shared.
- Fixed-width serialized formats: PTX1/ MWC1/ SND1/ MWPK/ MWPSP manifest all validate magic/version/bounds/endian
  before allocation/use. No packed-struct casting or unaligned accesses in PSP paths.
- `tex.pak` is an optional derived index for read performance; runtime falls back to sharded PTX1. Never ship
  converted packages or original game data in the repository/CI/releases.
- **Explicit open gaps:** full-world ESM/cell/NPC/dialogue/quest streaming; weather precipitation; dynamic
  sun/moon/stars/clouds; carried/actor dynamic lights; enchantment caustics; werewolf overlay/claw; original window
  chrome/widgets/fonts/menu movies; physical PSP L4/L5 validation.
