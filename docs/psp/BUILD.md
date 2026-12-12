# PSP build status

## Current verified state

The root `Makefile` remains an inherited 3DS Makefile by default: it requires `DEVKITARM`, includes `$(DEVKITARM)/3ds_rules`, selects ARMv6K flags, defines `__3DS__`, and links `-lcitro2d -lcitro3d -lctru`. `PSP=1` selects independent `Makefile.psp` rules and does not include 3DS rules or libraries. The inherited build probe `make -n` stops at the `DEVKITARM` prerequisite in this environment; `arm-none-eabi-gcc` is also absent from `PATH`, so no reproducible 3DS baseline artifact was produced.

The environment has `/opt/pspdev/bin/psp-gcc` (GCC 15.2.0), `psp-config`, and SDK headers/libraries under `/opt/pspdev/psp/sdk`. `psp-config --pspdev-path` reports `/opt/pspdev`. The installed `psp-config` does not accept a `--pspsdk-version` option, so the exact PSPSDK revision remains unrecorded. The build selects firmware 6.60; PSPSDK defaults to `MEMSIZE=2` for that firmware version. `Makefile.psp` regenerates `PARAM.SFO` on each build, so command-line firmware overrides cannot leave stale SFO metadata.

## Asset-free bootstrap

Build command from the repository root:

```sh
make PSP=1
```

Outputs: `build/psp/mwpsp-bootstrap.elf` (unstripped local ELF with debug info), `build/psp/mwpsp-bootstrap.map`, `build/psp/EBOOT.PBP`, and `build/psp/libmwpsp-gameplay.a`. The archive compiles the inherited Session target-selection/activation dispatcher and door lock/trap/transition handlers (the EBOOT calls Session::start/update), collision, shared player movement/collision and stats-based movement preparation, ESM store, zfile, atom string pool, PTX1 reader and cell loader/texture cache, libGU cell renderer, script/text and dialogue caches, MWScript interpreter and opcode extensions, dialogue filters/manager/journal, world reference/state/inventory loading, global/local scripts, leveled lists, pathfinding, AI/mechanics/combat/spells, weather, World loading/updating and cell streaming, actor/skeleton loading and CPU deformation, swinging-door mesh rendering, PSP input, cell arena, memory stats, console/thread profile, platform paths and logging. The EBOOT calls `World::load` for the configured converted data and start cell, runs `World::update` and synchronous PSP exterior streaming, calls `World::preparePlayerMovement`, the shared collision solver and `World::clampPlayerToBounds`, and renders the current cell, loaded actors and door meshes. Configure `MWPSP_DATA_ROOT` and `MWPSP_START_CELL` when building; defaults are `ms0:/PSP/GAME/MWPSP/data` and the `imperial_prison_ship` filename stem (no `.cel` suffix). Install converted assets at `<root>/cells/<CRC shard>/<cell>.cel` (or the loader's flat-cell fallback) and `<root>/tex/<CRC shard>/<texture>.ptx`. If the PSP manifest is absent, the bootstrap uses the asset-free synthetic renderer fixture; present but invalid packages fail startup. The renderer draws ordinary cell batches, shared static placements, actor meshes, swinging-door meshes, converted sky domes and linear GU fog using cell/weather ranges and colors. Blended cell, placement, actor and door meshes sort back-to-front through a fixed 1,024-item queue; overflow fails the render and stops the runtime. Sorting uses batch or object centers, so large intersecting meshes may still have artifacts. GU fog and transparency have not been visually checked against inherited rendering. The PSP input-to-activation dispatcher and inherited door actions run through Session; travel-cell arrivals call the shared finishTravel path after each update, with runtime behavior not yet verified. Session gameplay and input are wired through the shared update path but remain runtime-unverified; PSP cell batches use inherited world-time UV animation, and spell/world VFX mesh tracks, UV slides, alpha tracks, flipbooks, baked paths, creature sprays, and magic-effect PTEX overrides now have a PSP renderer path. Spell/world sprite work is capped at 400 quads per frame. Shared `World::preparePlayerMovement` derives movement parameters from stats, inventory load, effects, weather and GMSTs before the collision solver runs. Native character creation and save/load paths are linked; their runtime behavior is unverified. The PSP target links PSPSDK zlib, math and C++ runtime libraries. The PBP packs a stripped bootstrap ELF; keep the standalone ELF/map for local analysis. `make PSP=1 clean` uses the PSPSDK clean rule. The PSP rules emit compiler dependency files (`-MMD -MP`) so shared-header changes rebuild their consumers; build in a fresh `BUILD` directory after changing the build rules themselves.

Verified here: `make -f Makefile.psp PSP=1` returned 0; the bootstrap ELF and PBP were emitted, and the current gameplay archive members compiled with `-Wall -Wextra -Werror`. The linker uses function/data sections and `--gc-sections`; `source/psp/nid_keep.ld` retains PSPSDK import stub and NID sections together so `psp-fixup-imports` succeeds. The current EBOOT enters through `source/psp/main.c`, initializes PSP services, then calls the native GU cell runtime, which starts and updates shared `Session`; the clean converted-world build emitted a 2,385,040-byte EBOOT.PBP (historical build; current `build/psp/EBOOT.PBP` is 2,402,304 bytes and the 2026-12-12 host0 EBOOT.PBP is 2,402,304 bytes (stripped ELF 2,401,944 bytes)). If `manifest.json` is absent, the bootstrap reports that condition and runs only the synthetic renderer fixture. A present but invalid package or failed runtime initialization now reports an error and exits instead of silently showing the fixture. A 2026-12-12 PPSSPP 1.20.4 run of the current EBOOT loaded the converted package and Imperial Prison Ship, completed initial scripts and ran the shared update loop for over 20 seconds. The log reported about 11 emulator FPS and 117 submitted cell batches; visible output remains unverified. Controller input, UI workflows, save/load, rendering correctness, persistence and physical PSP behavior remain unverified. No physical PSP run has occurred.

The bootstrap uses PSP GU clear, a generated 16×16 RGBA8888 checker and indexed triangle via libGU/libGUM, held/pressed/released controller sampling with a configurable radial dead zone, system time, and a 64 KiB bounded file logger at `ms0:/PSP/GAME/MWPSP/logs/boot.log`. It reports `mallinfo()` arena/used/free values, probes direct user-partition allocation in descending blocks through 32 MiB, and binary-searches the largest currently allocatable `malloc` block. In the current converted-world PPSSPP run, post-session newlib reported a 12,290 KiB arena (12,131 KiB used, 158 KiB free) and a 7,904 KiB largest block; after ship-cell entry, `linearSpaceFree()` reported a 6,736 KiB largest successful allocation request. On PSP this probe can grow the C heap, so the value is not total free linear memory. These are PPSSPP-only values, not PSP hardware measurements. The PSPSDK `pspSdkTotalFreeUserMemSize` call stalled in PPSSPP. At startup it rotates the preceding run to `boot.previous.log`; writes are synchronized only when a diagnostic is emitted, not per frame. The retained normal-profile boot log records converted-world startup, ship-cell entry, view-model load, renderer diagnostics and repeated update-loop frames. No input was injected, and storage persistence remains unverified. Controller input and storage persistence remain unverified. Actual suspend/resume, storage persistence, CPU clock and loader memory behavior remain unverified.

After a converted cell and Session start successfully, `source/psp/main.c` logs a second `mallinfo()` snapshot and calls `pspHeapLargestAllocatableBlock()` for a real allocation probe up to 128 MiB. This distinguishes allocator arena accounting from the largest currently successful `malloc` request. The probe may expand the C heap; collect and report the resulting log before treating it as a stable free-memory measurement. It has not yet been run after the latest change.

`pspRenderViewModel()` draws the inherited animated first-person arm/weapon meshes after the cell's blended queue, using the active camera and the shared actor deformation path. It also evaluates driven weapon tracks and bounded first-person particle sprays. This slice has L2 compile/link evidence only.

The cell renderer also draws non-sprite spell and placed-world VFX meshes, including sampled affine tracks, billboards, alpha/UV tracks, flipbooks and baked vertex paths. It sends blended meshes through the existing bounded depth-sorted queue. Host math check: `g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/psp_effect_render.cpp -o /tmp/mwpsp-effect-render && /tmp/mwpsp-effect-render`. The PSP EBOOT build passes; spell/world particle sprites use the depth-sorted queue with a fixed 400-quad per-frame cap. Creature spray sprites and magic-effect PTEX texture overrides now share the Session texture cache; all VFX appearance and GE cost remain runtime-unverified.

PSP save replacement writes a complete `.tmp` file first. It attempts replacement by rename; if PSP FAT rejects that operation, it moves the old save to `.bak`, installs the completed temporary file, and restores the backup if installation fails. Session startup and save-list scans recover a `.bak` when the primary file is absent. Host regression command: `g++ -DPSP -std=c++11 -Wall -Wextra -Werror -I source tools/test/psp_save_replace.cpp source/mwstate/savemeta.cpp -o /tmp/mwpsp-save-replace && /tmp/mwpsp-save-replace`. This covers recovery and failed-replacement preservation on the host filesystem; actual Memory Stick rename behavior, abrupt power loss, corruption and full-storage handling remain unverified on PSP.

The host manifest validator check compiles the same runtime parser with cJSON and exercises valid, missing, malformed, incompatible, oversized and out-of-range manifests: `gcc -Isource -c source/extern/cjson/cJSON.c -o /tmp/mwpsp-cjson.o && g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/psp_asset_manifest.cpp source/platform/asset_manifest.cpp /tmp/mwpsp-cjson.o -o /tmp/mwpsp-asset-manifest && /tmp/mwpsp-asset-manifest`. Pass a converted data root as an argument to validate its manifest, e.g. `/tmp/mwpsp-asset-manifest /tmp/mwpsp-opening-manifest`.

## Local game data for conversion

The engine bootstrap and source compilation do not need commercial game data. Local conversion does: set `MW3DS_MORROWIND_DIR` to the directory containing `Morrowind.ini` and `Data Files/` in the ignored `.env` file (copy `.env.example` as a starting point), or export that variable in the shell. A shell value takes precedence over `.env`, so each contributor can point at their own legitimate installation. This checkout's ignored `.env` points to `/mnt/nvme_games/steamapps/common/Morrowind`; the converter resolves `Morrowind.esm` and `Morrowind.bsa` there. The path is not committed, and the game installation is read as converter input only.

For the partial PSP conversion profile, use a separate output tree: `MW3DS_PROFILE=psp MW3DS_OUT=out/psp/data python3 tools/convert/level.py`. This emits an MWPSP package manifest, MWC1 cells, PTX1 world textures, a PTX1 global map and PTX1 detail tiles. PSP UI/art/movie assets remain omitted, so this is not a complete PSP asset package. The PSP runtime requires the manifest and rejects older conversion output without it; regenerate packages after profile changes. The converter reads the local `MW3DS_MORROWIND_DIR` configured in `.env` or the shell. Omit `MW3DS_PROFILE` for the existing 3DS T3X profile.

Verified locally against the configured base-game install with an isolated Python environment at `/tmp/mwpsp-convert-py314`. Create it with `python3 -m venv --system-site-packages /tmp/mwpsp-convert-py314 && /tmp/mwpsp-convert-py314/bin/python -m pip install -r requirements.txt`, then run `MW3DS_PROFILE=psp MW3DS_OUT=/tmp/mwpsp-opening-map-20261211 /tmp/mwpsp-convert-py314/bin/python tools/convert/level.py --towns 'Seyda Neen' --interiors office --margin 0 --jobs 1`. On 2026-12-11 this emitted 57 MWC1 cells, 2,051 PTX1 textures, 3,595 voice lines and audio/music data, a PSP manifest, and one global map base plus four detail PTX1 files; the package occupied 551 MiB. The host runtime validator passed against this output: `gcc -Isource -c source/extern/cjson/cJSON.c -o /tmp/mwpsp-cjson.o && g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/psp_asset_manifest.cpp source/platform/asset_manifest.cpp /tmp/mwpsp-cjson.o -o /tmp/mwpsp-asset-manifest && /tmp/mwpsp-asset-manifest /tmp/mwpsp-opening-map-20261211`. The output contains private converted game data and must not be committed or redistributed. It remains separate from the normal PPSSPP `ms0:` tree; the successful run exposed it via `host0:/data`.

## Converted package PPSSPP run (2026-12-11)

A clean PSP build in `build/psp-host0-final` used:

```sh
make -f Makefile.psp PSP=1 BUILD=build/psp-host0-final \
  TARGET=build/psp-host0-final/mwpsp-bootstrap MWPSP_DATA_ROOT=host0:/data
```

It produced a 2,385,040-byte EBOOT. `/tmp/mwpsp-host0/data` points to the local 551 MiB converted package. PPSSPP 1.20.4 ran offscreen with isolated XDG config and loaded the manifest, 57 cells and game tables; it opened the Imperial Prison Ship (`117 batches`, `82,894` triangles, `3` actors, collision present), completed new-game script startup and then logged update-loop frames for over 20 seconds (about 11 FPS in PPSSPP with the mixer active). A one-time runtime log confirms 117 cell draw groups are submitted each frame. This does not verify that the geometry is visibly correct: the attempted framebuffer capture read the wrong memory and was discarded. The boot log is `/tmp/mwpsp-ppsspp-config/ppsspp/PSP/GAME/MWPSP/logs/boot.log`. The earlier incremental object set had an invalid inventory vector size; a fresh build loaded correctly. The final default now passes the start-cell filename stem, avoiding the earlier lookup warning. The PSP mixer mutex also now starts unlocked; the prior music-stream initialization failure is absent, though audible output has not been verified. PPSSPP frame rate is emulator evidence only, not a PSP performance result. No input was injected, and no UI, save/load or physical-hardware behavior was checked.

## Earlier converted-world startup run (2026-12-12)

A fresh strict build completed with `make -f Makefile.psp PSP=1 BUILD=build/psp-host0-current TARGET=build/psp-host0-current/mwpsp-bootstrap MWPSP_DATA_ROOT=host0:/data`; it emitted a 2,402,304-byte EBOOT.PBP, ELF and map. The converted package is at `/tmp/mwpsp-vfx-run-20261212`; `/tmp/mwpsp-host0/data` points to it. PPSSPP 1.20.4's installed CLI does not list `--root`, so the EBOOT was staged beside `data/` to supply the `host0:/data` root. This earlier launch used an outer `timeout`, which did not reliably close the Flatpak app; use `flatpak kill org.ppsspp.PPSSPP` and verify `flatpak ps` is empty after each run. PPSSPP reported Vulkan failure then GLES fallback and booted the EBOOT. The PSP log confirms the manifest and 57 cells loaded, the Imperial Prison Ship opened with 117 batches, 82,894 triangles, 3 actors and collision, no missing textures, startup scripts completed, and the Session loop ran for more than 20 seconds. Frames were mostly reported at about 11 FPS, with one 7 FPS report. A renderer diagnostic counted 117 draws. At cell entry, `linearSpaceFree()` reported a 6,736 KiB largest successful allocation request; this probe can grow the C heap and is not total free linear memory. The post-session newlib arena was 12,290 KiB with 12,131 KiB used and 158 KiB free, while a separate largest-allocation probe succeeded at 7,904 KiB. `boot.log` is under the PPSSPP Flatpak profile at `/home/kenzuka/.var/app/org.ppsspp.PPSSPP/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log`; it contains sanitized engine diagnostics only. This earlier capture showed no geometry. A later one-instance PPSSPP run with explicit framebuffer selection now shows a static converted interior (see the current render result below). Controller input, saves, transitions and PSP hardware remain unverified. PPSSPP FPS/memory are emulator-only evidence.

## Frame capture limitation and GE rendering (2026-12-12)

The optional capture path is off by default. Build it with `make -f Makefile.psp PSP=1 BUILD=build/psp-host0-capture TARGET=build/psp-host0-capture/mwpsp-bootstrap MWPSP_DATA_ROOT=host0:/data MWPSP_CAPTURE_FRAME=1`. It queries `sceDisplayGetFrameBuf` after 15 rendered frames and writes `host0:/mwpsp-frame.ppm` plus `host0:/mwpsp-frame-alt.ppm`. Launch PPSSPP directly from a directory containing `EBOOT.PBP` and `data/`, wait for the capture, then close it with `flatpak kill org.ppsspp.PPSSPP` and verify `flatpak ps --columns=application,pid,child-pid` shows no instance. Do not wrap the launch in `timeout`; it can leave an orphan Flatpak instance. These CPU-side PPMs show only the initialization clear color and are stale/incorrect. A user screenshot confirms the converted ship and player meshes are visible, with flicker and rendering artifacts on the single-page build. The latest EBOOT uses the SDK’s standard two-page setup and `sceGuSwapBuffers`; its visual result still needs confirmation. Keep captures and converted packages in local scratch storage.

## Remaining M1 requirements

At startup the PSP bootstrap queries firmware devkit version, CPU frequency, and bus frequency with `sceKernelDevkitVersion`, `scePowerGetCpuClockFrequencyInt`, and `scePowerGetBusClockFrequencyInt`. Values can only be recorded after a PSP/PPSSPP run; no output values have been measured here.

- Record the exact PSPSDK revision and use a pinned, reproducible toolchain installation.
- Diagnose and restore visible GE primitive output in PPSSPP, then verify double-buffer presentation, controller button edges, log creation/rotation and exit.
- Boot on PSP-2000 and PSP-3000. Record model, firmware, loader, CPU clock, app heap and largest block; test suspend/resume and storage behavior.
- Keep the 3DS build available as a regression reference; no 3DS build was run as part of this bootstrap change.

Cell, actor and texture paths are assembled from converted package strings. The shared path helper rejects separators, drive markers and control characters in file components; check with `g++ -std=c++11 -Wall -Wextra -Werror -I source tools/test/data_path_safety.cpp -lz -o /tmp/mwpsp-data-path-safety && /tmp/mwpsp-data-path-safety`. The MWC1 parser still needs complete malformed-length and allocation-bound validation; this helper does not validate cell contents.

## Rendering regression fix (2026-12-12)

Source inspection found that the current bootstrap enabled `GU_CLIP_PLANES` although the prior working PSP bootstrap did not. This unnecessary state was removed. PSPSDK's GE command reference identifies `GU_PSM_4444` texture pixels as ABGR4444; the PSP profile had been writing source RGBA nibbles directly. `tools/convert/psptexture.py` now packs PSP GE ABGR4444, and its PSP texture cache key was bumped independently so PSP textures are re-encoded without invalidating the 3DS cache.

Verification: `python3 tools/test/psp_texture_profile.py` passed (4 tests); a fresh strict PSP build completed at `build/psp-host0-renderfix/EBOOT.PBP`; PPSSPP 1.20.4 loaded the converted Imperial Prison Ship package and ran its update loop, with audio initialized. The local generated test package's 220 alpha PTX1 files were repacked to the corrected GE channel order for that run. PPSSPP was closed after the run. The available desktop capture command could not access the display, so the visual disappearance of stripes and the character texture appearance remain unconfirmed; PPSSPP execution/logs do not establish visual correctness or PSP hardware behavior. The test boot log is in the local PPSSPP profile under `PSP/GAME/MWPSP/logs/boot.log`.

A user screenshot of that build confirmed that the red stripes disappeared but actor and distant ship geometry remained broken. The inherited PICA GPU skinning path was still active on PSP, leaving packed skin vertices for the PSP float-vertex renderer. PSP now selects CPU deformation; the PPSSPP boot log reports 15 CPU-skinned and zero GPU-skinned actor meshes for the ship. The world draw also now matches the inherited strict depth comparison for opaque geometry, reserves equal-depth passes for decals, and uses the inherited 5-unit near plane to improve depth precision. The incremental strict PSP build completed, and PPSSPP entered the ship and ran before being closed. The visual result of these latest actor/depth changes is pending review.

The next screenshot showed assembled actors but corrupt world and actor surfaces. Source inspection found that `drawBatch` rewrote one static expanded-vertex array for all GE draws even though `sceGumDrawArray` records pointers and executes asynchronously. The same issue affected temporary sprite indices. `drawBatch` now copies each draw's expanded vertices and indices into a bounded 4 MiB frame arena, writes them back for GE access, and resets the arena only after the previous frame's `sceGuSync`. The strict PSP cross-build passes. Visual testing was intentionally deferred at the user's request until this texture-path change was complete; arena high-water use and PSP memory impact remain unmeasured.

## Measurement and scripted-run builds (2026-12-12)

Two opt-in build flags add run instrumentation. Neither is part of a normal build.

```sh
# per-second update/draw breakdown in the boot log (a few KB a second)
make -f Makefile.psp PSP=1 BUILD=build/psp-host0-prof TARGET=build/psp-host0-prof/mwpsp-bootstrap \
  MWPSP_DATA_ROOT=host0:/data MWPSP_PROFILE=1
# ... plus scripted pad input from host0:/mwpsp-input.txt
make -f Makefile.psp PSP=1 BUILD=build/psp-host0-prof TARGET=build/psp-host0-prof/mwpsp-bootstrap \
  MWPSP_DATA_ROOT=host0:/data MWPSP_PROFILE=1 MWPSP_AUTOINPUT=1
```

`MWPSP_PROFILE=1` writes `profile update per frame`, `profile sound per frame`, `profile other per frame`, `profile draw per frame` and a `profile state` line each second (plus `profile scripts` whenever a `CharGen*` script's state changes). The counters themselves always run — a handful of clock reads a frame — but the report fills the 64 KiB boot log within a minute, so it is off unless asked for. Note that `MWPSP_CAPTURE_FRAME` and these flags change `CFLAGS`, so use a dedicated `BUILD` directory.

`MWPSP_AUTOINPUT=1` reads a step list from `host0:/mwpsp-input.txt`, next to the EBOOT:

```text
# <milliseconds> [buttons...] and "nub <x> <y>"; a step with no buttons releases the one before it
12000
400 cross
200
400 cross
200
400 cross
200
600 start
8000
600 cross
400
4000
3000 nub 0 1
6000
```

Button names are `up down left right cross circle square triangle start select l r`. The harness synthesises the pressed/released edges a player's fingers produce (release happens on the step *after* the press, which is why the gaps above matter: the name panel types on release) and its clock ignores any single frame longer than 100 ms, so an emulator stall cannot swallow steps. It logs `autoinput: N steps from ...`, `autoinput: step N` with the frames/s line, and exits the runtime when the list runs out.

Run PPSSPP by invoking the Flatpak binary directly — `flatpak run` sandboxes `/tmp` and cannot see `host0:/data`:

```sh
SDL_VIDEODRIVER=wayland XDG_CONFIG_HOME=/tmp/mwpsp-ppsspp-config XDG_DATA_HOME=/tmp/mwpsp-ppsspp-data \
  /var/lib/flatpak/app/org.ppsspp.PPSSPP/x86_64/stable/active/files/bin/PPSSPPSDL \
  --graphics=opengl --root=/tmp/mwpsp-host0 --log=/tmp/mwpsp-run.log --loglevel=1 --no-save-config \
  /tmp/mwpsp-host0/EBOOT.PBP
```

`/tmp/mwpsp-host0` holds `EBOOT.PBP`, `mwpsp-input.txt` and a `data` link to the converted package. The runtime's own log lands in `$XDG_CONFIG_HOME/ppsspp/PSP/GAME/MWPSP/logs/boot.log`. One instance per verification run; kill it by PID (`pgrep -x PPSSPPSDL`) rather than by pattern, and check it has exited afterwards.
