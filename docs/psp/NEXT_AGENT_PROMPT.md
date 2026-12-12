# Next agent prompt: hardware measurement and the rest of the opening

Copy the prompt below to the next agent. The issue-by-issue evidence is in [RUNTIME_ISSUE_TRIAGE.md](RUNTIME_ISSUE_TRIAGE.md); read it before changing code.

---

You are continuing MWPSP, the native PSP port of MW3DS. Read the repository `AGENTS.md`, applicable nested instructions, `docs/psp/STATUS.md`, `docs/psp/RUNTIME_ISSUE_TRIAGE.md`, and the relevant specifications before editing. Preserve upstream gameplay behavior and original user-supplied game data. Do not invent, recolor, replace, or commit game textures/assets. Keep 3DS behavior intact. Start by checking `git status`, current branch/HEAD, and the existing diff; do not overwrite existing work.

## Objective

The opening now runs end to end in PPSSPP under scripted input: Jiub's greeting, the name panel, the guard's script through `EnablePlayerControls`, his tutorial message box, and walking with the nub. The measured CPU bottlenecks were removed (51–54 ms/frame against 94–101 ms before). The next step is **physical PSP measurement**, plus the few PPSSPP checks that are still open (the guard's *visible* walk-out). Do not call the engine PSP-ready until the required verification gates have evidence.

## Current state and evidence

- Branch: `psp/render-texture-correctness`. Check the live HEAD and worktree before starting.
- Strict PSP cross-build (the reference command):
  `make -f Makefile.psp PSP=1 BUILD=build/psp-host0-rel TARGET=build/psp-host0-rel/mwpsp-bootstrap MWPSP_DATA_ROOT=host0:/data`
- Measurement runs need `MWPSP_PROFILE=1`, and scripted runs also need `MWPSP_AUTOINPUT=1` plus a `host0:/mwpsp-input.txt`. Both are documented in `docs/psp/BUILD.md`; neither is in a normal build.
- Steady opening scene in PPSSPP (L3): 46 ms/frame, update ~5.3 ms (world 0.7, player 0.76, scripts 0.3, sound 0.02), draw ~6 ms (cell 0.7, actors 5.2, expand 3.9, deform 0.8), GE sync 0.02 ms, vblank ~36 ms. With the vblank wait removed the same scene runs at 21 ms. PPSSPP's pacing and its JIT say nothing about PSP milliseconds, so hardware numbers are the only basis for the 30 fps goal.
- Fixed and measured: per-frame expansion of the cell's static batches (draw 35 → 6 ms); music-stream submission that blocked the game thread on the mixer's lock (sound 11.5–19 → 0.02 ms); the missing script message-box screen, which had frozen the chargen escort script at its `MenuMode` guard and left `controlsEnabled` false (the player could never move); and a collision query grid so coarse that the body's eight queries were handed 5,100 triangles a frame (now 500, player 4.6 → 0.76 ms), with `tools/test/psp_collision_grid.py` proving the answers unchanged.
- Name entry: redrawn (letters in their own grid with Y/Z on the last row, SPACE/DELETE/DONE as wide buttons, cursor enters the button row) and the 3D scene is skipped while it is up. A scripted run typed and committed a name. Perceived input lag on hardware is still unmeasured.
- PTX1 v3 is visually confirmed (Jiub's eyes red, face upright); the hull stays visible and no stripes returned.
- The guard's script is now traced from the converted data and reaches every state (`CharGenWalkNPC` 0, 5, 10, 20, 30, 40, 50 in the log). Whether his mesh *visibly* walks out is still not confirmed by screenshots.
- Remaining known costs: the player update (~4.5 ms) and actor skinning plus submission (~5.2 ms). The music `fread` is still on the game thread: ~0.02 ms in steady play, a few ms when refilling after a stall.
- PPSSPP shows one 6–8 s `sceDisplayWaitVblankStart` stall after the cell loads (shader compilation). Treat it as an emulator artifact; the scripted harness ignores single frames over 100 ms so runs are not corrupted.
- The full raw converter is still not runnable here (`miniaudio` missing from `/usr/bin/python3`). Do not mistake the repaired package for fresh conversion, and never commit game data.
- One PPSSPP instance per deliberate run, killed by PID (`pgrep -x PPSSPPSDL`), verified closed afterwards. All PPSSPP numbers are L3 only.

## Work order

1. Review the current diff and preserve it. Rebuild the strict default target and confirm it still passes.
2. Take a screenshot series through `CharGenWalkNPC` states 5–50 with the scripted harness to settle R7 (does the guard visibly walk out and turn?). If the mesh does not move while his ref position does, investigate actor draw-side position/visibility for scripts moving a ref during chargen.
3. Boot on PSP-2000/3000 (L4). Record model, firmware, loader, CPU/bus clock, measured frame-time distribution, heap/linear high-water marks, and the same scripted opening. Compare against the PPSSPP split rather than assuming it transfers: the writeback cost of `platformWritebackDataCache` and the GE's own throughput are the two costs PPSSPP cannot show.
4. If hardware shows the music read or actor skinning as dominant, act on that measurement (moving the music `fread` to its own thread is the prepared fix; VFPU work needs a scalar reference and tests first).
5. Continue the evidence-led work after the opening: interior/exterior transitions, doors, save/load, dialogue and inventory flows on hardware, then physics/collision against the inherited specs.
6. Record every run with build SHA, package/profile/version, scene, device, and tool; report L3 and L4/L5 separately.

## Acceptance criteria

- The opening is playable on physical hardware from the ship through the census office with PSP controls alone, including name entry, dialogue, the guard's escort and doors.
- Frame pacing and memory are measured on hardware and reported as L4/L5; emulator numbers are never presented as PSP performance.
- No regression in the fixed items (static-batch cache, audio ring, message boxes, name entry, PTX1 v3 colors, hull clipping).
- Relevant tests and the strict PSP build pass; no commercial data committed; docs updated with measurements and remaining limitations.

## Relevant source map

- Rendering and timing: `source/psp/cell_renderer.cpp` (static-batch cache, `g_pspRenderProfile`), `source/psp/render_profile.hpp`, `source/psp/main.c`.
- Frontend UI/input: `source/psp/cell_runtime.cpp` (`drawPspNameEntry`, `drawPspMessage`, `moveNameCursor`, `pspCellRuntimeUpdate`), `source/psp/input_game.cpp`, `source/psp/autoinput.c`.
- Profiling: `source/mwbase/sessiontypes.hpp`, `source/mwbase/sessionhelpers.hpp`, `source/mwbase/session.cpp`.
- Chargen/control flow: `source/mwstate/statemanagerimp.cpp`, `source/mwscript/controlextensions.cpp`, `source/mwscript/guiextensions.cpp`, `source/mwmechanics/aipackage.cpp`, `source/mwmechanics/aisequence.cpp`.
- Audio: `source/platform/audio_psp.cpp` (lock-free ring, chunked mixing), `source/mwsound/soundmanager_psp.cpp` (`pumpMusic`, `audioUpdate`, `say`/`sayDone`).
- Texture profile: `tools/convert/psptexture.py`, `source/platform/ptx1_format.hpp`, `source/platform/asset_manifest.cpp`.

---
