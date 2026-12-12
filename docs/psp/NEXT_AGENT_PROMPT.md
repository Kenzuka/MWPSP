# Next agent prompt: finish the PSP opening and performance work

Copy the prompt below to the next agent. The issue-by-issue evidence is in [RUNTIME_ISSUE_TRIAGE.md](RUNTIME_ISSUE_TRIAGE.md); read it before changing code.

---

You are continuing MWPSP, the native PSP port of MW3DS. Read the repository `AGENTS.md`, applicable nested instructions, `docs/psp/STATUS.md`, `docs/psp/RUNTIME_ISSUE_TRIAGE.md`, and the relevant specifications before editing. Preserve upstream gameplay behavior and original user-supplied game data. Do not invent, recolor, replace, or commit game textures/assets. Keep 3DS behavior intact. Start by checking `git status`, current branch/HEAD, and the existing diff; do not overwrite existing work.

## Objective

Finish the Imperial Prison Ship opening so it renders the original scene correctly, runs smoothly, keeps audio and animation in sync, allows reliable PSP control, and matches the original opening flow. Then continue the evidence-led PSP readiness work for rendering, physics/collision, audio, UI/input, memory and lifecycle. Do not call the engine PSP-ready until the required verification gates have evidence.

## Current state and evidence

- Branch: `psp/render-texture-correctness`. Check the live HEAD and worktree before starting; the current changes may be uncommitted.
- PSP cross-build succeeded with strict warnings using:
  `make -f Makefile.psp PSP=1 BUILD=build/psp-host0-renderfix TARGET=build/psp-host0-renderfix/mwpsp-bootstrap MWPSP_DATA_ROOT=host0:/data`
- PTX1 is now v3. PSPSDK `GU_PSM_5650` stores red in bits 0–4 and blue in bits 11–15; PTX v2 had these reversed. This was the cause of the blue/red texture error. The user confirmed Jiub's eyes are now red and his face is upright.
- The user confirmed the hull remains visible at the lower screen edge and the red stripes did not return after enabling `GU_CLIP_PLANES` only around the projected world pass.
- Latest PPSSPP run stayed at 10–11 FPS. Steady frames averaged 94–101 ms: update 18–25 ms, draw submission 34–35 ms, GE sync ~0.02 ms, and vblank/swap ~41 ms. Rare update or vblank stalls reached multiple seconds. The scene had 117 batches, 82,894 triangles, 3 actors and 262 world objects against a budget of 196.
- Stream-underrun count rose during the long frame stalls and stayed flat during several steady periods. The audio/animation desync likely tracks the frame stalls, but the audio path still needs direct profiling.
- The user confirmed the guard still does not walk out of the boat. Logs show the escort package starts and completes near `(87, -39, -105)`; that does not prove visible movement or a WalkForward animation. The user has not yet given a definitive result for movement/camera after closing the guard dialogue.
- The initial name entry is reported as laggy and visually broken. `drawPspNameEntry` currently places 29 targets in a 6-column by 5-row grid; the `DELETE` label can exceed its 49-pixel button. While `wantName` is active, runtime still updates the Session and renders the 3D world beneath the overlay.
- The full raw converter was not runnable in the current Python environment because `miniaudio` is missing. To validate the channel-order fix, the already converted local package (derived from the user's original files) had its 1,853 RGB565 payloads bitfield-swapped and versioned PTX v3; 220 RGBA4444 payloads were preserved. No game data was committed. Do not mistake this for fresh raw conversion.
- PPSSPP was closed after the run. Always verify only one instance is open before launching, and close it after each deliberate run to avoid mixing logs.
- All measured frame rates are PPSSPP results, not PSP hardware results.

## Work order

1. Review the current diff and preserve it. Verify the corrected v3 package/manifest and converter cache behavior; identify a reproducible way to regenerate from the user's original install once the converter dependencies are available. Never commit that data.
2. Profile the update path using existing `g_profParts` counters in `source/mwbase/sessiontypes.hpp`/`session.cpp`; profile draw subpaths, especially actor CPU pose/skin/deformation and 117-batch submission. Find the cause of multi-second update/vblank stalls. Optimize the measured hotspots, not guessed ones. Keep frame pacing, memory limits and world semantics intact.
3. Fix input latency and the name-entry layout. Preserve all supported characters and PSP-only navigation, make labels/buttons fit, make cursor focus visible, and test long names, delete/space/done, repeated presses and camera/movement behavior after dialogue. Decide with evidence whether the world should pause during the name prompt; preserve original chargen script timing.
4. Trace the guard's source NPC/ref, AI escort path, chargen script locals and control enable calls, per-frame position, selected animation group, actor visibility and draw. Restore visible exit movement and `WalkForward` animation. Do not fake-complete the AI package or enable controls early just to hide the failure.
5. After CPU stalls are fixed, profile the PSP audio mixer/stream producer/output schedule and animation clock/pose update. Eliminate underruns and audio/animation drift under steady and stressed frames. Keep audio on the native PSP path.
6. Review physics and collision against inherited MW3DS behavior/specs. Test collision, floor/edge cases, doors and player controls on representative interior/exterior scenes; do not alter gameplay formulas without evidence and regression coverage.
7. Run one coherent PPSSPP verification pass after the grouped fixes, not after every small edit. Record build SHA, package/profile/version, scene, FPS and timing distribution, audio underruns, input results, guard behavior, asset visuals, and memory. Close PPSSPP and verify no process remains. Then use real PSP-2000/3000 hardware for L4/L5 before claiming readiness.

## Acceptance criteria

- Original source assets render with correct colors, UVs/orientation, culling, clipping and depth; no texture replacements or regression stripes.
- The hull remains visible at screen edges; Jiub's original red eyes and face orientation remain correct.
- The guard visibly walks out as in the original sequence; after the conversation the user can move and rotate the camera.
- Name entry is responsive and legible, with correct focus/navigation and reliable type/delete/space/submit behavior.
- Audio and animation remain synchronized without audible underruns or multi-second hitches.
- Frame pacing and memory are measured in representative scenes; emulator performance is not presented as PSP performance.
- Relevant existing tests and required PSP build pass; PPSSPP and physical hardware results are reported separately. No commercial data is committed.
- Diff is reviewed, docs/status updated, unresolved limitations stated, and changes committed only after preserving all pre-existing work.

## Relevant source map

- Rendering and timing: `source/psp/cell_renderer.cpp`, `source/psp/main.c`, `source/mwrender/animation.cpp`, `source/mwrender/npcanimation.cpp`.
- Texture profile: `tools/convert/psptexture.py`, `tools/convert/texencode.py`, `tools/convert/asset_manifest.py`, `source/platform/ptx1_format.hpp`, `source/platform/asset_manifest.cpp`.
- Name UI/input: `source/psp/cell_runtime.cpp` (`drawPspNameEntry`, `moveNameCursor`, `pspCellRuntimeUpdate`), `source/psp/input_game.cpp`.
- Guard/control flow: `source/mwworld/scene.cpp`, `source/mwstate/statemanagerimp.cpp`, `source/mwmechanics/aipackage.cpp`, `source/mwmechanics/aisequence.cpp`, `source/mwscript/controlextensions.cpp`, `source/mwbase/session.cpp`.
- Audio: `source/platform/audio_psp.cpp`, `source/platform/audio_psp.hpp`, `source/psp/cell_runtime.cpp`.
- Movement/collision: `source/mwworld/player.cpp`, `source/mwworld/movementsolver.cpp`, `source/mwworld/scene.cpp`, `source/mwmechanics/formulas.cpp`.

---
