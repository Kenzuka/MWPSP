# PSP build status

## Current verified state

The root `Makefile` remains an inherited 3DS Makefile by default: it requires `DEVKITARM`, includes `$(DEVKITARM)/3ds_rules`, selects ARMv6K flags, defines `__3DS__`, and links `-lcitro2d -lcitro3d -lctru`. `PSP=1` selects independent `Makefile.psp` rules and does not include 3DS rules or libraries. The inherited build probe `make -n` stops at the `DEVKITARM` prerequisite in this environment; `arm-none-eabi-gcc` is also absent from `PATH`, so no reproducible 3DS baseline artifact was produced.

The environment has `/opt/pspdev/bin/psp-gcc` (GCC 15.2.0), `psp-config`, and SDK headers/libraries under `/opt/pspdev/psp/sdk`. `psp-config --pspdev-path` reports `/opt/pspdev`. The installed `psp-config` does not accept a `--pspsdk-version` option, so the exact PSPSDK revision remains unrecorded. The build selects firmware 6.60; PSPSDK defaults to `MEMSIZE=2` for that firmware version. `Makefile.psp` regenerates `PARAM.SFO` on each build, so command-line firmware overrides cannot leave stale SFO metadata.

## Asset-free bootstrap

Build command from the repository root:

```sh
make PSP=1
```

Outputs: `build/psp/mwpsp-bootstrap.elf` (unstripped local ELF with debug info), `build/psp/mwpsp-bootstrap.map`, `build/psp/EBOOT.PBP`, and `build/psp/libmwpsp-gameplay.a`. The archive compiles the inherited Session target-selection/activation dispatcher and door lock/trap/transition handlers (the EBOOT calls Session::start/update), collision, shared player movement/collision and stats-based movement preparation, ESM store, zfile, atom string pool, PTX1 reader and cell loader/texture cache, libGU cell renderer, script/text and dialogue caches, MWScript interpreter and opcode extensions, dialogue filters/manager/journal, world reference/state/inventory loading, global/local scripts, leveled lists, pathfinding, AI/mechanics/combat/spells, weather, World loading/updating and cell streaming, actor/skeleton loading and CPU deformation, swinging-door mesh rendering, PSP input, cell arena, memory stats, console/thread profile, platform paths and logging. The EBOOT calls `World::load` for the configured converted data and start cell, runs `World::update` and synchronous PSP exterior streaming, calls `World::preparePlayerMovement`, the shared collision solver and `World::clampPlayerToBounds`, and renders the current cell, loaded actors and door meshes. Configure `MWPSP_DATA_ROOT` and `MWPSP_START_CELL` when building; defaults are `ms0:/PSP/GAME/MWPSP/data` and the `imperial_prison_ship` filename stem (no `.cel` suffix). Install converted assets at `<root>/cells/<CRC shard>/<cell>.cel` (or the loader's flat-cell fallback) and `<root>/tex/<CRC shard>/<texture>.ptx`. If the PSP manifest is absent, the bootstrap uses the asset-free synthetic renderer fixture; present but invalid packages fail startup. The renderer draws ordinary cell batches, shared static placements, actor meshes, swinging-door meshes, converted sky domes and linear GU fog using cell/weather ranges and colors. Blended cell, placement, actor and door meshes sort back-to-front through a fixed 512-item queue; overflow fails the render and stops the runtime. Sorting uses batch or object centers, so large intersecting meshes may still have artifacts. GU fog and transparency have not been visually checked against inherited rendering. The PSP input-to-activation dispatcher and inherited door actions run through Session; travel-cell arrivals call the shared finishTravel path after each update, with runtime behavior not yet verified. Session gameplay and input are wired through the shared update path but remain runtime-unverified; PSP cell batches use inherited world-time UV animation, and spell/world VFX mesh tracks, UV slides, alpha tracks, flipbooks, baked paths, creature sprays, and magic-effect PTEX overrides now have a PSP renderer path. Spell/world sprite work is capped at 400 quads per frame. Shared `World::preparePlayerMovement` derives movement parameters from stats, inventory load, effects, weather and GMSTs before the collision solver runs. Native character creation and save/load paths are linked; their runtime behavior is unverified. The PSP target links PSPSDK zlib, math and C++ runtime libraries. The PBP packs a stripped bootstrap ELF; keep the standalone ELF/map for local analysis. `make PSP=1 clean` uses the PSPSDK clean rule. The PSP rules emit compiler dependency files (`-MMD -MP`) so shared-header changes rebuild their consumers; build in a fresh `BUILD` directory after changing the build rules themselves.

Verified here: `make -f Makefile.psp PSP=1` returned 0; the bootstrap ELF and PBP were emitted, and the current gameplay archive members compiled with `-Wall -Wextra -Werror`. The linker uses function/data sections and `--gc-sections`; `source/psp/nid_keep.ld` retains PSPSDK import stub and NID sections together so `psp-fixup-imports` succeeds. The current EBOOT enters through `source/psp/main.c`, initializes PSP services, then calls the native GU cell runtime, which starts and updates shared `Session`; the clean converted-world build emitted a 2,385,040-byte EBOOT.PBP (historical build; current `build/psp/EBOOT.PBP` is 2,402,304 bytes and the 2026-12-12 host0 EBOOT.PBP is 2,402,304 bytes (stripped ELF 2,401,944 bytes)). If `manifest.json` is absent, the bootstrap reports that condition and runs only the synthetic renderer fixture. A present but invalid package or failed runtime initialization now reports an error and exits instead of silently showing the fixture. A 2026-12-12 PPSSPP 1.20.4 run of the current EBOOT loaded the converted package and Imperial Prison Ship, completed initial scripts and ran the shared update loop for over 20 seconds. The log reported about 11 emulator FPS and 117 submitted cell batches; visible output remains unverified. Controller input, UI workflows, save/load, rendering correctness, persistence and physical PSP behavior remain unverified. No physical PSP run has occurred.

The bootstrap uses PSP GU clear, a generated 16×16 RGBA8888 checker and indexed triangle via libGU/libGUM, held/pressed/released controller sampling with a configurable radial dead zone, system time, and a bounded file logger at `ms0:/PSP/GAME/MWPSP/logs/boot.log` (256 KiB by default, `MWPSP_LOG_KB` for diagnostic runs). It reports `mallinfo()` arena/used/free values, probes direct user-partition allocation in descending blocks through 32 MiB, and binary-searches the largest currently allocatable `malloc` block. In the current converted-world PPSSPP run, post-session newlib reported a 12,290 KiB arena (12,131 KiB used, 158 KiB free) and a 7,904 KiB largest block; after ship-cell entry, `linearSpaceFree()` reported a 6,736 KiB largest successful allocation request. On PSP this probe can grow the C heap, so the value is not total free linear memory. These are PPSSPP-only values, not PSP hardware measurements. The PSPSDK `pspSdkTotalFreeUserMemSize` call stalled in PPSSPP. At startup it rotates the preceding run to `boot.previous.log`; writes are synchronized only when a diagnostic is emitted, not per frame. The retained normal-profile boot log records converted-world startup, ship-cell entry, view-model load, renderer diagnostics and repeated update-loop frames. No input was injected, and storage persistence remains unverified. Controller input and storage persistence remain unverified. Actual suspend/resume, storage persistence, CPU clock and loader memory behavior remain unverified.

After a converted cell and Session start successfully, `source/psp/main.c` logs a second `mallinfo()` snapshot and calls `pspHeapLargestAllocatableBlock()` for a real allocation probe up to 128 MiB. This distinguishes allocator arena accounting from the largest currently successful `malloc` request. The probe may expand the C heap; collect and report the resulting log before treating it as a stable free-memory measurement. It has not yet been run after the latest change.

`pspRenderViewModel()` draws the inherited animated first-person arm/weapon meshes after the cell's blended queue, using the active camera and the shared actor deformation path. It also evaluates driven weapon tracks and bounded first-person particle sprays. This slice has L2 compile/link evidence only.

The cell renderer also draws non-sprite spell and placed-world VFX meshes, including sampled affine tracks, billboards, alpha/UV tracks, flipbooks and baked vertex paths. It sends blended meshes through the existing bounded depth-sorted queue. Host math check: `g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/psp_effect_render.cpp -o /tmp/mwpsp-effect-render && /tmp/mwpsp-effect-render`. The PSP EBOOT build passes; spell/world particle sprites use the depth-sorted queue with a fixed 400-quad per-frame cap. Creature spray sprites and magic-effect PTEX texture overrides now share the Session texture cache; all VFX appearance and GE cost remain runtime-unverified.

PSP save replacement writes a complete `.tmp` file first. It attempts replacement by rename; if PSP FAT rejects that operation, it moves the old save to `.bak`, installs the completed temporary file, and restores the backup if installation fails. Session startup and save-list scans recover a `.bak` when the primary file is absent. Host regression command: `g++ -DPSP -std=c++11 -Wall -Wextra -Werror -I source tools/test/psp_save_replace.cpp source/mwstate/savemeta.cpp -o /tmp/mwpsp-save-replace && /tmp/mwpsp-save-replace`. This covers recovery and failed-replacement preservation on the host filesystem; actual Memory Stick rename behavior, abrupt power loss, corruption and full-storage handling remain unverified on PSP.

The host manifest validator check compiles the same runtime parser with cJSON and exercises valid, missing, malformed, incompatible, oversized and out-of-range manifests: `gcc -Isource -c source/extern/cjson/cJSON.c -o /tmp/mwpsp-cjson.o && g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/psp_asset_manifest.cpp source/platform/asset_manifest.cpp /tmp/mwpsp-cjson.o -o /tmp/mwpsp-asset-manifest && /tmp/mwpsp-asset-manifest`. Pass a converted data root as an argument to validate its manifest, e.g. `/tmp/mwpsp-asset-manifest /tmp/mwpsp-opening-manifest`.

## Local game data for conversion

The engine bootstrap and source compilation do not need commercial game data. Local conversion does: set `MW3DS_MORROWIND_DIR` to the directory containing `Morrowind.ini` and `Data Files/` in the ignored `.env` file (copy `.env.example` as a starting point), or export that variable in the shell. A shell value takes precedence over `.env`, so each contributor can point at their own legitimate installation. At the time of writing the maintainer's ignored `.env` points at a local Morrowind install; the converter resolves `Morrowind.esm` and `Morrowind.bsa` there. The path is not committed, and the game installation is read as converter input only.

For the partial PSP conversion profile, use a separate output tree: `MW3DS_PROFILE=psp MW3DS_OUT=out/psp/data python3 tools/convert/level.py --max-tex 128`. This emits an MWPSP package manifest, MWC1 cells, PTX1 world textures, a PTX1 global map and detail tiles, and the original GUI as PTX1 (four fonts, 9-slice window frames, item and attribute icons, all menu/HUD textures, menu buttons, title logo, book/scroll art, loading/level-up/birthsign art, `[Font Color]` colours). The PSP profile defaults to a 128-texel texture edge; 256-texel world sets do not fit beside a town cell's geometry and actors (76 of Seyda Neen's 233 textures were deferred, drawn untextured). `--max-tex` can raise the cap to 512 for a deliberately larger package. Bink movies remain omitted, so this is not a complete PSP asset package. Since 2026-12-16 the PSP profile also writes world textures as 8-bit paletted PTX1 format 3 (GE T8 + 256-entry RGBA8888 CLUT, `tools/convert/psptexture.py::encode_indexed`), half the memory of the 16-bit formats so a town cell's whole texture set fits (Seyda Neen `ext_m2_m9`: 2,655 KB, 0 deferred); `tools/convert/palettize.py <data>` re-encodes an older 16-bit package in place (it rewrites only the derived `tex/**/*.ptx`). The runtime still accepts formats 1-3. The PSP runtime requires the manifest and rejects older conversion output without it; regenerate packages after profile changes. The converter reads the local `MW3DS_MORROWIND_DIR` configured in `.env` or the shell. Omit `MW3DS_PROFILE` for the existing 3DS T3X profile.

After a rendering change, run the package/log/screenshot audit (it needs no game data of its own):

```sh
python3 tools/test/psp_render_audit.py --data /tmp/mwpsp-psp128 \
  --log /tmp/mwpsp-town-final/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log \
  --screenshot /tmp/mwpsp-town-final1.png
```

It checks every cell texture file, batch texture index and triangle index, every UI atlas/font/icon/menu file, the runtime's missing-texture/OOM lines and the screenshots; the last run printed `RENDER AUDIT: NO ISSUES FOUND`.

### Camera and clipping regression

The host tests use synthetic vertices and effect tracks.

```sh
g++ -std=c++11 -Wall -Wextra -Werror -Isource -fsanitize=address,undefined tools/test/psp_guard_band.cpp -o /tmp/psp-guard
ASAN_OPTIONS=detect_leaks=0 /tmp/psp-guard
g++ -std=c++11 -Wall -Wextra -Werror -Isource -fsanitize=undefined,float-cast-overflow tools/test/psp_effect_render.cpp -o /tmp/psp_effect_render
/tmp/psp_effect_render
python3 tools/test/psp_render_audit_test.py
```

For a local movement check, use a separate verification build and the 128-texel PSP package.
The following assumes the package is in `out/guard128` and `PPSSPPSDL` is on the path.

```sh
make -j10 -f Makefile.psp PSP=1 BUILD=build/psp-guard-test TARGET=build/psp-guard-test/mwpsp-bootstrap MWPSP_DATA_ROOT=host0:/data MWPSP_START_CELL=ext_m2_m9 MWPSP_CAPTURE_FRAME=1 MWPSP_BOOT_MENU=0 MWPSP_PROFILE=1 MWPSP_AUTOINPUT=1 MWPSP_CHARGEN_DONE=1
run=$(mktemp -d)
mkdir -p "$run/config/ppsspp/PSP/SYSTEM" "$run/share"
ln -s "$PWD/out/guard128" "$run/data"
cp build/psp-guard-test/EBOOT.PBP "$run/"
printf '[CPU]\nCPUSpeed = 333\n[Graphics]\nSoftwareRenderer = True\nInternalResolution = 1\n' > "$run/config/ppsspp/PSP/SYSTEM/ppsspp.ini"
printf '1000\ngoto -11600 -69500\n25000 nub 0.4 0\n' > "$run/mwpsp-input.txt"
touch "$run/mwpsp-force-play.txt"
XDG_CONFIG_HOME="$run/config" XDG_DATA_HOME="$run/share" PPSSPPSDL --graphics=software --root="$run" --no-save-config "$run/EBOOT.PBP"
python3 tools/test/psp_render_audit.py --data "$run/data" --log "$run/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log" --screenshot "$run/mwpsp-frame.ppm" --expect-guard --expect-animation --expect-minimap --expect-hud --expect-music --expect-viewmodel
```

Close PPSSPP after the input sequence finishes. For a shorter stationary turn, use
`1000\n15000 nub 0.4 0\n` as the input. The longer route can reach the default
256 KiB log limit before exit. Use `MWPSP_LOG_KB=512` on a fresh diagnostic build to retain the tail and the crash handler registers.
The guard audit requires clipping and culling activity, full texture bindings and no reported texture
eviction or transparent queue overflow. Inspect captures separately for holes and blending.

For a visual UI/viewmodel run, a verification EBOOT built with `MWPSP_AUTOINPUT=1` also reads `host0:/mwpsp-force-play.txt`: if present, it enables the finished-character menus, draws the weapon (`weaponDrawn`, `vm.action=VM_IDLE`, `sheatheTimer=0`) and logs `psp runtime: force-play file`. This is only for the converted chargen saves used by the renderer tests, never a release path. Keep a long final `autoinput` wait in the script: the harness exits the loop when the script ends, and the inventory/viewmodel capture must finish first. The audit's `--expect-inventory --expect-viewmodel --expect-animation --expect-icons --expect-hud --expect-minimap --expect-chargen --expect-book --expect-splash --expect-door` flags require the matching log lines (`screen 4`, `viewmodel draw: N mesh draws`, `deform`, `ui: item icon page`, `ui: button-word hints`, `hud: ...`, `hud: minimap ...`, `chargen: birthsign art ...`, `stats: attribute and skill icons from icons/k` and `book: art ...`, `loading: splash ...`, and the `chargen door exit -> Seyda Neen`/`travel: Seyda Neen` pair). `--allow-legacy-texture-cap` accepts a 256-texel package for a visual run; the PSP default remains 128. The final strict run above uses the 128 package and no legacy allowances.

For the fog and Tribunal map-note evidence, the verification build also reads `host0:/mwpsp-force-mapnote.txt`: it adds one note at the player's settled position in the current cell (interior notes carry the cell's lowercase name, outdoor notes an empty cell) and logs `map: note marker "…" at x y (cell …)`. The marker draws are logged once as `hud: note markers N` / `map: note markers N`; the interior fog logs `hud: fog 32x32 bilinear` and `map: fog 32x32 bilinear`. These are AUTOINPUT-only (never release/save). The audit flags `--expect-fog` and `--expect-markers` require those lines. The map screen's first open now centres its view on the interior bounds or the player, matching the Square local/world toggle.

For screens without a final controller shortcut, the same verification build reads an optional `host0:/mwpsp-force-screen.txt` and opens `stats`, `birth`, `class list`, `class create`, `magic`, `map`, `journal`, `inventory`, `options`, `levelup`, `book` or `scroll` once after the cell loads. It is excluded from release builds.

For the fog/note captures, start each run with a fresh PPSSPP config directory (`XDG_CONFIG_HOME`/`XDG_DATA_HOME` under `/tmp`): reusing one across a killed instance left a black emulator window while the guest kept running. The `--graphics=vulkan` backend produced the stable windowed captures in this pass.

The final HUD/minimap/chargen evidence run was:

```sh
python3 tools/test/psp_render_audit.py --data /tmp/mwpsp-psp128 \
  --expect-inventory --expect-viewmodel --expect-animation --expect-icons --expect-hud \
  --expect-minimap --expect-chargen --expect-book --expect-splash --expect-door \
  --log /tmp/mwpsp-inv4/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log \
  --log /tmp/mwpsp-hud18/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log \
  --log /tmp/mwpsp-hud19/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log \
  --log /tmp/mwpsp-stats6/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log \
  --log /tmp/mwpsp-birth5/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log \
  --log /tmp/mwpsp-class2/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log \
  --log /tmp/mwpsp-book5/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log \
  --log /tmp/mwpsp-splash1/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log \
  --log /tmp/mwpsp-door128/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log \
  --screenshot /tmp/mwpsp-inv4.png --screenshot /tmp/mwpsp-vm-window.png \
  --screenshot /tmp/mwpsp-hud19.png --screenshot /tmp/mwpsp-title-final5.png \
  --screenshot /tmp/mwpsp-stats6.png --screenshot /tmp/mwpsp-birth5.png \
  --screenshot /tmp/mwpsp-class2.png --screenshot /tmp/mwpsp-magic2.png \
  --screenshot /tmp/mwpsp-options4.png --screenshot /tmp/mwpsp-book5.png \
  --screenshot /tmp/mwpsp-scroll3.png --screenshot /tmp/mwpsp-levelup8.png \
  --screenshot /tmp/mwpsp-classcreate1.png --screenshot /tmp/mwpsp-splash1.png \
  --screenshot /tmp/mwpsp-splash-after.png --screenshot /tmp/mwpsp-door128-splash.png \
  --screenshot /tmp/mwpsp-door128-after.png
# RENDER AUDIT: NO ISSUES FOUND
```

## Fog and Tribunal map note evidence (2026-12-14)

Verification EBOOT (same flags as above):

```sh
make -j8 -f Makefile.psp PSP=1 BUILD=build/psp-capture-ui \
  TARGET=build/psp-capture-ui/mwpsp-bootstrap \
  MWPSP_DATA_ROOT=host0:/data \
  MWPSP_START_CELL=seyda_neen__census_and_excise_office \
  MWPSP_CHARGEN_DONE=1 MWPSP_PROFILE=1 MWPSP_AUTOINPUT=1 \
  MWPSP_LOG_KB=512 MWPSP_BOOT_MENU=0 MWPSP_CAPTURE_FRAME=1
```

The run directory holds `EBOOT.PBP`, a `data` link to `/tmp/mwpsp-psp128`, `mwpsp-input.txt` (`5000` then a long step), `mwpsp-force-play.txt`, `mwpsp-force-mapnote.txt` (`Test note`) and, for the map screen, `mwpsp-force-screen.txt` (`map`). Launch PPSSPP windowed with a fresh `XDG_CONFIG_HOME`/`XDG_DATA_HOME` under `/tmp`; the captures used `--graphics=vulkan`. Activate the game window with a KWin script that matches `resourceClass === "ppssppsdl"`, then take the screenshot with Spectacle (`spectacle -a -b -n -o <png>`) once the log shows `hud: note markers`/`map: note markers`.

Evidence: `/tmp/mwpsp-fog-hud.png`, `/tmp/mwpsp-fog-map.png` (`/tmp/mwpsp-markers-hud.png`, `/tmp/mwpsp-markers-map.png` are copies), and the supplemental outdoor `/tmp/mwpsp-markers-ext-hud.png`, `/tmp/mwpsp-markers-ext-map.png`. Logs under `/tmp/mwpsp-fog-hud-evidence/`, `/tmp/mwpsp-fog-map-evidence/`, `/tmp/mwpsp-fog-ext-evidence/`. The outdoor runs start at `ext_m2_m9`; their logs contain a pre-existing `zfile: inflate failed (-4)` (`Z_MEM_ERROR`) while streaming `ext_m2_m10` (also with no note hook), so they are not part of the strict audit.

The final strict 128-texel fog/marker audit command is the combined run in the STATUS handoff; it adds `--expect-fog --expect-markers` plus the two new logs and screenshots and still prints `RENDER AUDIT: NO ISSUES FOUND`.

Strict `build/psp-ui-release28/EBOOT.PBP` is 2,538,640 bytes; verification `build/psp-capture-ui/EBOOT.PBP` is 2,560,968 bytes. The dialogue window now follows `openmw_dialogue_window.layout` (frame, page + scrollbar, disposition bar, topic list, sGoodbye button); `host0:/mwpsp-force-screen.txt` accepts `dialog` for its capture. Music playback is fixed (the reader gets an already-open descriptor from the game thread; see STATUS), and the HUD draws hit indicators, the hurt flash and the blind fader. The HUD now draws `openmw_hud.layout` at its own pixel sizes (65×12 bars, 36×36 boxes, 65×65 minimap, 27 px crosshair) with `kHudScale = 1.0` in `drawPspHud`; the previous 1.36 enlargement is gone. The verification-only enemy-health-bar pin was removed, so captures show one health bar in normal play.

Strict `build/psp-ui-release27/EBOOT.PBP` is 2,530,736 bytes; verification `build/psp-capture-ui/EBOOT.PBP` is 2,549,304 bytes; the title-menu splash build is 2,548,360 bytes.

The loading splash is verified from a title-menu build:

```sh
make -f Makefile.psp PSP=1 BUILD=build/psp-capture-splash \
  TARGET=build/psp-capture-splash/mwpsp-bootstrap \
  MWPSP_DATA_ROOT=host0:/data MWPSP_START_CELL=seyda_neen__census_and_excise_office \
  MWPSP_CHARGEN_DONE=1 MWPSP_PROFILE=1 MWPSP_AUTOINPUT=1 MWPSP_LOG_KB=512 \
  MWPSP_BOOT_MENU=1 MWPSP_CAPTURE_FRAME=1
```

Run it with `2000 / 300 cross / 300 / 20000` in `mwpsp-input.txt` and capture about 4 s after launch: the log shows `loading: splash splash_bonelord 256x256` while the load runs, and the picture is `/tmp/mwpsp-splash1.png`; `/tmp/mwpsp-splash-after.png` is the same run after the office loaded. The splash art is converted at 256 wide indexed8 by `artassets.py`; reconvert an older package to shrink the 256 KB RGB565 splash files to 66 KB.

Door transitions use the same frame: `MWPSP_AUTOINPUT` builds read `host0:/mwpsp-force-door.txt` and call `playerActivate` on the named reference after the cell loads. On the regenerated default 128-texel package (`/tmp/mwpsp-psp128`, built with `--towns 'Seyda Neen' --interiors office --margin 0 --max-tex 128`), `chargen door exit` produced `door: chargen door exit -> Seyda Neen`, `loading: splash splash_bonelord 256x256` and `travel: Seyda Neen in 5355 ms`; the cell loaded with `texture budget 3712 KB of 4096 KB` and **no near-texture deferrals**. Screenshots are `/tmp/mwpsp-door128-splash.png` and `/tmp/mwpsp-door128-after.png`. The 256-texel legacy package still defers near textures; `--allow-legacy-near-deferral` exists only for that package.

The reading pictures changed representation: `tools/convert/artassets.py` now writes the PSP book/scroll art as a 256-wide indexed8 PTX (66 KB) instead of the 512×256 RGB565 pad (256 KB). Reconvert the local package to pick that up; an older package still opens the reading screen with the plain parchment fallback.

Verified locally against the configured base-game install with an isolated Python environment at `/tmp/mwpsp-convert-py314`. Create it with `python3 -m venv --system-site-packages /tmp/mwpsp-convert-py314 && /tmp/mwpsp-convert-py314/bin/python -m pip install -r requirements.txt`, then run `MW3DS_PROFILE=psp MW3DS_OUT=/tmp/mwpsp-opening-map-20261211 /tmp/mwpsp-convert-py314/bin/python tools/convert/level.py --towns 'Seyda Neen' --interiors office --margin 0 --jobs 1 --max-tex 128`. On 2026-12-11 the 256-texel form emitted 57 MWC1 cells, 2,051 PTX1 textures, 3,595 voice lines and audio/music data, a PSP manifest, and one global map base plus four detail PTX1 files; the package occupied 551 MiB. The 2026-12-13 128-texel form emitted the same cells/assets at 525 MiB and loaded the Seyda Neen cell with 0 missing and no near deferrals. The host runtime validator passed against the output: `gcc -Isource -c source/extern/cjson/cJSON.c -o /tmp/mwpsp-cjson.o && g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/psp_asset_manifest.cpp source/platform/asset_manifest.cpp /tmp/mwpsp-cjson.o -o /tmp/mwpsp-asset-manifest && /tmp/mwpsp-asset-manifest /tmp/mwpsp-opening-map-20261211`. The output contains private converted game data and must not be committed or redistributed. It remains separate from the normal PPSSPP `ms0:` tree; the successful run exposed it via `host0:/data`.

## Converted package PPSSPP run (2026-12-11)

A clean PSP build in `build/psp-host0-final` used:

```sh
make -f Makefile.psp PSP=1 BUILD=build/psp-host0-final \
  TARGET=build/psp-host0-final/mwpsp-bootstrap MWPSP_DATA_ROOT=host0:/data
```

It produced a 2,385,040-byte EBOOT. `/tmp/mwpsp-host0/data` points to the local 551 MiB converted package. PPSSPP 1.20.4 ran offscreen with isolated XDG config and loaded the manifest, 57 cells and game tables; it opened the Imperial Prison Ship (`117 batches`, `82,894` triangles, `3` actors, collision present), completed new-game script startup and then logged update-loop frames for over 20 seconds (about 11 FPS in PPSSPP with the mixer active). A one-time runtime log confirms 117 cell draw groups are submitted each frame. This does not verify that the geometry is visibly correct: the attempted framebuffer capture read the wrong memory and was discarded. The boot log is `/tmp/mwpsp-ppsspp-config/ppsspp/PSP/GAME/MWPSP/logs/boot.log`. The earlier incremental object set had an invalid inventory vector size; a fresh build loaded correctly. The final default now passes the start-cell filename stem, avoiding the earlier lookup warning. The PSP mixer mutex also now starts unlocked; the prior music-stream initialization failure is absent, though audible output has not been verified. PPSSPP frame rate is emulator evidence only, not a PSP performance result. No input was injected, and no UI, save/load or physical-hardware behavior was checked.

## Earlier converted-world startup run (2026-12-12)

A fresh strict build completed with `make -f Makefile.psp PSP=1 BUILD=build/psp-host0-current TARGET=build/psp-host0-current/mwpsp-bootstrap MWPSP_DATA_ROOT=host0:/data`; it emitted a 2,402,304-byte EBOOT.PBP, ELF and map. The converted package is at `/tmp/mwpsp-vfx-run-20261212`; `/tmp/mwpsp-host0/data` points to it. PPSSPP 1.20.4's installed CLI does not list `--root`, so the EBOOT was staged beside `data/` to supply the `host0:/data` root. This earlier launch used an outer `timeout`, which did not reliably close the Flatpak app; use `flatpak kill org.ppsspp.PPSSPP` and verify `flatpak ps` is empty after each run. PPSSPP reported Vulkan failure then GLES fallback and booted the EBOOT. The PSP log confirms the manifest and 57 cells loaded, the Imperial Prison Ship opened with 117 batches, 82,894 triangles, 3 actors and collision, no missing textures, startup scripts completed, and the Session loop ran for more than 20 seconds. Frames were mostly reported at about 11 FPS, with one 7 FPS report. A renderer diagnostic counted 117 draws. At cell entry, `linearSpaceFree()` reported a 6,736 KiB largest successful allocation request; this probe can grow the C heap and is not total free linear memory. The post-session newlib arena was 12,290 KiB with 12,131 KiB used and 158 KiB free, while a separate largest-allocation probe succeeded at 7,904 KiB. `boot.log` is under the PPSSPP profile (`<ppsspp-config>/ppsspp/PSP/GAME/MWPSP/logs/boot.log`); it contains sanitized engine diagnostics only. This earlier capture showed no geometry. A later one-instance PPSSPP run with explicit framebuffer selection now shows a static converted interior (see the current render result below). Controller input, saves, transitions and PSP hardware remain unverified. PPSSPP FPS/memory are emulator-only evidence.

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

`MWPSP_BOOT_MENU` (default 1) boots to the original title menu. Set `MWPSP_BOOT_MENU=0` for a scripted build that must start directly in `MWPSP_START_CELL`, as the door/save verification builds do.

The PSP converter emits the complete original UI theme from the player's own data: `ui/menu.ptx` (title/game menu buttons), `ui/font*.ptx` (Magic Cards/Century Gothic/Daedric, A8-in-T8), `ui/atlas.ptx` (9-slice frame pieces), `ui/icons_*.ptx` (item icons), `ui/keyicons/*.ptx` (attribute/skill/HUD icons), `ui/textures/*.ptx` (all menu/HUD textures) and `art/*.ptx` (logo, book/scroll, loading, level-up, birthsign); the `ui` section goes to `game.json`/`game_ui.json`. Old packages without these files fall back to the port's procedural UI; reconvert after updating the converter. The files are user-converted data and are not committed.

`MWPSP_PROFILE=1` writes `profile update per frame`, `profile sound per frame`, `profile other per frame`, `profile draw per frame` and a `profile state` line each second (plus `profile scripts` whenever a `CharGen*` script's state changes). The counters themselves always run — a handful of clock reads a frame — but the report fills the default 256 KiB boot log in a few minutes, so it is off unless asked for; see `MWPSP_LOG_KB` below for longer runs. Note that `MWPSP_CAPTURE_FRAME` and these flags change `CFLAGS`, so use a dedicated `BUILD` directory.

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

The boot log is capped at 256 KiB by default. The per-second profile report fills that in a few minutes, which can truncate a long scripted route. Raise the cap for a diagnostic build with `MWPSP_LOG_KB=512` (Memory Stick bytes only; the EBOOT and heap are unchanged). Pickup/theft/hide/confiscate breadcrumbs are flushed immediately, and main-thread stack total/free is logged at boot and each second. (A custom exception handler using an extra `ExceptionManagerForKernel` import was removed: PSP firmware rejected that EBOOT with `0x8002013C`.)

Run PPSSPP by invoking the Flatpak binary directly — `flatpak run` sandboxes `/tmp` and cannot see `host0:/data`:

```sh
SDL_VIDEODRIVER=wayland XDG_CONFIG_HOME=/tmp/mwpsp-ppsspp-config XDG_DATA_HOME=/tmp/mwpsp-ppsspp-data \
  /var/lib/flatpak/app/org.ppsspp.PPSSPP/x86_64/stable/active/files/bin/PPSSPPSDL \
  --graphics=opengl --root=/tmp/mwpsp-host0 --log=/tmp/mwpsp-run.log --loglevel=1 --no-save-config \
  /tmp/mwpsp-host0/EBOOT.PBP
```

`/tmp/mwpsp-host0` holds `EBOOT.PBP`, `mwpsp-input.txt` and a `data` link to the converted package. The runtime's own log lands in `$XDG_CONFIG_HOME/ppsspp/PSP/GAME/MWPSP/logs/boot.log`. One instance per verification run; kill it by PID (`pgrep -x PPSSPPSDL`) rather than by pattern, and check it has exited afterwards.


### Texture pack (faster Memory Stick cell loads)

For a converted PSP package, build the optional `tex.pak` (one file, ~21 MB for the 2,073-texture opening package):

```sh
python3 tools/convert/pack_textures.py out/guard128          # writes out/guard128/tex.pak
```

Copy `tex.pak` beside `manifest.json` in the package `data/` directory on the Memory Stick; the runtime uses it when
present and falls back to individual `tex/<shard>/*.ptx` files otherwise. Host test:

```sh
g++ -std=c++11 -Wall -Wextra -Werror -DPSP -Itools/test/psp_texture/stub -Isource \
  tools/test/psp_texture_pack.cpp source/platform/psp_texture.cpp -o /tmp/psp-texpack && /tmp/psp-texpack
```
