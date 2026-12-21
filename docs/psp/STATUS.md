# PSP port status

Current snapshot: 2026-12-21. `main` is pushed to `origin` (`Kenzuka/MWPSP`). Baseline upstream MW3DS commit
`73354ee2882c9d628471d826a953aec022e958d1` is tagged `mw3ds-baseline-73354ee`; inherited 3DS source is preserved.
Full build, conversion, test and PPSSPP launch commands are in [BUILD.md](BUILD.md). Open work is in
[BACKLOG.md](BACKLOG.md).

## Verified state

| Level | State | Evidence |
|---|---|---|
| L0 source inspection | PASS | Platform boundaries and ownership notes in [ARCHITECTURE.md](ARCHITECTURE.md), [PORTING_MATRIX.md](PORTING_MATRIX.md), [ASSET_FORMAT.md](ASSET_FORMAT.md). |
| L1 host tests | PASS | PTX1/MWC1 profile, manifest, map, render audit, guard-band clipping, VFX/UV animation, input mapping, texture pack, save replacement, data-path safety and converter helper checks. |
| L2 PSP build | PASS | Strict `-Wall -Wextra -Werror` release and profile builds via `Makefile.psp` (`PSP=1`); release contains zero verification hooks. |
| L3 PPSSPP | PASS for sampled flows | Scripted opening through ship, race/class creation, Census Office, Seyda Neen, dialogue/services, inventory, map, save/load and clean exit; default-level package cells load with 0 missing/deferred textures. PPSSPP timings are emulator-only. |
| L4 physical PSP | NOT RUN / deferred | No hardware attached here; user hardware runs are tracked separately. Do not claim physical validation from PPSSPP. |
| L5 hardware soak | NOT RUN / deferred | No real GE/VRAM/Memory Stick timing or 30-minute soak. |

## Current default package (`out/world`, local only)

- Converted with `MW3DS_PROFILE=psp`, default PSP profile, `--max-tex 128`, 8-bit palettized PTX1 format 3.
- **167 cells** (63 interiors + 104 exteriors), **3,545 objects**, **274 NPCs/creatures**, **632 scripts** (all),
  **581 dialogue topics / 7,544 responses**, **307 journal entries**, 4,029 voice files, 2,619 textures.
- Covers the documented default level: Imperial Prison Ship, Seyda Neen and Balmora interiors (including Census and
  Excise Office, Caius Cosades' house), Arkngthand's six halls (including Weepingbell Hall) and Andrano Ancestral Tomb,
  plus the required exterior cells. Includes quest reward `katana_goldbrand_unique`.
- `tex.pak`: 2,619 textures, 29,500,576 bytes, sha256
  `31e405533aa13331903caf92bb24f34b73c3f858b559fd8d5c8e22a153ac39c3` (superset of the old 57-cell package).
- Package size ~616 MiB (cells 70 MiB, `tex/` 36 MiB, `tex.pak` 29 MiB, `snd/` 341 MiB, `music/` 102 MiB).
- `python3 tools/test/psp_render_audit.py --data out/world`: **RENDER AUDIT: NO ISSUES FOUND**.

### PPSSPP L3 checks on the current code

- Seyda Neen exterior: `ext_m2_m9` 233/233 textures and `ext_m2_m10` 97/97, 0 missing/0 deferred.
- Balmora, Caius Cosades' house: 0 missing/0 deferred, 1 actor, entered cleanly.
- Arkngthand, Weepingbell Hall: 0 missing/0 deferred, 3 actors, 6 doors, entered cleanly.
- Pack-only run (no `tex/` files, only `tex.pak`): both Seyda Neen cells load 0 missing/0 deferred; no-pack fallback
  also loads cleanly.
- Music: 0.25 s synthetic tracks loop continuously for 30 s with `underruns=0`; playlist wraps to next track.
- Seyda Neen walk/turn: 56–60 fps standing/walking in PPSSPP (`CPUSpeed=333` software/OpenGL verification run), with
  compact multi-cell static caches, direct GE actor meshes, GE state caching and zero GE list flushes.
- Opening route verified with controller/scripted input: title → ship → race preview → office → Seyda Neen; opening
  `duties` topic grants journal/package/directions entries and 87 gold; platter pickup/theft lifecycle exercised
  (unwitnessed and witnessed/confiscation) without emulator crash.

## Current build artifacts (staged in `/tmp/mwpsp-psp-import/`)

- `EBOOT.PBP`: 2,593,888 bytes, sha256
  `6adbf1c6b843b4e89d9eacbd365f347279ff1908f9fb66a733e6b7051d6e7934`
- `EBOOT-profile.PBP`: 2,610,144 bytes, sha256
  `efec434cb78245a9f8ae2caa3bd4d6102c2a332686fc63014954670f12d440eb`
- Memory Stick `/run/media/kenzuka/disk/PSP/GAME/MWPSP/` is unmounted; it still holds the older quick 57-cell package
  plus an older EBOOT and must be refreshed from `out/world/` and these EBOOTs when attached. Preserve `saves/` and
  `logs/`.

## Current technical facts to preserve

- **Renderer:** native PSP GU/GUM fixed-function path (`source/psp/main.c`, `cell_renderer.cpp`). 16-bit GE depth;
  explicit `sceGuDepthMask(GU_FALSE)` before clears (`GU_TRUE` masks Z writes off). Inherited near plane 5, fog ranges
  scaled by adaptive view/weather. Decals depth-offset 2, water depth-offset 4. Guard-band clipping in software
  (`guard_band.hpp`) and eye-relative transforms. Compact 12-byte GE vertex cache for current + loaded neighbor cells;
  direct 24-byte GE actor library meshes; cached doors, sea patch and distant terrain cache. Alpha batches sort by
  batch centre, no mipmaps; renderer limits documented in backlog.
- **Adaptive view:** `Session::adaptView` is called each PSP frame; PSP profile has `viewScaleMin 0.25`,
  `viewScaleMax 0.55`, `detailScale 0.6`, `actorViewLimit 3000`, `actorDetailScale 0.45`, `capSteps=false`.
  Hysteresis/backoff prevents view ping-pong.
- **Textures:** default PSP conversion is 128-texel palettized PTX1 format 3 (8-bit indices + 256 RGBA8888 palette).
  Runtime streaming retry is disabled on PSP (`cellTextureStreaming=false`); each cell loads its nearest textures
  within the 6,144 KiB budget and frees on unload. Packed `tex.pak` index avoids per-texture `stat()`/open overhead,
  with `tex/` fallback.
- **Memory:** PSP user heap measured in PPSSPP is about 18 MiB; default package after exterior load uses ~16 MiB.
  Full-world 2,538-cell content does not fit without ESM object/NPC streaming. See [MEMORY_BUDGET.md](MEMORY_BUDGET.md).
- **Audio:** SND1 PCM16 for PSP; game thread opens/validates music descriptors for the reader thread (PSP threads have
  no CWD); reader stack 32 KiB; `pumpMusic()` is called unconditionally each loop and opens the next track after track
  end; `audioUpdate()` checks/restarts a stopped reader and logs bounded starvation messages.
- **Saves:** writes `<save>.tmp`, prefers atomic rename, falls back to `.bak` recovery if PSP FAT overwrite rename fails;
  preserves previous save until success. Host-tested; Memory Stick power-loss/rename remains unverified physically.
- **Controls:** analog nub = look; L/R = forward/back; D-pad = quick keys 1–4 in play; Cross tap = activate / hold =
  attack; Circle tap = cast / hold = sneak; Square = ready; Triangle = jump; Select tap/hold = POV/orbit; START =
  menu; Select+D-pad assigns quick keys in Inventory/Magic. UI badges: `STA`, `SEL`, `NUB`, button glyphs.
- **Verification-only hooks:** `MWPSP_AUTOINPUT=1`, `MWPSP_CAPTURE_FRAME=1`, `MWPSP_PROFILE=1`, `MWPSP_CHARGEN_DONE=1`
  and `host0:/mwpsp-force-*.txt` are compiled out of release. Check the release EBOOT has zero hook strings before
  staging.
- **Full game gap:** full island (2,538 cells, 11,927 objects, 2,675 NPCs, all 2,358 dialogue topics) is not yet
  converted/loadable; weather precipitation, dynamic sky/sun/moon/stars/clouds, carried/per-actor dynamic lights,
  enchantment caustics, werewolf view/claw, full GUI window chrome and remaining quests/interiors outside the default
  package are open. See [BACKLOG.md](BACKLOG.md).
- **L4/L5** remain explicitly set aside until physical hardware is available; never infer hardware timings from
  PPSSPP.
