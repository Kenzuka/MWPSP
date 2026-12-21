## 2026-12-21 content check: default 167-cell level package (PPSSPP verified)

- Converted the documented default level with the current PSP profile (`MW3DS_PROFILE=psp MW3DS_OUT=out/world`,
  max-tex 128, local original data, converter venv `/tmp/mwpsp-venv`) and added `tex.pak` (2,619 textures, 29,500,576
  bytes, sha256 `31e405533aa13331903caf92bb24f34b73c3f858b559fd8d5c8e22a153ac39c3`; superset of the quick package).
  Package size 616 MiB (cells 70 MiB, tex 36 MiB, tex.pak 29 MiB, snd 341 MiB, music 102 MiB, etc.).
- **Contents converted:** 167 cells (63 interiors, 104 exteriors), **3,545 objects**, **274 NPCs/creatures**,
  **632 scripts**, **581 dialogue topics / 7,544 responses**, **307 journal entries**, 4,029 voices; includes all
  Seyda Neen and Balmora interiors, Arkngthand (6 halls including Weepingbell), Andrano Ancestral Tomb and the
  `katana_goldbrand_unique` quest reward. This matches the default level's intended scope: opening + first main-quest
  orders. **It is not the full 2,538-cell / 11,927-object / 2,675-NPC island**; full-world `--world` is not loaded by
  the current heap model (default package already uses ~16 MiB of the ~18 MiB user heap after an exterior load).
- **PPSSPP L3 checks (current EBOOT + tex.pak):**
  - Seyda Neen exterior: both `ext_m2_m9` (233/233 textures, 0 missing/0 deferred) and `ext_m2_m10` (97/97); 60 fps
    emulator standing.
  - `balmora__caius_cosades__house`: 0 missing/0 deferred, 1 actor, 83 batches/10,284 tris, entered cleanly.
  - `arkngthand__weepingbell_hall`: 0 missing/0 deferred, 3 actors, 84 batches/52,315 tris, 6 doors, entered cleanly.
  - Package-only `tex.pak` test (no `tex/` files) loaded both Seyda Neen cells 0 missing/0 deferred; no-pack fallback
    also loads cleanly. Synthetic short music tracks loop continuously with 0 underruns.
  - `python3 tools/test/psp_render_audit.py --data out/world` (all 167 cell files, textures, UI atlases/icons/fonts):
    **RENDER AUDIT: NO ISSUES FOUND**.
- **Staged artifacts in `/tmp/mwpsp-psp-import/` (Memory Stick currently unmounted):**
  - `EBOOT.PBP` 2,593,888 bytes, sha256 `6adbf1c6b843b4e89d9eacbd365f347279ff1908f9fb66a733e6b7051d6e7934`
  - `EBOOT-profile.PBP` 2,610,144 bytes, sha256 `efec434cb78245a9f8ae2caa3bd4d6102c2a332686fc63014954670f12d440eb`
  - `tex.pak` (default-level superset) sha256 `31e405533aa13331903caf92bb24f34b73c3f858b559fd8d5c8e22a153ac39c3`; the
    new default package is at `out/world/` locally. Install EBOOTs + `out/world/*` data when the card is attached.
- **Remaining (not 100% of Morrowind):** full-world cells/objects/NPCs and quests outside the default level need
  larger-world conversion + ESM object/NPC streaming; weather precipitation, dynamic sun/moon/star/cloud sky,
  carried/per-actor dynamic lights, enchantment caustics and Bloodmoon werewolf view are still explicit omissions
  or unconverted art. UI fidelity polish (save/journal/service window chrome) remains. L4/L5 hardware set aside per
  instruction; PPSSPP L3 is the current verification level.

r texture loading (tex.pak) + audio-pending merge (PPSSPP verified; hardware pending)

- **Transition latency root-** (hardware log: `travel: Seyda Neen in 18181 ms`): `cellLoadTextures` first called
  `stat()` on every texture for `textureFileBytes` (243+97 metadata lookups) and then opened each PTX file separately
  (`243 + 97` opens), each 15–50 ms on the Memory Stick. Also `cellLoadTextures` planning used exact sizes.
- **Changes:**
  - `tex.pak` optional archive (`tools/convert/pack_textures.py`, format in `platform/psp_texture_pack.hpp` and
    `ASSET_FORMAT.md`): one open + 16-byte index lookups + aligned PTX payload reads; runtime `TextureCache::tryLoad`
    uses it when present and falls back to the sharded `tex/` files for old packages. `cellLoadTextures` fills
    `cell.textureSizes` from the pack (no `stat`), and the no-pack path acquires/measures while respecting the budget
    and nearest-first order instead of stat-ing every file. `TextureCache` destructor closes/releases the pack index.
  - Converter emits `tex.pak` at the end of PSP level conversion; standalone tool handles existing packages.
  - Host tests: `psp_texture_pack` (pack import, indexed/565 payloads, size lookup, corrupt/missing fallback) PASS;
    existing `psp_texture_import` PASS. PPSSPP: pack-only package with **no `tex/` files** loads ext_m2_m9 233/233
    textures (`0 missing, 0 deferred`, 2,655 KB) and ext_m2_m10 97/97 (`0 missing`, 1,210 KB); texture-load phase
    ~1.95 s vs ~30 s without pack (host/emulator comparison; hardware measurement required). No-pack fallback loaded
    both cells 0 missing/0 deferred as well. Temporary sythetic 0.25 s music tracks looped continuously with 0
    underruns in PPSSPP (track-wrap fix on this branch).
- **Staged build** (Memory Stick unmounted; copy EBOOTs and `tex.pak` together):
  - `EBOOT.PBP` 2,593,888 bytes, sha256 `6adbf1c6b843b4e89d9eacbd365f347279ff1908f9fb66a733e6b7051d6e7934`
  - `EBOOT-profile.PBP` 2,610,144 bytes, sha256 `efec434cb78245a9f8ae2caa3bd4d6102c2a332686fc63014954670f12d440eb`
  - `tex.pak` 22337664 bytes (21,814 KB), sha256 `c7f868a54812208e42cba35e9339708faa6978d2d03412c944c7ae1fda879104`
- Existing package manifest sha256 `fef5525d70466277961012cb62ad08351fdc8bfd2e46e8debef003c77807dbaa` (2073 PTX files).
- **Still open:** hardware L4/L5 measurement of music wrap/underruns and transition time; first-visit cell geometry/
  actors + loading still synchronous (~1.8 s), playability beyond opening/main quest on hardware requires test logs.

 track-wrap starvation fix (PPSSPP verified; hardware pending)

- **Root cause found:** `musicThread` only called `pumpMusic()` when `s_musicFd >= 0`; at track end `closeMusicFile()` clears
  the fd while the last read chunk is still in `s_musicPending`. The gate then skipped `pumpMusic()` forever
  (`fd=-1 left=0 pending=8512 state=0`), so pending blocks were never submitted and the next track was never opened;
  the mixer underran repeatedly after the first track ended. The 32 KiB stack was not the cause (comment corrected).
- **Fix:** call `pumpMusic()` unconditionally each reader iteration; it returns false only when the ring is full or
  nothing is playable, and opens the next track once pending drains. Verified in PPSSPP with temporary 0.25 s synthetic
  SND1 track overrides (all `music_explore_*.snd`): tracks looped continuously for 30 s (`music_explore_1..7` opened
  repeatedly) with `audio: streamed playback underruns=0`; no short-read/missing logs. Hardware L4 pending.
- Host checks expected unchanged; strict PSP release/profile validation follows. Memory Stick was unmounted during this
  pass; new EBOOTs remain staged in `/tmp/mwpsp-psp-import/` until it is attached.

ial controller-text alignment (merged to main)

- Replaced the remaining 3DS/PC/Xbox controller instructions shown by Morrowind's script message boxes on PSP
  (`source/mwscript/interpretercontext.cpp`): hatch "A button" → Cross, movement thumbsticks → nub look + L/R walk,
  menus B → START/D-pad/Cross, journal WHITE → START menu Journal (including the full opening message), weapon X/right
  trigger → Square/Cross, Active Magic Y/right trigger → Circle, rest BLACK → START Rest/Wait (including full bed
  message), captain "Press A" → Cross, combat dagger "A button" → Cross. Full-message replacements come before the
  shorter generic fragments so the closing sentences stay grammatical.
- Fixed the Repair hint's action word "UP/DOWN SELECT" → "UP/DOWN CHOOSE" so it is not rendered as a SELECT badge.
- Verified new PSP strings present in the release ELF; old strings remain only as the left-hand match table entries.
  Host tests PASS (texture profile 6, manifest 3, render audit 2, guard band, effect render, UV animation, gameplay
  input PASS); strict release/profile builds PASS; 0 verification hooks.
- Final EBOOTs: release 2,590,656 bytes `264a1170554a0c056c611dd3d5de11c09bdc5257b962c2a6ae7916a044877e31`;
  profile 2,606,912 bytes `4e6997754b38f1de46a2a3ebbbad0cb23e045b68e9a499956c32703b0db24256`.
- Branch `psp/guard-band-clipping` fast-forwarded into `main` and both pushed per user request; EBOOTs staged in
  `/tmp/mwpsp-psp-import/`. The Memory Stick was unmounted when installation was attempted, so the new tutorial-text
  EBOOTs have **not** been copied to it yet (the stick still has the previous layout build). Hardware L4/L5 remains
  **NOT RUN**.

ent layout + button-badge pass (installed for testing)

- **Movement reworked** (`source/psp/input_game.cpp`; `README.md` control table updated):
  - Analog nub now **always looks/turns the camera** (sensitivity/deadzone/invert from Options → Controls).
  - **L shoulder = forward**, **R shoulder = backward** (PSP has only L/R shoulder buttons; no L2/R2).
  - **D-pad is free in play**: Up/Right/Down/Left = quick keys 1–4; menus keep normal D-pad focus.
  - **Cross tap (<0.25 s)** = activate/use; **Cross hold (≥0.25 s)** = attack/wind-up, release strikes.
  - **Circle tap** = cast selected spell; **Circle hold (0.5 s)** = toggle sneak; **START** = game menu.
  - Square = ready/park weapon, Triangle = jump, Select tap/hold = POV/orbit unchanged.
  - Quick-key assignment moved from L+D-pad to **Select + D-pad** in Inventory/Magic; Quick-key/recharge
    chords use Select+Triangle in Inventory; hints updated.
  - Host test added: `tools/test/psp_input_game.cpp` (+ `tools/test/psp_input_stub/pspctrl.h`): `PSP gameplay input: PASS`.
  - PPSSPP integration check: holding L logged `move=(0.00,1.00)` and moved feet forward with yaw unchanged.
- **Button badge/label fixes** (`source/psp/cell_runtime.cpp`):
  - START/SELECT badges no longer show ambiguous `S`/`s`: wide pills **STA** and **SEL**; new **NUB** badge.
  - Added scaled hint renderer `uiHintScaled`; converted Options footer, Level-up, race, class list/editor, dialogue,
    book, and layout hint lines so Circle/Cross/Square/Triangle/arrows are icons instead of words like "CIRCLE".
  - Replaced literal `O BACK`/`X READY O BACK`/`Cross OK` hints with proper badge tokens.
  - `uiText` now only converts all-uppercase button tokens, so normal mixed-case prose containing words like
    "right"/"down"/"circle" is no longer replaced by button badges. Options → Controls now lists the full new layout.
  - Screenshots verified in PPSSPP: `/tmp/options-controls3.png` (layout+badges), `/tmp/inv-test.png` (icon tiles).
- **Current installed EBOOTs** (strict release/profile builds PASS; host tests incl. new input mapper PASS; 0 hooks):
  - `build/psp/EBOOT.PBP` 2,588,816 bytes, sha256 `729221232803bd9b5b6b8785f8a8b4f8c7d5038cdf6e979fe535577bd567b683`
  - `build/psp-profile/EBOOT.PBP` 2,605,136 bytes, sha256 `89df67542b41e883e9ad09b6f5bfcd51d6acfc93881a758ba3cf61610f4f73b1`
  - Hardware L4/L5 **NOT RUN** for this layout; audio starvation/transition latency remain open as above.

## 2026-12-18 follow-up from the real PSP-3000 log (12:57, 241 KB)

Log copied to `/tmp/psp-logs-new/boot.log` (run of the 3b0feb9 EBOOT, 2026-12-18 12:57; build 11:44:02).
- **No crash in this run:** title → new game ship → Seyda Neen (20.1 s travel) → race screen (now **6–8 meshes / 6 pieces**
  for every race instead of 27/21; preview screenshot verified) → walked to Census & Excise (arrival **9.3 s**) →
  class/birthsign/review → Seyda Neen (18.2 s) → walked around town → game menu → save (`save_001.json` written) →
  load restart → clean exit (`bootstrap clean exit`). The previous walking crash did **not** reproduce; minimap recenter
  and `state:` lines are present and working; uncached VRAM readback shows the minimap correctly. Keep diagnosing if it
  returns.
- **FPS gain confirmed:** exterior now **19–29 fps** at adaptive views 25–55% (was 8–12 fps); GE sync 11–19 ms (was
  40–70 ms), CPU draw ~17–18 ms, update ~3–5 ms, vblank ~9–10 ms. 20 fps target is reached in heavy town scenes and
  25–30 fps in lighter ones. Still borderline for 20 fps sustained and view flips were noisy.
- **Two regressions/defects found in the hardware log and fixed in this build:**
  1. **Fog/view ping-pong:** the PSP Auto logic promoted shortest → middle every second at >=20.5 fps and middle →
     longest at >=19.5 fps, so view toggled every ~1 s (fog pumping). Reworked with hysteresis: drop longest under
     ~20.5 fps, drop middle under ~20.0 fps, only retry a higher tier after the backoff timer **and** >=22–22.5 fps;
     shortest retries middle after its timer and only when >=21.5 fps. `capSteps=false` for PSP (no unused 30/20 cap
     logs; the PSP loop waits vblank).
  2. **Inventory/menu stall:** `SCR_INVENTORY` took **238–245 ms CPU per frame (4 fps, GE 0.05 ms)**. The inventory
     spans icon pages {1, 2, 3, 8}; the 3-slot full-page icon cache (3 × 128 KB RGBA4444) evicted and reloaded a
     128 KB PTX page on every row/frame. Replaced with a 48-slot **32×32 tile cache** (96 KB total): each missing icon
     reads its 16 KB page row span once and stores a 2 KB tile (`pspLoadIconTile`/`pspIconTexture`); icons render
     correctly in PPSSPP (`/tmp/inv-test.png`). Also keeps ~300 KB linear memory free compared to 3 whole pages.
- **Still open from this log:** audio underruns grew to **16,123** after the first track (music stream starved,
  `fd=-1 left=0 pending=8512 state=0`) even with the 32 KiB reader stack — the track-wrap starvation is **not** a stack
  overflow; needs a music reader fix. Cell transitions still 14–20 s (per-file texture open/read). Long frames during
  cell/cache transitions (up to 3.4 s at race preview / minimap / first HUD) and occasional 250 ms spikes remain.
- **Current build:** release `2890474a3a80679c01d53096d1440cb83b4fcbc2b695f869b17d67a62ca08570` (2,587,920 bytes),
  profile `751d1db1d8d3f262b86e6ca1cbb9991371757eb459f982eb2f39f4b1930fbfc0` (2,603,712 bytes). Host checks PASS;
  strict release/profile builds PASS; 0 verification hooks. **L4/L5 re-test pending.**

## 2026-12-18 performance and race-preview pass (physical PSP-3000 log after the 8-12 FPS town report)

Branch `psp/guard-band-clipping`. User report: crash after choosing race and walking toward the first house; low FPS on
real hardware once outside; race changes take seconds. Hardware log copied to `/tmp/psp-logs-2026-12-18/` (run of
`1e8526…`, 2026-12-18 12:18; 65,592 bytes, ends at tick 236.939 s while walking after `script controls: enabled by
CharGenRaceNPC`, no shutdown/crash line). **L1 PASS, L2 PASS, L3 PASS for tested PPSSPP flows; L4/L5 pending on this build.**

### Crash investigation (root cause still unconfirmed; PPSSPP did not reproduce)
- PPSSPP route (`ext_m2_m9`, forced race Nord, then walk to the Census office) runs at 60 fps with 0 crashes; no
  reproducible null/dangling pointer in the pickup or walking paths. The hardware log has no `CRASH:` because the
  exception handler was removed (extra `ExceptionManagerForKernel` import rejected by firmware with `0x8002013C`).
- **Likely memory pressure found and fixed:** `lockedLinearFree` on PSP queues GPU-safe frees in `s_pending`, but the
  PSP main loop never called `linearRetire()` during play (only cell loads/shutdown). Race-preview cycling freed and
  reloaded body pieces/textures, leaking all pending frees until the next cell transition; combined with 1,392 KiB
  linear free on entering Seyda Neen this could exhaust linear memory. `main.c` now calls `pspCellRuntimeRetire()`
  after every frame's `sceGuSync` (drains pending blocks safely once the GE is done). Not proven to be the crash cause.
- **Minimap recenter hardening:** the CPU readback of the 128×128 4444 cache now uses the uncached EDRAM alias
  `0x40000000 | (0x04000000 + kPspMinimapCacheVramOffset)` (the cached alias can return stale lines); each recenter and
  a once-per-second `state: cell … feet … yaw … heap free …` line are logged (with a flush on recenter) so the next
  hardware run shows the exact position/action before a fault. `linearRetire` + these breadcrumbs are the evidence path
  for the remaining crash; no root cause is claimed until the next hardware log.
- **Race preview memory/load fix:** `PlayerBody::rebuild(..., previewOnly=true)` now loads only the head-and-shoulders
  slots visible in the framed race portrait (head, hair, neck, chest, upper arms, clavicles: 6-8 meshes / 6 pieces in
  PPSSPP instead of 27 meshes / 21 pieces); the full body still builds for third person, and leaving the race screen in
  first person frees the preview body as before. Screenshot `/tmp/race-preview.png` shows the preview complete in-frame.
  Hardware timing pending (expected ~3x fewer `.fpm`/texture reads than the 3.3 s frame stalls).

### Real hardware FPS root causes and changes
- **Adaptive view/fog was never run on PSP.** `Session::adaptView()` exists (Old 3DS profile: frame-work view distance
  auto, particle budget, frame cap) and `engine.cpp` calls it, but the PSP loop omitted it, so every exterior frame drew
  the full 7168-unit fog view. `main.c` now calls `pspCellRuntimeAdaptView(update+draw+GE ms, frame ms)` once per frame.
  PSP profile (`source/platform/console.cpp`): `viewScaleMax 0.55`, `viewScaleMin 0.25`, `detailScale 0.6`,
  `actorViewLimit 3000`, `actorDetailScale 0.45`; `Session::adaptView` has a PSP third Auto tier (longest 0.55 →
  middle 0.40 → shortest 0.25) when even the middle is under the 20 fps floor. Fog colours/ranges now scale with
  `fogScale = viewNow() × weatherFogScale()` (as in `rendererDrawWorld`).
- **Inherited batch visibility cutoffs were missing in the PSP renderer.** `CellBatch::maxDist` was parsed but ignored;
  terrain decals (BATCH_DECAL) had no `kTerrainLayerDistance` (4000 × fogScale) cutoff; actor small-mesh detail skip
  (`<60 tris` beyond `1800 × actorDetailScale`) was missing. Implemented in `source/psp/cell_renderer.cpp`:
  `batch.maxDist × fogScale × detailScale`, decal 4000 × fogScale, shared-place cutoff scaled the same way, actor view
  distance min(actorViewLimit, scaled fog), far small actor mesh skip, and a 2-pixel projected-radius cull for static
  non-decal batches. `WorldView` carries `fogScale`; `setupFog` scales fog start/end and weather fog start.
- **Measured culling in PPSSPP profile** (same route, submitted GE draw segments/triangles per frame; full geometry
  before this pass was ~450 draws / 60k tris submitted after earlier caches): forced view 0.4 → **300 draws / 38,028
  tris** (cell 208/26,373; neighbors 0; distant 2/384; actors 42/7,290; doors 8/752; decals 13/1,744; transparent
  22/525). At view 0.55 ~45k tris; hardware expected to auto-drop from 0.55 to 0.40/0.25 under load. Hardware FPS not
  yet measured; **L4/L5 NOT RUN**.
- New profile-only counters/log: `profile submitted per frame: draws … triangles … (cell/neighbor/distant/actors/doors/
  decals/transparent …)`; normal release logs `state:` once/sec.
- Preserved prior renderer work (guard-band clipping, compact caches, direct GE actor layout, texture/draw state cache,
  eye-relative transforms). No mechanics, theft/guard rules, quest conditions or asset formats were disabled.
- **Staged/installed EBOOTs (2026-12-18, copied to `/tmp/mwpsp-psp-import/` and the SD card):**
  - previous build (`3b0feb9`) hashes: `b92e0f3569b9eecc396847f795a0b9aec7105d1033fda4a2c46e71c7a923f90c`,
    `c07b60917b59ccb41f0bfccfc99c742b2be6a848333abd00e9b6c64581384f6c` (tested on hardware 2026-12-18 12:57)
  - current build (after the hardware log follow-up below):
    - `build/psp/EBOOT.PBP` 2,587,920 bytes, sha256 `2890474a3a80679c01d53096d1440cb83b4fcbc2b695f869b17d67a62ca08570`
    - `build/psp-profile/EBOOT.PBP` 2,603,712 bytes, sha256 `751d1db1d8d3f262b86e6ca1cbb9991371757eb459f982eb2f39f4b1930fbfc0`
- **Verified host:** `psp_texture_profile.py` 6 OK, `psp_asset_manifest.py` 3 OK, `psp_render_audit_test.py` 2 OK,
  `psp_guard_band.cpp` PASS, `psp_effect_render.cpp` PASS, `psp_uv_animation.cpp` PASS; release contains 0 verification
  hook strings; strict `-Wall -Wextra -Werror` release+profile build PASS. **L4/L5 hardware test required** for crash,
  FPS, race-change latency, audio underruns and transition latency.

## 2026-12-18 duties dialogue, pickup crash diagnostics, PSP-3000 hardware findings

Follow-up to the guard-band hardware run (`/tmp/guard-hw18/boot.log`, `/tmp/guard-hw18/boot.previous.log`). Branch
`psp/guard-band-clipping`; previous uncommitted renderer optimizations preserved. **L1 PASS, L2 PASS, L3 PASS for the
tested flows; L4/L5 re-test pending on the new diagnostic EBOOT. SD card not modified pending authorization.**

### Opening quest blocked: duties topic (FIXED)
- **Root cause (verified in code and PPSSPP):** `pspDialogueRows()` builds `[services..., topics...]`, but choosing a
  topic passed `rows[s_dialogueFocus - serviceCount]`. The focus already indexes the combined list, so any NPC offering
  a service (Persuasion for every NPC) dispatched the **preceding** row: selecting Morrowind gave Background, so the
  response containing "duties" was never heard and the topic was never learned; selecting duties likewise dispatched
  the wrong topic. Fixed in `source/psp/cell_runtime.cpp` to use the authoritative `dlg.topics[focus - serviceCount]`
  with bounds check and to clamp `s_dialogueFocus` when the row list changes (choices/services). Audited the other
  service/choice/topic focus uses in the dialogue branch; no other offset error found.
- **Verified in PPSSPP with the converted `out/guard128` office (temporary fixture, removed):** greeting Sellus
  Gravius → rows `[Persuasion, Background, Morrowind]`; selecting `Morrowind` at row 2 produced the real Morrowind
  response and learned `duties`; rows then `[Persuasion, Background, duties, Morrowind, Uriel Septim]`; selecting
  `duties` at row 2 produced the real package response: `journal A1_1_FindSpymaster = 1`, `bk_a1_1_caiuspackage = 1`,
  `bk_a1_1_directionscaiuscosades = 1`, `gold_001` 100 → 187 (+87), known topics 0 → 14 (including Balmora, Caius
  Cosades, my trade, Uriel Septim, South Wall and the other AddTopic entries). No character creation or quest script
  was bypassed; the greeting still consumed `chargen statssheet`.

### Crash on picking up the platter (INVESTIGATING — root cause not yet established)
- Hardware report: crash on attempting to pick up what looked like a shield on a bookshelf in the first Census and
  Excise office; converted office has no placed shield; likely `misc_lw_platter` ref 34 at (191,-483,301), owned by
  "a shady smuggler". The hardware 64 KiB log stops before the crash, so there is **no evidence yet** of the faulting PC.
- **Reproduced the lifecycle in PPSSPP with current build** (converted office, temporary fixture removed): `worldPick`
  aiming at the platter returns ref 34; unwitnessed theft logs `theft: ... unseen`, hides 3 ranges (564 saved indices),
  carries 1 platter, bounty 0, no guard dialogue; repeated `playerActivate` is a no-op. Witnessed theft logs `seen by
  chargen door guard`, bounty 650, guard force-greets, the CharGen greeting confiscates the stolen platter (carried 0,
  bounty 0) and repeated activation is a no-op. No crash in PPSSPP (software/OpenGL) in either path.
- **Diagnostics added for the next hardware run**: default release log cap 64 → **256 KiB** with a truncation marker;
  bounded PSP exception handler registered through a local `ExceptionManagerForKernel` import stub
  (`source/psp/exception_stub.S`), logging `pc/ra/sp/cause/badvaddr/status/hi/lo` + all 32 GPRs, flushing and closing
  the log, then showing the PSPSDK crash dump; main-thread stack total/free logged at boot and every second; pickup,
  theft, hide/show and confiscation breadcrumbs (`pickup:`, `theft:`, `hide:`, `show:`, `confiscate:`); `logFlush()`
  after pickup/theft/confiscation so the breadcrumbs reach the Memory Stick before a freeze. Guard-band clipping skips
  zero-area hidden triangles. Hardware stack log from old EBOOT not available; the new boot line reports 256 KiB stack.
- **Next evidence needed:** run the staged diagnostic/release EBOOT, reproduce the pickup, return `logs/boot.log` (and
  `boot.previous.log`). The exception registers/map symbols and the last breadcrumb will identify the fault; no root
  cause is claimed until then.

### Real PSP-3000 hardware findings and work from the log
- Measured on the guard-band EBOOT: Seyda Neen **11–15 FPS** while walking (frame total ~70–105 ms: update 7–20 ms,
  CPU draw 27–36 ms, GE sync 20–41 ms, vblank 6–12 ms); 511/511 static batches cached (1786 KiB, 261 KiB transient
  left); 243/243 town textures bound; office 186/186; ship 108/108. **Not** texture residency: the remaining cost is
  split between CPU submission and GE execution.
- **Audio starvation found in the log:** underruns are 0 through the first track, then start at tick 220.0 s and grow
  by ~43/s (one per output block) forever, exactly the end of the 4,219,200-sample/22,050 Hz track started at 28.6 s
  (191.3 s duration). The reader opens subsequent tracks from inside `pumpMusic()` (two extra stack frames over the
  first open from `musicTakeRequest()`) with a 16 KiB thread stack; on hardware the thread can be killed at the first
  track wrap, leaving the stream active and starving. **Changes:** music reader stack 16 → 32 KiB, `audioUpdate()`
  checks the reader thread status (`STOPPED`/`KILLED`) and restarts it with a fresh playlist generation, bounded
  `audio: music stream starved ...`/status log lines. Plus earlier `audio: music <file> ...` logging; hardware
  underrun count must confirm the fix.
- **Cell transition latency** (hardware `travel: Seyda Neen in 18181 ms`): the log shows `read ext_m2_m9 objects` 260 ms,
  cell geometry/actors ~3 s, then ~10 s loading 243 textures from the Memory Stick (per-file open/read), followed by
  ~4.5 s for the 97 textures of `ext_m2_m10`. Per-texture open/read dominates; a texture archive/pack or async preload
  is the lever (backlog), not a renderer change. Cell loads on PSP remain synchronous under the splash.
- **Renderer optimizations preserved from the prior pass** (uncommitted in worktree, now reviewed/tested): world
  fallback iterates only the camera footprint cells (5.88 vs 25 candidate cells/turn), distant terrain cache never
  overwrites slots still referenced by an unsynced GE list, guard-band clip skips satisfied planes/copies and effect
  frame math guards non-finite values. PPSSPP at fixed town position: draw 7.61 → 6.65 ms; host tests pass; hardware
  measurement of these optimizations is still pending.
- **Boot failures and resolution:** first the local `ExceptionManagerForKernel` import stub had flags/version `0x00010000`
  (PSP firmware rejected it before `main`, PPSSPP tolerated it); changing it to `0x40010000` then produced firmware error
  `0x8002013C` (library/import rejection for the added `ExceptionManagerForKernel` import). Removed the custom exception
  handler and import entirely; the EBOOT now has the same import set as the last working build. Crash-PC registers are no
  longer captured, but the 256 KiB log, truncation marker, immediate pickup/theft/hide/show/confiscate breadcrumb flushes,
  and main-thread stack logging remain. Rebuilt, PPSSPP boot verified, and copied to the SD card (2026-12-18): `build/psp/EBOOT.PBP` sha256
  `1e8526c59d915b850c1f485b44707d5fc29729bdc3b5d75d0f04b7276069e35a`, `build/psp-profile/EBOOT.PBP` sha256
  `314c76e0fa668dfb1e42fbef800cd4c20eca378689d4e414d0b1f4fd96570007` (copied to `/tmp/mwpsp-psp-import/`). Existing
  SD-card files/logs untouched.
- **Verified:** strict PSP release/profile builds; `psp_texture_profile.py` 6 OK; `psp_asset_manifest.py` 3 OK;
  `psp_render_audit_test.py` 2 OK; `psp_guard_band.cpp` guard band PASS; `psp_effect_render.cpp` PASS;
  `psp_uv_animation.cpp` PASS; 0 verification hook strings in release. **Not run:** physical PSP L4/L5 with this
  build; the crash remains unreproduced in PPSSPP and awaits the hardware crash log. Known limits unchanged (alpha
  sorts by batch centre, no mipmaps, shared models expand per placement).

## 2026-12-18 camera turns and pond regression

Follow-up to `0abe749` on `psp/guard-band-clipping`. The renderer now visits only the grid rectangle
covering the eye and the four far corners before generating fallback land and sea. The 5% overscan
and 16-unit margin retain edge coverage. A full distant cache uses transient geometry to protect
vertices still in use by the GE. Clipping skips unaffected side planes and redundant vertex copies.
The effect renderer also handles overflow of a looping animation's frame calculation.

- **L1 PASS.** The synthetic guard test covers the shared water diagonal, walls, single-plane cuts,
  duplicate corners and 2,520 camera orientations. A local comparison of 200,000 triangles with
  `0abe749` matched all output counts and vertex bytes. The effect, UV animation and texture format
  host checks and 13 Python tests passed. See [BUILD.md](BUILD.md#camera-and-clipping-regression).
- **L2 PASS.** Strict release and profile builds produced ELF, map and EBOOT under
  `build/psp-guard-release` and `build/psp-guard-profile`. No capture, autoinput or guard profiler
  strings were found in the release EBOOT. These local builds have not been installed on a PSP.
- **L3 PASS for the sampled scenes.** PPSSPP 1.20.4 software rendering at 480×272 with the emulated
  CPU set to 333 MHz, 57 cells, 128-texel PTX1. The ship, stationary turn, walk through the pond and
  fixed camera passed the guard audit. The walk logged 243/243 and 97/97 textures bound, 511/511
  static batches cached, 261 KiB left for transient draws and no texture eviction. The 64 KiB log
  limit cut off the end of the long walk. The shorter turn and ship logged clean exits.
- **Visual comparison.** A temporary diagnostic build overrode only the render camera after
  `viewCamera` at (-11862, -72523, 89), yaw 0.087 and pitch -0.16 radians. The 8-second capture
  using the `99d3876` renderer had 1,141 pure black pixels in the lower-right ground patch
  (280 ≤ x < 375, 239 ≤ y < 272). Both `0abe749` and the optimized build had zero. The lower
  portion of the latter two captures matched exactly. No camera override ships in either EBOOT.
- **Cost.** At that position, 360 yaw samples averaged 5.88 candidate cells per fallback pass,
  previously 25. At the fixed angle the median of 24 one-second average draw times after warm-up
  fell from 7.61 to 6.65 ms versus `0abe749` in PPSSPP. Both checked 2,417 triangles, clipped 9
  and culled 14,128 per frame. The older renderer with the hole took 3.86 ms in the same test.
- **L4/L5 NOT RUN.** The physical PSP-3000 still needs a repeat walk and camera turn with the
  profile EBOOT, a visual check of banks, walls and foliage, and the resulting `logs/boot.log`.
  Emulator timings cannot establish PSP performance. Transparent batches still sort by centre.

## Handoff 2026-12-17 (guard-band clipping / eye-relative transforms; hardware try build)

Renderer update imported from the second-pass work: triangles that leave the GE 0..4096 XY guard window are clipped in
software to five planes before submission (`source/psp/guard_band.hpp`, model/UV/colour interpolation preserved;
corner duplicates removed), world/model transforms subtract the eye before reaching the GE, profile timers are
compiled out of release builds (triangle checked/clipped/culled counters only when `MWPSP_PROFILE=1`), and the render
audit expects guard evidence. Host tests PASS: `psp_texture_profile.py` 6 OK, `psp_asset_manifest.py` 3 OK,
`psp_render_audit_test.py` 2 OK, `tools/test/psp_guard_band` compiled with `-Wall -Wextra -Werror` prints
`PSP guard band: PASS`; strict release/profile PSP builds PASS, 0 verification hooks in release. EBOOTs installed on
the Memory Stick for the user's physical PSP-3000 test. L4/L5 hardware validation remains pending.

## Handoff 2026-12-17 (texture popping while walking; water depth bias)

User report after the renderer scan: textures constantly change/pop and seem to vanish while walking or turning near
the village pond; pond water can appear half-visible or missing. **L1 PASS, L2 PASS, L3 PPSSPP verified; L4/L5 PSP
re-test pending with the new EBOOT.**

Root causes fixed
- **Runtime texture streaming was enabled on PSP** (`source/platform/console.cpp`: `p.cellTextureStreaming = true`).
  Every 0.5 s `World::retryMissingTextures` planned a new nearest-texture set, let go textures of cells past
  `kExteriorFogStart` and of slots beyond the per-cell budget, drew those batches in vertex colours in the meantime,
  and read up to 320 KB per pass back during play. That is exactly the "textures change/pop/disappear as I walk"
  symptom: whole surfaces dropped to flat colour and came back in chunks, and the code's own warning notes that
  reading textures while the GE has palettes bound corrupts palettes in PPSSPP. Runtime streaming is now disabled on
  PSP (`cellTextureStreaming = false`). Cells still load with the 6144 KB budget and choose their nearest textures at
  load time (Seyda Neen cells: ext_m2_m9 243/243, ext_m2_m10 97/97, 0 missing/0 deferred); leaving a cell frees its
  textures and `streamExterior`'s explicit `releaseCellTextures` fallback remains for memory pressure. PPSSPP
  ship→town/pond runs now log zero `tex: N let go` passes, textures stay bound and the 2-cell town holds 60 fps.
- **Water depth bias for the 16-bit GE depth buffer**: loaded-cell water and the exterior sea fallback are drawn with
  `sceGuDepthOffset(4)` (reset to 0 after each water draw). On a 16-bit depth buffer the far half of a shallow pond is
  within a few depth steps of the lake bed and z-fights with it as the camera turns, making the lake look half
  visible; the small bias keeps the water surface in front of the bed without letting it climb banks/rocks. Also
  `drawBatch`'s expanded path now calls `setModelIdentity()` before drawing, matching the compact path and keeping
  stale model matrices out of non-cached draws.
- Removed all temporary investigation hooks/build flags (teleport, water debug, depth test, sequence capture); strict
  release + profile builds pass and release contains 0 verification hook strings.

Verified
- `python3 tools/test/psp_texture_profile.py` 6 OK; `python3 tools/test/psp_asset_manifest.py` 3 OK; strict PSP
  release/profile builds pass.
- PPSSPP 1.20.4, 57-cell 128-texel palette package (`CPUSpeed=333`): ship→town walk and 25 s turn hold 59–60 fps;
  `profile draw per frame`: cell ~0.55–0.72 ms, shared ~0.9 ms, actors ~1.1 ms, doors 0.04 ms, transparent ~0.6 ms,
  expand ~0.5 ms, state ~1.2–1.4 ms, GE list flushes 0.0; no `tex: let go/read` passes in the log.
- New EBOOTs staged in `/tmp/mwpsp-psp-import/` and installed on the Memory Stick (hashes reported in handoff).

**Still hardware-blocked**: L4/L5 on the PSP-3000 needs the user to run the new EBOOT and return `logs/boot.log`
(texture streaming no longer runs, water depth bias, `GU_FALSE` depth clear). Known limits unchanged: alpha-blended
batch sorting by centre, no mipmaps, shared models still expanded per placement.

## Handoff 2026-12-17 (renderer bug/optimization scan; PSP see-through / water half-visible / popping root cause)

User report on the PSP-3000: seeing through walls/textures when close, lake water half visible then fully visible when
turning, textures constantly changing/popping while walking. **L1 PASS, L2 PASS, L3 PPSSPP re-checked; L4/L5 hardware
re-test pending on the newly built EBOOT.**

Root causes and fixes
- **Depth buffer was never cleared on real hardware**: `main.c` called `sceGuDepthMask(GU_TRUE)` before
  `sceGuClear(GU_DEPTH_BUFFER_BIT)`. PSPSDK defines `GU_TRUE(1)` as **mask Z writes off** and `GU_FALSE(0)` as enable
  (`pspgu.h`; samples use `GU_TRUE` to disable, `GU_FALSE` to restore). PPSSPP's clear ignores the mask, so it looked
  fine there, while on the PSP the previous frame's depth stayed and blocked new geometry — exactly the see-through
  walls, half-vanishing water and texture popping while moving/turning (the old `096d9e5` comment assumed the
  opposite value). All depth clears now set `sceGuDepthMask(GU_FALSE)` first: frame loop and init (`main.c`), view
  model clear, local map, and minimap cache (`cell_renderer.cpp`). `GU_FALSE` is also what `setDrawState` uses when it
  wants depth writes on.
- **Near plane had been raised 5 → 20** in the previous scan attempt; that clipped nearby walls/clutter and made
  textures see-through close up. Reverted to the inherited 5-unit near plane (`cell_runtime.cpp`). The
  `sceGuDepthOffset(2)` terrain-decal bias and the 16-bit depth note remain.
- **Clamped-texture UV shift** (previous P2-0 code): integer repeat shift now only applies to REPEAT batches; 125 static
  `BATCH_CLAMP` foliage/flags keep exact UVs.
- **State cache correctness**: untextured batches reset the texture cache fully (previously left stale format/CLUT and
  drew black/rainbow geometry); `invalidateGuState()` at direct-state boundaries; `s_drawCache` tracks blend/depth/
  alpha/cull; profile logs `GE list flushes` (0.0/frame in the 2-cell town, so the 64 KiB list is not split).
- **Other scan fixes**: actor interior floor uses the cell's non-sky interior flag; transparent queue overflow skips a
  blended draw instead of aborting the frame; `effect_render.hpp` frame math uses float (no soft-float `double`);
  `isSpriteVertices` compares `uintptr_t`; theme font drawing chunks at 128 glyph quads (never exceeds the GE list for
  long strings); HUD effects reuse a static vector instead of allocating every frame.

Performance work from the scan (all verified in PPSSPP 56-60 fps; profile draw total ~4–6 ms/frame)
- **Sea fallback**: one persistent 8x8-tile GE vertex patch per visible unloaded cell, drawn with a translation model
  matrix; only the 256 vertex colours update when the water colour changes (was rebuilding/expanding ~5,888 float
  vertices and 23 batches every frame). Keeps the no-water-frame scroll path too. BSS `s_seaVertices` removed.
- **Distant-land terrain**: compact 12-byte GE cache per (gx,gy) cell (s16 positions, RGBA4444, model matrix from the
  batch's posOffset/posScale), invalidated on cell/light/camera-centre change; was ~1,700 float-expanded vertices per
  frame. Aligned `alignas(64)`.
- **Door meshes**: compact object-space caches with per-door box matrix composed with `doorTransform` each frame;
  opaque/alpha-tested/decal batches cached, blended fallback. Profile `doors` **0.86 ms → 0.04 ms**.
- **Local map/minimap**: cell loop uses direct compact cached batches with one cell matrix instead of per-batch matrix
  uploads; minimap extent 1536→2048 world units and slack 224→480 (fewer re-renders, same ~16 units/texel); cache
  render **1.68 ms → ~0.55 ms** in PPSSPP (the second sync is still required for VRAM readback; no-sync list reuse
  was tried and reverted because `gu_list` is a single buffer that the GE may still read).
- **Expand** dropped from ~1.9–2.1 ms to **~0.5 ms** per frame in the 2-cell town; remaining transient work is sky,
  scrolling/non-static batches and view-model pieces.
- **GE state/texture caching**: consecutive batches by texture skip image/CLUT/mode/wrap, UV affine changes are cached,
  blend/depth/alpha/cull changes are cached. `gu_list` remains 64 KiB with 0 flushes/frame.

Verified in PPSSPP 1.20.4 on `/tmp/mwpsp-psp128` (57 cells, 128-texel palettized, 333 MHz profile): Seyda Neen
walk/rotation 56–60 fps; `profile draw per frame`: cell ~0.15 ms, shared ~1.0–1.5 ms, actors ~1.1 ms, doors ~0.04 ms,
transparent ~0.4–0.7 ms, expand ~0.5 ms, state ~1.5 ms, GE list flushes 0.0; office 60 fps; screenshots
`/tmp/ui-final-scan.png` and `/tmp/ui-txtdbg.png` (HUD text present), minimap/doors terrain verified.
Host tests PASS (`psp_texture_profile.py` 6 OK, `psp_asset_manifest.py` 3 OK); strict release/profile builds with
`-Wall -Wextra -Werror`; 0 verification-hook strings in release.

Known remaining / not covered: alpha-blended foliage still sorted by batch centre (large batches can swap overlap
order when the camera moves), no mipmaps (distance shimmer), shared models (Solstheim pines) still expand per
placement, and physical PSP-3000 L4/L5 (depth-clear fix, GE timing/VRAM/cache) must be run by the user on the new
EBOOT and boot log returned. Backlog entries updated.

## Handoff 2026-12-17 (PSP-3000 log inspected; GE state caching, clamp UV fix, decal depth bias, near plane 20)

**L1 PASS, L2 PASS, L3 PPSSPP verified; L4 hardware read from user's Memory Stick log (old EBOOT), L4/L5 re-test pending on the newly installed build.**

- **User PSP-3000 log** (`/run/media/kenzuka/disk/PSP/GAME/MWPSP/logs/boot.log`, 49 KB, copied to `/tmp/psp-hw-logs2/`)
  was from the **previous EBOOT** (sha256 `d4feada8…`, before P2-0; the 2-cell town cached only 203/336 batches
  at the 1.5 MB float limit). That run: title **60 fps**; Seyda Neen **5–9 fps** while walking/rotating (16–17 fps
  standing; frame 130–185 ms; draw 105–165 ms CPU, GE 0.05 ms, update 9–15 ms), `ext_m2_m9`/`ext_m2_m10` both
  0 missing / 0 deferred, all 243/243 and 97/97 textures bound. The new P2-0 EBOOT (compact 12-byte 2-cell cache +
  direct actors) is now installed on the stick: `EBOOT.PBP` sha256 `d0261d5c…`, `EBOOT-profile.PBP` sha256
  `c5a289d6…` (sync done).
- **GE state caching** (`source/psp/cell_renderer.cpp`): `setTextureState` skips repeated texture/CLUT/mode/wrap
  loads (drawOrder runs by texture), `setTexTransform` caches `sceGuTexScale`/`sceGuTexOffset`, and `setDrawState`
  caches blend/depth-mask/depth-func/alpha-test/cull state (`invalidateGuState()` at every entry/tail that issues
  direct GE state). The 64 KiB GE command list stays within one list in the 2-cell town: profile shows **GE list
  flushes 0.0/frame** (new `GE list flushes` field in the profile draw line; `g_pspDrawListFlushes` counted in
  `pspFlushDrawList`), so there are no mid-frame GE syncs. Un-textured batches now reset the texture cache fully
  (a first cut left stale state and produced black/rainbow textures; fixed and verified).
- **Clamped-texture UV fix**: the P2-0 compact cache's per-batch integer repeat shift is now applied only to
  `REPEAT` batches; `BATCH_CLAMP` foliage/flags keep their exact range (125 static clamp batches in the package;
  shifting them sampled the opposite border).
- **Decal depth bias**: terrain overlays (coplanar with base terrain) draw with `sceGuDepthOffset(2)` and reset to 0
  after the decal passes (also reset at frame setup); this keeps overlays passing `GU_GEQUAL` despite the PSP's
  16-bit depth interpolation rounding as the camera moves. Offset 1024 visibly overdraws terrain (tested via a
  temporary host override, removed); 2/4 produce the same image as 0 in PPSSPP.
- **Near plane 5 → 20** for the world pass (`cell_runtime.cpp`; player collision radius is 28; the view-model has its
  own near plane). The GE depth buffer is 16 bits even with the 32-bit colour buffer, so 4× the depth precision
  reduces far z-fighting/popping. Verified in PPSSPP town/office screenshots (no near clipping at the tested views).

PPSSPP measurements (current 57-cell package): town walking **56–60 fps**, `profile draw per frame` total ≈5–7 ms
(cell 0.15 ms, shared 1.6 ms, actors 1.1 ms, doors 0.85 ms, transparent 1.2 ms, expand 1.9 ms, state 1.6 ms),
GE list flushes 0.0; office **60 fps** (~3.5 ms draw), expand 0.86 ms. Hardware-like PPSSPP config (480×272 native
`InternalResolution=1`, `HighQualityDepth=0`, no anisotropy, `FastMemoryAccess=False`, `-i` interpreter, 333 MHz)
itself still runs 57–60 fps because the host CPU is much faster than a 333 MHz PSP; it is not a PSP hardware timing
substitute. Host tests PASS: `psp_texture_profile.py` (6 OK), `psp_asset_manifest.py` (3 OK); release/profile EBOOTs
built strict; 0 verification-hook strings in release. PPSSPP left at the title screen with the new release build.

Remaining: user to run the newly installed EBOOT on the PSP-3000 and return `logs/boot.log` (especially `frames/s`,
`frame ms`, `profile` if profile EBOOT, `GE list flushes`); if texture popping persists, capture whether it is
terrain overlays, blended foliage sorting, or distance shimmer (no mipmaps) on hardware. Physical L4/L5 validation
and any further PSP-specific measurements remain pending; PPSSPP is not hardware evidence.

## Handoff 2026-12-17 (P2-0 compact multi-cell static cache + direct actor draw; minimap across cells)

**L1 PASS, L2 PASS, L3 PPSSPP verified; physical PSP L4/L5 NOT RUN.** Files changed:
`source/psp/cell_renderer.cpp`, `source/mwrender/animation.cpp` / `.hpp`, `source/mwrender/npcanimation.cpp`,
`source/mwworld/scene.cpp`, new `source/platform/psp_light.hpp`.

- **Compact multi-cell static cache** (`CellCache`/`CachedBatch`): caches the current cell plus up to 3 loaded exterior
  neighbours as 12-byte GE vertices (`u16` nonnegative UV, `u16` RGBA4444, `s16` position quantised over a per-cell
  box). UVs are baked per batch to a nonnegative range with an integer repeat shift; a per-batch affine
  `sceGuTexScale`/`sceGuTexOffset` reconstructs repeat coordinates (this avoids relying on signed/negative
  coordinates in the 16-bit path). Per-cell box transform goes in `GU_MODEL`; GUM matrices are flushed once per frame
  (`sceGumUpdateMatrix`) and draws use `sceGuDrawArray` with explicit `sceGuSetMatrix`; `drawBatch`/`drawCompactBatch`
  restore identity. Blended cached batches still sort through the transparent queue and draw via the cached path
  (tint comparison by value, not pointer). Cache invalidated cleanly if a single dynamic batch cannot fit.
  `kStaticGeometryLimit = kFrameGeometryBytes - 128 KB`. Measured 501/501 batches in two Seyda Neen cells =
  **1,643 KB**, 404 KB left for transient draws.
- **Direct actor library draw**: `ActorMesh::geLayout` (PSP): `readBatchBuffers` converts library meshes to the GE's
  24-byte order (UV, RGBA8888, float x/y/z), flips V once, applies interior floor + shared c^(1/2) lift + placement
  tint (shared `pspLiftLightByte` / `kPspInteriorMinVertexLight` in `source/platform/psp_light.hpp`). `drawActors` and
  `PlayerBody` draw these with a per-mesh `GU_MODEL` matrix; skinned/morph CPU updates write positions at offset 12
  (`m.geLayout`). Blended/fading library meshes defer and expand through a fallback; fp pieces (race preview / view
  model / human third-person) keep the inherited layout.
- **Minimap across cells**: `pspRenderLocalMapRect` draws loaded exterior neighbours and the current cell (current
  last), so the cached HUD minimap shows the neighbour half near cell borders.

Measured in PPSSPP 1.20.4 on `/tmp/mwpsp-psp128` (57 cells, 128-texel palettized, 333 MHz profile): Seyda Neen walk
`goto -11600 -69500`: **56-60 frames/s**, `cell 0.1-0.9 ms`, `shared 1.0-1.9 ms`, `actors 0.0-1.4 ms`, `expand
1.9-2.1 ms`, **0 flushes**, 1 cache build on transition (was 9-20 fps, expand 25-98 ms). Office interior: 60 fps,
expand 0.87 ms. Screenshots: `/tmp/ui-remap.png` (spawn), `/tmp/ui-remap-walk.png` (town), `/tmp/ui-office-new.png`
(interior + direct NPC), `/tmp/ui-race-new.png` (race preview), minimap `/tmp/mm-fix.png`. Release title boots
(`/tmp/ui-release-play.png`). Host tests `psp_texture_profile.py` (6 OK) and `psp_asset_manifest.py` (3 OK) PASS;
release/profile EBOOTs build with `-Wall -Wextra -Werror`, 0 verification hook strings.

Known limitations / follow-up: RGBA4444 is 4 bits a channel (subtle banding vs the float path; 12 bytes needed to
fit both town cells in the 2 MB arena); compact cache caps at 4 loaded cells — further loaded neighbours fall back
to the float path; actor blended/fading fallback expands through CPU; viewmodel/PlayerBody fp pieces still expand.
Physical PSP-3000 validation (GE timing/VRAM/D-cache, L4/L5) remains BLOCKED (no hardware here).

## Handoff 2026-12-16 (fourth PPSSPP pass: upright world/face UVs, exterior light lift; shadowed-triangle and popping report)

User feedback on the previous pass: the shadowed triangle is still there (screenshot of the Seyda Neen dock and the
stone retaining wall); "graphics still pop up when I walk, not a solid rendering" (video of walking along those
walls: big dark/light triangular facets sliding over walls and ground as the camera moves); and the character's face
during character creation is upside down (mouth up, eyes down). **L2 PASS; L3 PPSSPP re-checked; L4/L5 NOT RUN.**

Root causes and fixes (`source/psp/cell_renderer.cpp`)
- **Upside-down textures everywhere; the race preview face** (V convention): the converters flip every NIF UV from
  DirectX's V (0 = top) to the 3DS PICA's (0 = bottom): `convert_cell.py` (cells, terrain, water, sky, doors, shared
  models), `actors.py` (NPC/creature libraries) and `firstperson.py` (first-person and third-person race/body pieces).
  The PSP GE samples V=0 at the top row of the stored picture, as the UI's quads do (`pspDrawUiPiece`). The previous
  R8 fix flipped only actor head meshes that had talk/blink morphs (`flipHeadUvV`), so Jiub's face was upright while
  every other converted surface was sampled V-mirrored — invisible on symmetric stone/wood/terrain, obvious on
  faces. The third-person race/head pieces come from the first-person format, which has no talk/blink ranges, so the
  workaround skipped them: the preview face was upside down. Now `drawBatch` flips V for **all converted geometry**
  (cells, terrain, sky, water, doors, shared models, actor and view-model pieces; `buildStaticCache` bakes the flip)
  and leaves runtime-made quads (particle/effect sprites in `s_spriteVertices`/`s_sortedSpriteVertices`, the sea
  tiles in `s_seaVertices`) in the GE's convention; `flipHeadUvV` is removed. Scroll/flipbook offsets are added before
  the flip, so they stay consistent with the 3DS mapping. Runtime-only: no package reconversion needed.
  Verified: race screen Redguard male and Dark Elf female (`/tmp/ui-race-flip2.png`, `/tmp/ui-race-female.png`: eyes
  above nose/mouth, hair/clothes right way up), first-person hand + iron dagger (`/tmp/ui-weapon-ready.png`), office
  interior scroll/tapestries, exterior stone wall.
- **Exterior "shadowed triangles" / facets popping while walking** (baked light contrast): the NIFs paint strong
  vertex-colour shading (e.g. `Ex_common_balcony_01` 0.11 at the foot of a wall to 0.83 at the top) and the converter
  bakes `vcol * (ambient + sun * n.l)` in gamma space; raw, the dark corners of large low-poly triangles collapse to
  near black (16/255) against 255, so as the camera moves the facets slide and flicker (video frames: the wall at
  `(-11000,-72300)` flips between bright and a huge dark triangle between frames; same on the terrain slopes). The
  previous pass applied the c^(1/2) light lift to interior cells only. Now every cell's baked vertex light goes
  through the LUT (interior floor clamp first, then lift) **before** the hour's tint, the side light and the lamps:
  daylight contrast compresses as OpenMW's linear->sRGB output does (16 -> 64, 255 stays 255; with the 0.66 land
  tint: 42..168 instead of 11..168), the sky dome's white base is unchanged (weather tint applied after), and the
  night's land tint still darkens afterwards. Verified: the office-exit retaining wall that was dark-faceted in the
  video is evenly lit (`/tmp/ui-office-exit.png`), the town view is solid (`/tmp/ui-town-look.png`,
  `/tmp/ui-ext-flip.png`), interiors unchanged in brightness (office mean 33.3 vs 32.8).

Verified in PPSSPP on the 57-cell 128-texel palettized package (`/tmp/mwpsp-psp128`): 2-cell town still ~1 MB heap
free, 0 missing / 0 deferred, no `no block` / failed icon pages; race screens, office interior, exterior spawn, office
door exit, weapon-ready view. Not re-run: ship hold + chargen travel with this build, full 30-minute soak, physical
PSP L4/L5.

Known remaining: walking in the 2-cell town still re-expands the town's 130 over-limit batches and all of the
neighbour cell's batches each frame (PPSSPP `expand` 25-98 ms, 10-20 fps while walking; P2-0 in BACKLOG); the local
minimap cache renders only the current cell, so near the border the part of the map over the neighbour is black until
crossing; no physical PSP run of this pass. Staged at `/tmp/mwpsp-psp-import/`: `EBOOT.PBP` release 2,552,736 B sha256
`d4feada856923aa0a743c760876b15edd93e0d6afc91770b2e8c3058d66de7a7`, `EBOOT-profile.PBP` 2,564,832 B sha256
`8944b0e5d41f60c699057d1796bf5c3a778a6d888bdc3d3cacdcd36ee12e9d03` (0 verification-hook strings in either). The
Memory Stick was not mounted.

## Handoff 2026-12-16 (third PPSSPP pass: in-game menus reachable, palettized textures, interior lighting, race preview, 2 cells fit)

User feedback from another PPSSPP play session: (1) the stats menu cannot be opened in play, and all menus should be
reachable; (2) textures still pop/disappear while walking; (3) the strange black triangle "shadow" on walls is still
there; (4) the character is not visible during customization. **L2 PASS; L3 PPSSPP re-checked; L4/L5 NOT RUN.**

Root causes and fixes
- **All in-game menus reachable** (`source/psp/cell_runtime.cpp`): the 3DS opens Items / Magic / Journal / Map / Stats /
  Rest from the touch HUD (`mwgui/hud.cpp`), which the PSP has no screen for; the PSP game menu only offered
  Return/New/Save/Load/Options/Quit, and Stats/Journal/Map/Magic had no way in at all (only force-screen). The in-game
  game menu is now two columns of six: left = Items, Magic, Journal, Map, Stats, Rest with the 3DS's enabling rules
  (`w.menusEnabled` bits, `!journal.empty()`, `restEnabled()`); right = Return, Save, Load, Options, New, Quit. Up/down
  moves in a column, left/right changes column, CROSS SELECT / CIRCLE RETURN hints at the foot. Screens opened from the menu return
  to it (`s_hubBack`), the rest screen closes the menu first so `openRest`'s refusal notice shows on the HUD. Verified
  with scripted PPSSPP runs: Items (inventory), Magic, Map, Stats and Rest opened from the menu (`menu: opened screen
  4/19/20/6/..`), screenshots `/tmp/ui-items-menu.png`, `/tmp/ui-map-menu.png`, `/tmp/ui-stats-menu2.png`,
  `/tmp/ui-magic-menu.png`, `/tmp/ui-rest-menu2.png`.
- **Texel formats halve the town's texture bytes** (`tools/convert/textures.py`, `tools/convert/texencode.py`): the PSP
  profile now encodes world textures as PTX1 format 3 (8-bit indices + 256-entry RGBA8888 palette, the GE's T8+CLUT)
  instead of 16-bit RGB565/RGBA4444; `PSP_ENCODE_VERSION` is 4 so an old cache re-encodes. `palettize.py` still
  converts existing packages in place. Seyda Neen `ext_m2_m9`: **4,844 KB -> 2,655 KB**, 0 missing / 0 deferred
  (was 67 deferred, 1,377 KB short); the ship 2,115 -> 1,165 KB; the neighbour `ext_m2_m10` 1,210 KB. No texture is
  deferred or dropped in the town now, so nothing is evicted/re-read as the player walks (the popping). The host test
  `tools/test/psp_texture_profile.py` gained indexed-format tests (L1 PASS, 6 tests).
- **Interior lighting** (`source/psp/cell_renderer.cpp`): the converter bakes the cell ambient+sun into gamma-space
  bytes multiplied by the NIF's own dark vertex colours; OpenMW renders lighting in linear RGB and encodes to sRGB,
  and the 3DS shader applies Auto gamma (lift 2.0 in a lit room), so the PSP's raw baked bytes left the office/ship
  walls far darker than either, the dark facets reading as black wedges. Interior cells (not Mournhold's sky cells)
  now pass vertex colours through a 256-entry `c^(1/2)` LUT (`kInteriorLightGamma = 2.0f`, same as the 3DS lift 2.0,
  close to OpenMW's linear->sRGB). Outdoors is unchanged (day already exposed, night stays dark). Verified: office
  interior `/tmp/ui-office.png` (plaster walls readable, no black facets), ship hold `/tmp/ui-ship-gamma.png`.
- **Character preview on the race screen**: the PSP `drawPspRace` panels covered x 14..466 (only a 6 px gap), so the
  3D face preview behind them was invisible. New layout: race list left (4..154), a framed preview window at the
  screen centre (165..315 x 6..222, left un-dimmed) showing the body built by `PlayerBody` for the race/sex/face/hair,
  details + appearance rows right (319..476), hints under the preview. The nub now turns the preview
  (`previewSpin += stick_x * 2.6 * dt`, as the 3DS C-stick). `previewFace` is set by the shared character update
  (`previewFace = screen == SCR_RACE`), which already ran in the PSP loop. Verified with `mwpsp-force-screen.txt: race`
  and a nub step (turned side view): `/tmp/ui-race-final2.png`; `playerbody: redguard male, 27 meshes` in the log.
- **Two cells fit in the 18.2 MB user heap** (`source/mwrender/animation.cpp`, `source/psp/cell_renderer.cpp`,
  `source/mwsound/soundmanager_psp.cpp`): with palettized textures the neighbour `ext_m2_m10` now loads
  (`cell: ext_m2_m10.cel: 177 batches ... 0 missing, 0 deferred`), but the steady state was 18,121 KB used of 18,176
  available. The missing ~2.7 MB was the **animation skeletons**: each shared humanoid skeleton is ~1 MB of keyframes
  (64k rotation + 18k translation keys; `skel_0`, `skel_1`) and the first-person skeleton 602 KB; they stay resident
  while any loaded actor uses them. A PSP-only load-time key simplification (greedy chord test: keep a key only if
  the interpolation error exceeds 1.2 degrees of rotation / 0.35 units of translation, or 1.5 s without a key; the
  parser's existing quantised RotKey / VecKey data) cuts `skel_0` 1,042 -> 418 KB, `skel_1` 1,037 -> 418 KB and the
  view-model skeleton 602 -> 236 KB (~1.6 MB saved, sampled result identical within the tolerances). Also: the
  transparent queue 1,024 -> 512 entries (`kMaxTransparentDraws`, -112 KB static BSS; no overflow logged in town), the
  music read buffer 8 -> 4 blocks (-32 KB static). Result in the 2-cell town (both cells, 866-925 KB sounds, HUD, two
  icon pages): `Seyda Neen entered, 1008-1072 KB linear free`, no `no block of ...` failures, no failed icon pages,
  holding 60 fps in PPSSPP standing (was: heap full, 244-285 KB sound loads and UI icon pages failing).

Verified in PPSSPP on the 57-cell 128-texel package `/tmp/mwpsp-psp128` (palettized in place with `palettize.py`
before the run; the converter now produces the same on a fresh conversion). The office build ran 60 fps standing.
Not re-run: full 20 s ship-hold + door travel flow with the final build (earlier pass verified travel 0 missing /
0 deferred); real PSP L4/L5 remains pending.

Known remaining: walking the town still re-expands the 130 of 336 town static batches (598 KB) over the 1.5 MB
static-cache limit each frame, and a loaded neighbour cell's batches are never cached (expanded every frame: PPSSPP
`expand` 25-28 ms in `ext_m2_m9`, 70-90 ms while `ext_m2_m9` is the neighbour of `ext_m2_m10`, 10-20 fps while
walking in the 2-cell state); that is the next performance item (per-cell cache or multi-cell cache indexing, or
compacting the cached vertex to 16 bits). The new EBOOTs are staged at `/tmp/mwpsp-psp-import/`: `EBOOT.PBP` release
2,552,528 B sha256 `a7ecbcbd4788896ec24002cf1a947713357e469ede8b4f495b319688dced8d4f` (0 verification-hook strings),
`EBOOT-profile.PBP` 2,564,560 B sha256 `e422d8b185abac9de2c36f875b74fdc0906d31e9299faf991c83d74fc0ae5074` (PROFILE=1,
512 KiB log). Host checks: `tools/test/psp_texture_profile.py` 6 tests OK, `tools/test/psp_asset_manifest.py` OK,
`psp_asset_manifest` validator PASS on the palettized package. The Memory Stick was not mounted this session, so the
user's on-stick package still needs `palettize.py` on its `data/` (or a fresh conversion with `MW3DS_PROFILE=psp`)
to get the 0-deferred town.

## Handoff 2026-12-16 (second PPSSPP pass: white town textures on travel, interior black wedges, hint badges, music)

User feedback from a manual PPSSPP play session: buttons and their boxes still mismatched; a polygon-shadow artifact in
the ship hold; the whole town white after leaving the ship through the chargen door; popping/disappearing textures
while walking; outside slow to load. **L2 PASS; L3 PPSSPP re-checked; L4/L5 NOT RUN.**

Root causes and fixes
- **White town after a door/travel** (`world: entering ext_m2_m9` from the ship): `cellLoadTextures` clamped the town's
  texture budget to `largestBlock - 2 MiB` while the ship cell and its references were still in memory (1808 KB instead
  of 4844 KB), deferred 135 of 243 textures, and stored that clamped value as `cell.textureBudget`, so the streaming
  pass was capped at it for good (white buildings, textures reappearing as the player approached). Fixes:
  - `Session::finishTravel` on PSP frees the place left before the new cell is read (`elsewhere = true`: `freeAll` +
    `cleanForLoad` + `linearReclaim`); `cleanForLoad` also trims the sound cache (`audioCacheTrim`, unused sounds only,
    music untouched) and no longer trims the ~15 KB shared skeletons before a PSP load (that made the arriving actors
    re-read them: 1.3 s).
  - `cellLoadTextures` budgets from the heap's **total** free bytes (plus the largest-block probe as a fallback),
    reserve 384 KB, not 2 MiB; and stores the profile budget in `cell.textureBudget` so an initial clamp can fill up
    later.
  - Result (`ext_m2_m9` via the ship door): `texture budget 4912 KB of 6144 KB`, `243/243` textures, **0 missing,
    0 deferred**, `travel: Seyda Neen in 4493 ms`; the town renders fully textured (no white buildings) and no textures
    are evicted/re-read while walking.
- **Black wedges / "polygon shadow" in the ship hold**: the converted hull shape (`tx_wood_hull01`,
  `In_DE_ship_upperlevel` in `i\in_prison_ship.nif`) has vertex colours painted to (0,0,0) at its rim; OpenMW's formula
  (verified in its `objects.vert`: `diffuseColor * pointDiffuse + ambientColor * (pointAmbient + sunAmbient)`) matches
  the converter, so `vcol = 0` gives pure black on large triangles. The PSP renderer now clamps the baked vertex light
  for **interior cells** to 24/255 (`kInteriorMinVertexLight` in `cell_renderer.cpp`, off for sky/exterior cells):
  the shading gradient stays, the pure-black triangles are gone (ship turn repro: black pixels 24 % -> 6 %, 17 % -> 2 %,
  and the ceiling shows continuous wood). Reversible, no package change needed.
- **Hint badges / boxes** (`uiButtonBadge`): the boxes were 12x12 with the letter drawn at (x+3.5, y+2) using the
  procedural-font assumption, while Magic Cards glyphs are 12-15 px wide and tall (bearY 2): badge letters stuck out of
  their squares and hint lines overlapped the panel edges. The badge is now a 16x16 box (y+1..y+17) with the glyph
  centred on its real advance; all hint lines re-spaced to 18 px for multi-line rows; the service panels (`28,18,
  424,242`, bottom 260) and the name-entry keyboard (rows moved up, hint at y=240), race screen hints (left
  210/228, right 194/212/230), map, enchanting, spellmaking, inventory, alchemy, container, barter, spell-shop and
  training hint rows moved up so every badge sits inside its panel. Verified: name entry, race, inventory, stats, map
  captures.
- **Audio**: the music reader gave up opening a track after 2 s; a loading screen (4.5 s) made it drop/advance the
  playlist (`audio: music open timed out`). The wait is now 15 s (the game thread services the request on its first
  update after the load).
- Frame-depth diagnostics kept: `sceGuDepthMask(GU_TRUE)` before the frame clear (the minimap pass leaves it off), and
  the PROFILE `cellmem: unloaded ...` / `after reclaim` / `stage` logs used to trace the travel memory.

Verified in PPSSPP with the 57-cell 128-texel package (`/tmp/mwpsp-psp128`, ship cell restored to the converter's
output): travel ship->Seyda Neen 0 missing / 0 deferred, town fully textured; ship hold turn repro black pixels
0.5-6 % (was 13-24 %); name-entry/race/inventory screenshots with the new badge boxes inside their panels. Not
re-verified after the last edits: exterior minimap after travel, dialogue/service screens with the new badges (code
reviewed, positions computed from the 16 px box). Host checks unchanged.

Known remaining (backlog): Seyda Neen's neighbouring city cell still cannot load when walking to the border
(`ext_m2_m10` ~3 MB geometry/actors beside the town's 4.8 MB textures in 18.2 MB heap: `out of linear memory`), the
player is held at the border; the town's 130 over-limit static batches still expand per frame while walking (draw
~30 ms PPSSPP); no physical PSP run of this pass. The Memory Stick was not mounted; the new EBOOTs are staged at `/tmp/mwpsp-psp-import/`:
`EBOOT.PBP` release 2,546,784 B sha256 `bf7b49647199b7405055614a527d3baeb34a325d3214a90322ae61e53cfa7e66` (no
verification hooks), `EBOOT-profile.PBP` 2,558,352 B sha256
`5918f4c5286e34c61db507f23596237ec2cae542c2a0ee79011676b7fb0651e7` (PROFILE=1, 512 KiB log). The previous staged
builds are superseded.


## Handoff 2026-12-16 (PPSSPP user-reported UI/render/audio fixes, minimap cache, release staged; hardware re-test pending)

User played the 2026-12-15 build in PPSSPP (57-cell 128-texel package) and reported: title menu black boxes behind the
labels; loading splash not full-screen; name-entry panel too small; race/face screens showing raw head/hair ids
("just words"), a string running off screen, buttons not contained; a blue wedge where hull geometry is missing while
walking; textures white until approached; the first guard's voice silent; audio "cranking" and low frame rate on the
real PSP-3000. **L1 PASS, L2 PASS, L3 PASS in PPSSPP; L4/L5 NOT RUN (no PSP attached; user re-test).**

Fixes in this pass
- Title menu: removed the dark plate behind each label (the original draws gold text straight over the logo); the
  shadow tint is now opaque black at 56 % (was `0x00000090`, transparent).
- Loading splash drawn across the full 480x272 (`0, 0, 480, 272`), no black frame.
- Name entry: panel 52,14,376,250; letter keys and SPACE/DELETE/DONE use raw text (the badge parser turned the
  letters L/R into controller badges); footer "CROSS CHOOSE  START DONE".
- Single-screen CHOOSE RACE: race list (7 visible), name/wrapped description (measured-width wrap, ellipsis when
  cut), SKILL BONUSES in two columns of up to five (Redguard has 8: all shown), ATTRIBUTES in four rows, FACE i / n,
  HAIR i / n, SEX, hints and CROSS OK, all inside the panels. Face/Hair are counts, never body-part ids. Input:
  UP/DOWN race, LEFT/RIGHT face, L/R hair, SQUARE/TRIANGLE sex, nub turns the preview, CROSS accepts (`chargen:
  race ...`). Head/hair default to the first choice when empty.
- Measured word wrap (`pspWrapWidth`, using `pspUiTextWidthScaled`: the Magic Cards glyphs are proportional, about
  11 px uppercase vs 7.7 px lowercase at 1.0). Applied to race/class/birthsign descriptions and the class quiz
  question and answers: no mid-word cuts, no horizontal overflow, ellipsis on truncation.
- Class creation: name/description keyboard rows measured; SPACE/DELETE/DONE keys span widened cells (DELETE used to
  collide with DONE); class form BACK/OK focus rects no longer overlap; description wraps with ellipsis.
- Review screen: character name moved below the Confirm row (was drawn inside its highlight).
- Journal: second hint restored "SELECT SEARCH  TRIANGLE TAB  CIRCLE BACK" (was missing BACK).
- Enchanting: rows re-spaced; the single 97-character hint line that ran off-screen and overlapped the last row is
  now two short lines inside the panel. Spellmaking: rows compressed and both hints moved inside the panel bottom.
- Hint wording: verb "SELECT" replaced with "CHOOSE" where the badge parser would draw a Select-button badge.
- Rendering: clear colour is black (`0xFF000000`, was dark blue-grey `0xFF17120C`) so a hull gap reads as a void
  instead of a blue wedge; the hull gaps themselves are converted-cell data, not a culling bug.
- Texture budget 6144 KB (was 4096): Seyda Neen loads 243/243 textures (4844 KB, 0 missing, 0 deferred) instead of
  deferring 28 (untextured/white far batches - issue 5).
- Sound cache 1024 KiB (was 256 KiB): voice lines (chargenname1-4, chargenwalk1) and
  `sound_fx_envrn_boat_waves.snd` (611 KiB) now load; `say:` logs the channel. Mixer thread priority 0x14 and music
  reader 0x18 (above the game thread's 0x20): when a frame ran long on hardware the mixer could not fill the audio
  channel and the output underran/crackled ("audio cranking"). Still needs a real hardware listen.
- Performance:
  - Static cache: `buildStaticCache` caches 90 of 117 ship batches (1535 KB of 1871 KB); the 26 over the 1.5 MB limit
    are expanded per frame. A 2.5 MB arena was tried and reverted (the exterior's newlib heap shrank and
    `ext_m2_m10` failed); the 2 MB arena stays.
  - HUD minimap cached: the current cell is rendered top-down into a 128x128 RGBA4444 VRAM target at 0x154000 (after
    fb0/fb1/depth), read back on the next frame into a 32 KiB main-RAM texture and sampled as one 2D quad.
    Re-rendered only when the cell changes or the player moves > 224 units from the anchor. Removes the per-frame
    second 3D scene pass, GE sync and viewport switch: `hud: minimap cache render 128x128: 0.7-1.7 ms` once per
    anchor/cell. During the map pass `s_mapNoFlush` makes over-budget batches skip instead of flushing the GE list
    mid-pass (a split list while the off-screen target was bound lost the map in VRAM on PPSSPP). PPSSPP's CPU
    readback of a just-rendered VRAM framebuffer is zero until after the swap, hence the one-frame delay.
  - PPSSPP profile (ship, steady): draw 7.8-8.4 ms -> 3.2-4.2 ms; cell 1.5-3.5 -> 0.3-0.5 ms; expand 6.4 -> 2.1-2.8
    ms; state 0.55 -> 0.3-0.45 ms; actors ~2 ms; 60 fps in PPSSPP. Seyda Neen steady 3.6 ms draw (`cell 0.4,
    shared 1.0, doors 0.8, transparent 0.9, expand 2.2`), up to 15-30 ms while walking (130 over-limit city batches
    expanded per frame): the main remaining CPU draw cost.
- **Hardware speed answer**: the old PSP-3000 log (3-4 fps, draw 164 ms) predates the static-cache hit, swizzle,
  minimap cache and audio-priority fixes. The same work in PPSSPP is now ~half, but PSP hardware is not measured with
  this build; the remaining costs scale from PPSSPP as actor + uncached-batch vertex expansion (expand) and GE fill
  from main-RAM textures. Expect a clear improvement, not 20 fps yet; the staged profile build will show the real
  split. L4/L5 **NOT RUN**.

Evidence (PPSSPP, 57-cell 128-texel package regenerated at `/tmp/mwpsp-psp128` with the documented converter command)
- Title `/tmp/ui-title.png`; splash `/tmp/newgame1.png`; name entry `/tmp/ng3.png`.
- Race `/tmp/ui-race2.png` (Redguard), `/tmp/ui-race-input2.png` (Dark Elf, 8 bonuses), `/tmp/ui-race-input3.png`
  (FACE 3/6, HAIR 7/7 after input).
- Chargen `/tmp/ui-sheet.png` (race, method, class list, birth, review, class create, stats), `/tmp/ui-sheet3.png`
  (race, class list, birth, quiz, keyboard, review).
- Screens `/tmp/ui-sheet4.png` (map, magic, journal, inventory, options), `/tmp/ui-sheet5.png` (enchant, spellmake,
  journal, levelup), `/tmp/ui-dialog.png` (Jiub dialogue).
- Ship minimap `/tmp/minimap-final.png`; exterior `/tmp/extn4.png`, `/tmp/extfinal1.png` (243/243 textures bound,
  0 missing, 0 deferred).
- Host checks: `python3 tools/test/psp_texture_profile.py` OK; `python3 tools/test/psp_asset_manifest.py` OK.
- Known remaining exterior issue (pre-existing): crossing the Seyda Neen border logs `world: loading ext_m2_m10` then
  `cell: out of linear memory at batch 123 (0 KB free)` / `world: failed to load ext_m2_m10`; the player is held at
  the border (no crash, but the neighbouring city cell cannot load under current linear/heap pressure). Not fixed.

Builds staged at `/tmp/mwpsp-psp-import/`: `EBOOT.PBP` (release, 2,546,688 B, sha256
`155773d0d202b025ac8ca14b38acda50b7dc1c275c6f8e1e2f78804ba4e39c1c`, no verification hooks), `EBOOT-profile.PBP`
(PROFILE=1, 512 KiB log, 2,557,872 B, sha256 `20d0f3de425223e2744a0fbefa0c345d336ce72f758a40971eee135fa2059691`),
`install-to-psp.sh`, `README-PSP.txt`. The Memory Stick was not mounted at handoff (`/run/media/<user>/disk` absent),
so nothing was copied to the PSP; run `./install-to-psp.sh /run/media/<user>/<stick>/PSP/GAME/MWPSP` after re-plugging.

Next: user hardware run with the profile EBOOT and the returned log (cost split); listen for audio crackle; the
Seyda Neen neighbour-cell memory pressure; static-limit / arena tradeoff for the 130 uncached city batches; actor
vertex expansion (VFPU or pose caching).

## Handoff 2026-12-15 (PSP-3000 boot log analysed: static-cache miss + linear textures fixed)

The user ran the 2026-12-14 build on a real PSP-3000 and provided the boot log (791 lines). **L2 PASS; L3 PPSSPP
re-check; L4/L5 need the next hardware run.**

**What the log showed.**
- CPU already 333 MHz on that device; firmware 6.0; `imperial_prison_ship.cel: 117 batches, 82894 tris, 3 actors,
  textures 2115 KB (0 missing, 0 deferred)` — **the white screen is NOT missing/deferred textures**.
- Title menu: `GE 18.36 ms` per frame for **one full-screen textured quad** (481x272 title logo, linear main-RAM
  texture). In the cell: `update 5–12 ms, draw 224–258 ms, GE 46–65 ms, vblank 10–23 ms` → 3–4 fps.
- `psp renderer: cached 90 of 117 static batches (1535 KB); 512 KB a frame left` — yet **the main view never hit the
  cache**: `drawCellGeometry` passes `tint = s_landNow`, and `drawBatch`'s hit test required `!tint`. So every frame
  re-expanded all 117 batches (~74k vertices, 1735 KB) on the CPU, overflowing the 512 KB window after the cached
  region into ~4 mid-frame `pspFlushDrawList()` GE syncs. This is the 224–258 ms `draw`.
- `audio: music music_explore_mx_explore_5.snd 22050 Hz, 4219200 samples`, underruns 1 then flat; the mixer still used
  software `double` per sample at the game thread's priority, which inflated wall-clock times further.
- `audio: cache limit prevents loading sound_fx_envrn_boat_waves.snd (625664 bytes)`; `world: 262 objects in memory over
  the budget of 196` (separate issues).

**Fixes in this pass.**
1. **Static cache hit accepts the tint it was baked with** (`drawBatch`: `sameTint = !tint || tint == s_landNow`).
   PPSSPP `profile draw per frame` after the fix: `cell 0.50 ms`, `expand 5.21 ms` (was ~29 ms in PPSSPP before the
   cache existed).
2. **Textures swizzled at import** (`source/platform/psp_texture.cpp` swizzle 16-byte x 8-row blocks like PSPSDK's
   `swizzle_fast`; `PlatformTexture::swizzled`; `sceGuTexMode(..., GU_TRUE)` in the renderer and UI bind). Linear
   main-RAM textures are the PSP's documented worst case; swizzling does not change the package format. PPSSPP capture
   with swizzling is identical (`/tmp/mwpsp-swizzle-check.png`).
3. **Audio mixer** (`platform/audio_psp.cpp`): no `double` (integer index + float fraction, precomputed float step,
   active-voice bitmask, precomputed gains), mixer thread priority `0x30` (was `0x20`), music reader `0x34`.
4. **CPU clock request** `333/333/166` logged (a boot-default 222 MHz device now gets 333).
5. **Per-frame `sceKernelDcacheWritebackAll()`** before the GE list (CPU-written indices/sprite buffers).
6. **Diagnostics**: `psp renderer: cell textures X/Y bound, … KB resident, … KB budget` (per cell) and the texture
   budget line now always logged.

**Builds staged at `/tmp/mwpsp-psp-import/`:** `EBOOT.PBP` (release, 2,540,000 B, sha256 `29e269f7…f70948`),
`EBOOT-profile.PBP` (PROFILE=1, 512 KiB log, 2,550,496 B, `39b084f7…a4118e`), `install-to-psp.sh`, `README-PSP.txt`.
No verification hooks in either (the profile build only adds timing lines).

**Still to do on hardware evidence:** minimap re-renders the whole cell every frame (second scene pass + sync; cache
it in a small VRAM target), actors/viewmodel CPU expansion (5 ms in PPSSPP; the PROFILE build will show it on
hardware), boat-waves ambience refused by the sound cache limit, object budget 196 vs 262, and the white-screen
question if it survives these fixes (the `cell textures X/Y bound` line decides).

## Handoff 2026-12-15 (real PSP-3000 report: clock, audio mixer, cache writebacks, diagnostics)

Branch `main` at the previous commit, worktree changes for this pass. The user ran the 2026-12-14 build on a real
PSP-3000: **audio dragged the frame rate down badly and the rendering was all white**. **L2 PASS; L3 re-checked in
PPSSPP; L4 needs the user's next hardware run; L5 NOT RUN.**

**Root causes found by inspection (all invisible in PPSSPP).**
1. **CPU/bus clock left at the boot default 222/111 MHz.** `main.c` only logged the clock; it never called
   `scePowerSetClockFrequency`. PPSSPP runs at host speed. Now requests `333/333/166` and logs the result
   (`clock request 333/333/166 returned 0; running CPU 333 MHz, bus 166 MHz`).
2. **Audio mixer used software-emulated `double`.** The Allegrex FPU is single-precision only, so every `double` in the
   per-sample mixer loop (`Voice::position`, `StreamRing::phase`, `std::fmod`) was a libgcc soft-float call: 44.1 kHz ×
   each active voice × the 23-voice scan per output frame on a 222 MHz CPU, on a thread created at priority `0x20`
   (equal to the main thread). Rewritten in `source/platform/audio_psp.cpp` with an integer sample index + float
   fraction, a precomputed float step, a bitmask of active voices (idle audio costs nothing), gains precomputed on
   change, and the mixer thread lowered to `0x30` (music reader `0x34`).
3. **Missing D-cache writeback for CPU-written GE inputs.** Cell/actor index buffers are written by the CPU (zlib
   inflate / decode) and sprite buffers every frame; only expanded vertices and textures were written back. PPSSPP has
   no D-cache. `main.c` now calls `sceKernelDcacheWritebackAll()` once per frame before the GE list.
4. **Diagnostics for the white screen (cause not yet proven on hardware).** The cell's textures can be drawn untextured
   in near-white vertex colours when they are missing/deferred (as the earlier 256-texel package showed). Always-on
   lines now: `cell: … texture budget … KB of 4096 KB (heap …)` (was only logged when clamped),
   `psp renderer: cell textures X/Y bound, … KB resident, … KB budget` (one per cell), plus the existing
   `cell: … (N missing, M deferred)`. The user's existing `ms0:/PSP/GAME/MWPSP/logs/boot.log` already has the last one;
   the two new lines separate "textures not resident" from "bound but sampled wrong".

**Verified in PPSSPP (L3, host0 twin of the release):** title menu boots at the requested 333/333/166; the census
office logs `texture budget 4096 KB of 4096 KB (… largest 10336 KB, free 189 KB)`, `textures 2954 KB (0 missing,
0 deferred)`, `cell textures 186/186 bound`, `audio: music music_explore_mx_explore_2.snd 22050 Hz, 4100544 samples`
and `underruns=0`. Strict build `build/psp/EBOOT.PBP` 2,539,312 bytes (no verification hooks); staged at
`/tmp/mwpsp-psp-import/`. Hardware white/FPS outcome remains **NOT RUN** until the user retests with the staged EBOOT
and returns the boot log.

## Handoff 2026-12-14 (dialogue window chrome; backlog progress)

Branch `psp/render-texture-correctness`, worktree based on `929d050` with the uncommitted work. PPSSPP 1.20.4
windowed, 128-texel package. **L1/L2/L3 PASS** for this pass; **L4/L5 NOT RUN**. Work list: [BACKLOG.md](BACKLOG.md).

**Dialogue window now follows `openmw_dialogue_window.layout`.** `drawPspDialogue` draws the framed `MW_Window` with the
NPC's name, the left history page (`MW_Box` + `MW_BookPage`) with the original `MW_VScroll` track and a proportional
thumb, word-wrapped page text (no mid-word cuts), the right column's disposition bar (`MW_Progress_Blue` with `N/100`),
the clipped topic/service list with the focus kept in view, and the `sGoodbye` button (`MW_Button`). Layout proportions
come from the 588×433 window (left 318, right 136, the original margins). The page scroll uses L/R and the existing
`kPspDialogueTextRows = 16` fixed; the scene behind the window is the original dark fill, as the PSP has no page art
yet. Evidence `/tmp/mwpsp-dialogue.png`; logs `psp runtime: force-screen dialog`, `force-dialogue: … ref 0`,
`profile state: … screen 1 … dialogue 1`.

**Verification.** `host0:/mwpsp-force-screen.txt` now also accepts `dialog` (opens the dialogue with the first live
actor). The audit gained `--expect-dialogue` (force-screen dialog, force-dialogue, an open dialogue screen) and the
dialogue log/screenshot join the strict run: **RENDER AUDIT: NO ISSUES FOUND**.

**Backlog corrected.** Outdoor fog of war is **not** a gap: the reference draws the 32×32 fog grid for interiors only and
uses the saved per-cell discovery set outdoors, which the PSP already dims. P0-2 is done. Remaining P0s: werewolf
view/claw (art not converted for PSP), save/load dialog, weather precipitation, dynamic sky/lights, enchantment caustics.

**Builds.** Strict `build/psp-ui-releaseXX` and verification sizes are in BUILD.md (dialogue code is target-shared).
L4/L5 remain blocked (no hardware).

## Handoff 2026-12-14 (music playback fixed; hit indicators, hurt flash, blind; backlog)

Branch `psp/render-texture-correctness`, worktree based on `929d050` with the uncommitted renderer/UI work. PPSSPP
1.20.4 windowed, default 128-texel package. **L1/L2/L3 PASS** for this pass; **L4/L5 NOT RUN**. The prioritised work
list is now [BACKLOG.md](BACKLOG.md).

**Music playback was broken and is fixed.** A PSP thread created with `sceKernelCreateThread` has no working directory,
and PPSSPP refuses every path there with `SCE_KERNEL_ERROR_NOCWD` (absolute or not: a literal
`host0:/data/game.json` failed too). The reader thread therefore could not open any track — every run logged
`audio: missing music …` for valid SND1 files, on every package, and music was silent for effects-only reasons. The
reader no longer touches paths: `requestMusicOpen()` asks the game thread, `serviceMusicOpen()` (called from
`audioUpdate`, i.e. `Session::update`/the loading screen) opens the file, validates the SND1 header and exact length and
hands the descriptor over; the reader reads it with `sceIoRead`. Logs now show
`audio: music music_explore_mx_explore_2.snd 22050 Hz, 4100544 samples` and the mixer reports `underruns=0`.

**HUD behaviours from MW3DS/OpenMW that the PSP lacked.**
- **Hit indicators** (`Session::addIndicator`, the “Hit Numbers” option): floating damage/absorb numbers, rising and
  fading near the crosshair. The 3DS ticks them while drawing; the PSP ticks them once per update (`worldPaused` stops
  them) and draws them before the crosshair. The option defaults off, as MW3DS's does.
- **Hurt flash** (`Session::hurtFlash`): the four-band red edge vignette, fade inward, drawn over the HUD as on the 3DS.
- **Blind** (`Session::blindView`): the black fader over the world, under the HUD. `blindView()` moved from the
  3DS-only `source/mwgui/hud.cpp` into shared `source/mwbase/session.cpp` so both targets use one implementation.
- Verification-only `host0:/mwpsp-force-hudfx.txt` (AUTOINPUT builds) keeps an indicator and the flash on for the
  capture. Evidence `/tmp/mwpsp-hud-fx.png`; logs `hud: hit indicators 1`, `hud: hurt flash 0.6`,
  `psp runtime: force-hudfx`.

**Audit.** `tools/test/psp_render_audit.py` gained `--expect-music` (`audio: music … Hz`) and `--expect-hudfx`
(force-hudfx, hit indicators, hurt flash). The combined strict run adds
`/tmp/mwpsp-hudfx-evidence.log` and `/tmp/mwpsp-hud-fx.png`; result **RENDER AUDIT: NO ISSUES FOUND**.

**Builds.** Strict `build/psp-ui-release28/EBOOT.PBP` and verification `build/psp-capture-ui/EBOOT.PBP` sizes are
reported in BUILD.md after rebuild (music/HUD changes are target code, so both carry them).

**Remaining (see BACKLOG.md).** Dialogue/inventory/journal/service window chrome, werewolf overlay/claw (art not
converted for PSP), save dialog, outdoor fog of war, weather precipitation, dynamic sky/lights, enchantment caustics,
widgets/fonts routing, movies/credits, far-texture and terrain-layer limits, exterior neighbour `Z_MEM_ERROR`, then
M5 behaviour validation and L4/L5 hardware (BLOCKED).

## Handoff 2026-12-14 (HUD at the original's pixel sizes; enemy-bar capture fix)

Branch `psp/render-texture-correctness`, worktree based on `929d050` with the uncommitted renderer/UI work. PPSSPP 1.20.4 windowed, default 128-texel package. **L2/L3 PASS**; **L4/L5 NOT RUN**.

**HUD size.** The composition still follows `openmw_hud.layout`, but the 300×200 design is no longer enlarged to the 272-pixel screen height (scale 1.36), which made every element about a third bigger than the original. `drawPspHud` now uses one `kHudScale = 1.0` (the layout's own pixel sizes) and anchors the design's bottom edge to the screen bottom, its left/right margins to the screen edges: design y maps to `272 - (200 - y) * kHudScale`. Result: 65×12 bars (were 88×16), 36×36 weapon/spell/sneak boxes (49), 65×65 minimap (88), 27 px crosshair (37), 230×58 Breath panel (314×79), 20 px effect icons (24), 32 px compass (44); text, anchors and margins are unchanged. `kHudScale` is the single tuning point for a future proportional change.

**Double health bar.** The second red bar was the enemy-health bar pinned open by the AUTOINPUT force-play block for captures. That pin is removed; the forced target now only feeds the crosshair target name (`hud: target … hp …`, which the audit checks). Combat still shows the enemy bar through the shared `Session::enemyRef`/`enemyUntil` for 6 s, above the player's bar, as OpenMW does.

**Evidence.** `/tmp/mwpsp-hud-65.png` (normal play, no force flags: three bars, 36 px boxes, 65 px minimap), `/tmp/mwpsp-fog-hud.png` (fog + note marker; the Breath panel and target name are the verification-only forces), `/tmp/mwpsp-hud-normal.png` (the previous 88 px HUD for comparison), logs under `/tmp/mwpsp-fog-hud-evidence/`. Strict audit re-run with `--expect-fog --expect-markers`: `RENDER AUDIT: NO ISSUES FOUND`.

**Builds.** Strict `build/psp-ui-release28/EBOOT.PBP` is **2,533,328 bytes**; verification `build/psp-capture-ui/EBOOT.PBP` is **2,554,104 bytes**.

**Limitations.** Physical PSP L4/L5 remain NOT RUN. The target name and cell name still use the 0.78–0.8 text scale tuned for the old HUD; they are legible but unchanged. The HUD preview in the old handoff screenshots below shows the previous 88 px sizes.

## Handoff 2026-12-14 (smooth interior fog and Tribunal map notes; L1/L2/L3 clean)

Branch `psp/render-texture-correctness`, worktree based on `929d050` with the earlier uncommitted renderer/UI changes plus this pass. PPSSPP 1.20.4, windowed captures, default 128-texel package `/tmp/mwpsp-psp128`. **L1/L2/L3 PASS** for this pass; **L4/L5 NOT RUN** (no PSP-2000/3000 hardware).

**Smooth interior fog.** `drawPspHud` and `drawPspMap` no longer loop the saved 32×32 `World::mapFog` grid with one `uiRect` per square (which showed 32×32 stair steps). `pspFogTexture` builds one 32×32 `GU_PSM_4444` texture (2 KiB, static `s_fogTexels`, no heap allocation) from the cell's grid: alpha = level×17, black RGB, ABGR4444 in the low nibbles. It is rebuilt only when the cell or the grid content changes (FNV hash), written back with `sceKernelDcacheWritebackRange`, and drawn as one quad through `pspDrawUiPiece` (already `GU_LINEAR`/clamp/modulate). The HUD quad is clipped to the minimap's inner 84×84 box with scissor, mapped by the existing `pspInteriorMapBounds`/`mapScreenX`/`mapScreenY` formulas; the map screen quad uses `s_mapCenterX`/`s_mapExtent`/`mapHeight` and clips to the screen. The scissor is restored to the full 480×272 afterwards. Exteriors keep the existing per-cell dimming: the interior grid is not applied outdoors, as recorded in [research/M4_UI_GAP.md](research/M4_UI_GAP.md). Logs: `hud: fog 32x32 bilinear`, `map: fog 32x32 bilinear`.

**Tribunal custom map notes.** `World::mapNotes` are now drawn as the original small red square marker (dark rim + red fill, 7 px HUD / 9 px map screen, `pspDrawMapNoteMarker`): interior notes of the current lowercase cell on the HUD minimap and on the local interior map; empty-cell (outdoors) notes within the current 1024-unit minimap extent on the HUD, and empty-cell notes on the local exterior and world maps at the same transform as the player arrow/doors. No interaction/tooltip was added. Verification-only hook `host0:/mwpsp-force-mapnote.txt` (AUTOINPUT builds only, never in a release build, never saved) adds one note at the player's settled position in the current cell after 90 updates; it logs `map: note marker "…" at x y (cell …)`. Marker draws log once: `hud: note markers N`, `map: note markers N`.

**Map screen first-open centring.** Capturing the map screen exposed a pre-existing gap: `s_mapCenterX/Y/Extent/HomeExtent` were only set when the player pressed Square (the local/world toggle), so a map opened for the first time drew from uninitialised values. The update now centres the view on first open exactly as the Square local branch does (interior bounds via `pspInteriorMapBounds`, else the player with a 12288-unit extent), and `pspDrawFogRect` rejects non-finite rectangles defensively.

**Evidence (all local, none committed).** `--expect-fog --expect-markers` now check the new log lines. Captures: `/tmp/mwpsp-fog-hud.png` (office minimap: smooth fog + red note marker), `/tmp/mwpsp-fog-map.png` (local interior map: fog + note marker), plus supplemental outdoor runs `/tmp/mwpsp-markers-ext-hud.png` (HUD minimap note marker, no interior fog outdoors) and `/tmp/mwpsp-markers-ext-map.png` (local exterior map note marker). Logs: `/tmp/mwpsp-fog-hud-evidence/boot.log` (`hud: fog 32x32 bilinear`, `hud: note markers 1`), `/tmp/mwpsp-fog-map-evidence/boot.log` (`map: fog 32x32 bilinear`, `map: note markers 1`), `/tmp/mwpsp-fog-ext-evidence/`.

**Audit.** The strict 128 run (with the two new logs/screens and no legacy allowances) prints `RENDER AUDIT: NO ISSUES FOUND`:

```text
python3 tools/test/psp_render_audit.py --data /tmp/mwpsp-psp128 \
  --expect-inventory --expect-viewmodel --expect-animation --expect-icons --expect-hud \
  --expect-minimap --expect-chargen --expect-book --expect-splash --expect-door \
  --expect-fog --expect-markers \
  --log /tmp/mwpsp-inv4/… --log /tmp/mwpsp-hud18/… --log /tmp/mwpsp-hud19/… \
  --log /tmp/mwpsp-stats6/… --log /tmp/mwpsp-birth5/… --log /tmp/mwpsp-class2/… \
  --log /tmp/mwpsp-book5/… --log /tmp/mwpsp-splash1/… --log /tmp/mwpsp-door128/… \
  --log /tmp/mwpsp-fog-hud-evidence/boot.log --log /tmp/mwpsp-fog-map-evidence/boot.log \
  --screenshot /tmp/mwpsp-inv4.png … --screenshot /tmp/mwpsp-fog-hud.png \
  --screenshot /tmp/mwpsp-fog-map.png
RENDER AUDIT: NO ISSUES FOUND
```

**Builds.** Strict `build/psp-ui-release28/EBOOT.PBP` is **2,533,152 bytes** (no profile/autoinput/chargen/capture flags). Verification `build/psp-capture-ui/EBOOT.PBP` is **2,553,976 bytes**; the outdoor verification build (`MWPSP_START_CELL=ext_m2_m9`) is 2,553,976 bytes.

**Limitations / follow-up.**
- Interior fog only. The world map keeps the saved per-cell dimming; a correct outdoor fog texture is not attempted. (Documented scope, not a silent omission.)
- The supplemental outdoor logs contain pre-existing `zfile: inflate failed (-4)` (zlib `Z_MEM_ERROR`) while streaming neighbour `ext_m2_m10` at the exterior memory budget. A control run with no note hook shows the same 10 failures, so the note/fog change is not the cause; it is the known tight exterior streaming memory limit. The strict audit therefore uses the office/HUD/map logs; the outdoor screenshots are attached as marker evidence only.
- Physical PSP L4/L5, real GE bilinear sampling, VRAM and Memory Stick timing remain **NOT RUN/BLOCKED** (no hardware).

## Handoff 2026-12-14 (original HUD layout, minimap, fitted HUD/chargen text; L3 clean)

Branch `psp/render-texture-correctness`, worktree based on `929d050` with uncommitted changes. PPSSPP 1.20.4, windowed captures, local `out/region9` package. **L1/L2/L3 PASS** for this pass; **L4/L5 NOT RUN**.

**HUD now follows OpenMW's `openmw_hud.layout`, not the previous adaptation.** At 480×272 the height scale is 1.36 and right/left anchors keep the original composition: the health/magicka/fatigue bars are three stacked 88×16 bars at x=16 (y=200, 220.5, 241); the weapon and spell boxes are 49×49 at x=110/165 with their 49×8 status bars below; the sneak box is at x=219; the active-effect icons sit left of the minimap on the bottom edge; the minimap is the 88×88 box at (376,169) with the rotating `compass` in its bottom-left; the cell name is right-aligned at x=456; the enemy health bar is above the player's; the target name is below the crosshair; the Breath dialogue is the centred top panel; the crosshair is `target.dds`.

**Minimap.** The HUD minimap renders the local map each frame into the box, then draws the saved 32×32 interior fog-of-war and hollow-square door markers (OpenMW's `LocalMapBase` behaviour). The black scene seen in the first attempt was a GU viewport bug: the world depends on the init viewport centre 2048 and offset `2048 - screen/2`, and the minimap replaced them. `pspRenderLocalMapRect` now sets a rect-local offset, restores the exact init viewport/offset, and stops depth testing before the 2D overlays. `hud: minimap 88x88 local map draws 119` is logged. Evidence: `/tmp/mwpsp-hud18.png`.

**Text fitting.** The Magic Cards font is built for menu-size text and overflowed the HUD's small areas. `pspThemeTextScaled`/`uiTextScaled` now draw the same original glyphs at 0.78–0.8 for the cell name, transient weapon/spell name and target name. The cell name uses the local part of a long "Region, Cell" name, is right-aligned at 456, and moves just below the Breath panel while the panel shows (it used to be covered by it and to run into the crosshair). The transient weapon/spell name is lifted over the enemy bar; the target name stays below the crosshair. Evidence: `/tmp/mwpsp-hud18.png`.

**Character creation, stats, magic and level-up.** The stats screen now draws the original `icons\k` attribute and skill pictures (8+27, loaded on demand) beside every row. The birthsign screen draws the selected constellation from `art/birthsign`, word-wraps its description and lists its gifts; the class list draws the class's `art/levelup` picture and description. Both two-column screens sit inside one 432-wide window, with their hint badge inside the frame. The custom-class editor draws the chosen attribute/skill icon on every field and choice row. The magic list draws each spell's first-effect icon and each enchanted item's item icon. The level-up screen draws the class's level-up picture dimmed behind the attribute picker (the original window's class image). The d-pad hint badges now draw left/right/up/down arrows instead of blank squares (`FILTER: All ◄ / ►`), and the magic/options panels have a separated footer tall enough for their hints. Evidence: `/tmp/mwpsp-stats6.png`, `/tmp/mwpsp-birth5.png`, `/tmp/mwpsp-class2.png`, `/tmp/mwpsp-classcreate1.png`, `/tmp/mwpsp-magic2.png`, `/tmp/mwpsp-levelup8.png`, `/tmp/mwpsp-inv4.png`, `/tmp/mwpsp-options4.png`.

**Reading screen.** The book now draws the original open-book art (`textures/tx_menubook`, converted to `art/book/book.ptx`) with the text on the two pages; scrolls draw the rolled `scroll.dds` art with the text on the parchment. Pagination is 32 chars × 18 lines for a book spread and 40 × 15 for a scroll; the left/right buttons turn the spread, Cross takes a world book, Circle closes. Page text uses the original **Century Gothic** font loaded on demand (the Magic Cards title bar stays), and the whole screen is under the original bottom-bar layout with page number and hints. The PSP conversion now emits the book/scroll pictures as 256×256 indexed8 PTX1 (~66 KB each instead of 256 KB RGB565) so they fit beside a resident cell; old packages without the art fall back to the plain parchment panel. Evidence: `/tmp/mwpsp-book5.png`, `/tmp/mwpsp-scroll3.png`; logs `book: art book 256x174 (ptx 256x256)`, `book: art scroll 256x186 (ptx 256x256)`, `book: font gothic 256x256`.

**Loading splash.** New Game, Load and save-reload/death requests are now queued instead of loading in the input handler. The main loop draws one converted `art/splash/*.ptx` (the original 11 Bone Lord/Clannfear/etc. loading pictures) for one frame, swaps it in, then runs the synchronous load while the picture is on screen; `pspCellRuntimeBeginLoad` frees the splash texture before reading the cell. The splash path first gives back the title/menu/HUD/class/reading art so the 66 KB splash fits beside an in-game save load. The pictures are now 256-wide indexed8 (66 KB) rather than 512×256 RGB565 (256 KB). Evidence: `/tmp/mwpsp-splash1.png` (Bone Lord splash) and `/tmp/mwpsp-splash-after.png` (the office after the same load); logs `menu: title action 1`, `loading: splash splash_bonelord 256x256`, then `menu: started ...`. Door and other travel transitions now go through the same path: `Session::update` sets `travelCell`, and the runtime defers `finishTravel()` to `pspCellRuntimeBeginLoad()` after the splash frame. See the door evidence below.

**Door splash.** A door or travel request sets `travelCell` during `Session::update`; instead of calling `finishTravel()` immediately, the runtime queues `PSP_LOAD_TRAVEL` and returns. The main loop draws the splash, then `pspCellRuntimeBeginLoad()` calls `finishTravel()` while the splash is on screen. A verification-only `host0:/mwpsp-force-door.txt` activates a named door; the office exit run logged `force-door: activating chargen door exit ref 5`, `door: chargen door exit -> Seyda Neen ...`, `loading: splash splash_bonelord 256x256`, and `travel: Seyda Neen in 4483 ms`. Evidence on the regenerated default 128-texel package (`/tmp/mwpsp-psp128`, 57 cells, `max_texture_edge=128`): `/tmp/mwpsp-door128-splash.png` (Bone Lord during the door load) and `/tmp/mwpsp-door128-after.png` (Seyda Neen afterwards). The 128 door run logged `texture budget 3712 KB of 4096 KB`, **no `near texture deferred` lines**, and `travel: Seyda Neen in 5355 ms`; the strict audit passed without `--allow-legacy-*` flags. The older 256-texel package still defers near textures on this transition, but it is the legacy visual package, not the default profile.

**2D screen state.** A full-screen 2D pass now calls `pspBegin2d()` first: it restores the full scissor, the 2048-centred viewport and the init offset. A screen reached after the HUD minimap had left a sub-viewport could otherwise draw only a few stray triangles over the world (the level-up screen did exactly that before the reset). The book, level-up, options, stats and HUD captures all use the reset.

**Verification hook.** `host0:/mwpsp-force-screen.txt` (AUTOINPUT builds only) opens one screen after the cell loads: `stats`, `birth`, `class list`, `magic`, `map`, `journal`, `inventory` or `options`. It exists so screens whose controller shortcut is not finalised can still be rendered and captured; release builds exclude it.

**Audit.** `tools/test/psp_render_audit.py` gained `--expect-minimap` (minimap log) and `--expect-chargen` (birthsign art and stats icon logs). Final command and result:

```text
python3 tools/test/psp_render_audit.py --data /tmp/mwpsp-psp128 \
  --expect-inventory --expect-viewmodel --expect-animation --expect-icons --expect-hud \
  --expect-minimap --expect-chargen --expect-book --expect-splash --expect-door \
  --log /tmp/mwpsp-inv4/.../boot.log --log /tmp/mwpsp-hud18/.../boot.log \
  --log /tmp/mwpsp-hud19/.../boot.log --log /tmp/mwpsp-stats6/.../boot.log \
  --log /tmp/mwpsp-birth5/.../boot.log --log /tmp/mwpsp-class2/.../boot.log \
  --log /tmp/mwpsp-book5/.../boot.log --log /tmp/mwpsp-splash1/.../boot.log \
  --log /tmp/mwpsp-door128/.../boot.log \
  --screenshot /tmp/mwpsp-inv4.png --screenshot /tmp/mwpsp-vm-window.png \
  --screenshot /tmp/mwpsp-hud19.png --screenshot /tmp/mwpsp-title-final5.png \
  --screenshot /tmp/mwpsp-stats6.png --screenshot /tmp/mwpsp-birth5.png \
  --screenshot /tmp/mwpsp-class2.png --screenshot /tmp/mwpsp-magic2.png \
  --screenshot /tmp/mwpsp-options4.png --screenshot /tmp/mwpsp-book5.png \
  --screenshot /tmp/mwpsp-scroll3.png --screenshot /tmp/mwpsp-levelup8.png \
  --screenshot /tmp/mwpsp-classcreate1.png --screenshot /tmp/mwpsp-splash1.png \
  --screenshot /tmp/mwpsp-splash-after.png --screenshot /tmp/mwpsp-door128-splash.png \
  --screenshot /tmp/mwpsp-door128-after.png
RENDER AUDIT: NO ISSUES FOUND
```

The hint also covers `stats: attribute and skill icons from icons/k`, `chargen: birthsign art Fay 256x128`, `chargen: class art warrior 256x128`, `book: art book 256x174 (ptx 256x256)`, `book: font gothic 256x256`, `loading: splash splash_bonelord 256x256`, `door: chargen door exit -> Seyda Neen`, `travel: Seyda Neen in 5355 ms`, `hud: minimap ...`, `hud: weapon charge`, `hud: spell ... cost`, `hud: target`, `hud: breath` and `hud: cell`.

**Builds.** Strict `build/psp-ui-release27/EBOOT.PBP` is **2,530,736 bytes** (no profile/autoinput/chargen/capture flags). Verification `build/psp-capture-ui/EBOOT.PBP` is **2,549,304 bytes**; the title-menu splash build is 2,548,360 bytes. The HUD/minimap/chargen/reading captures are verification builds; the release carries the same renderer/UI code.

**Cost.** In the office the minimap/fog adds about 1 ms to the 45–46 ms draw (HUD13 vs HUD12, PPSSPP; not hardware timing). The local map is still re-rendered every frame; caching it would be the next HUD cost reduction.

**Remaining.**
- The door transition splash is covered. The regenerated 128-texel package loads the interior→Seyda Neen transition with no near-texture deferrals; the 256-texel legacy package still defers them, so keep the 128 default.
- Dialogue/inventory/journal/service windows still use the port's layouts, not the original MyGUI windows; original frames/tabs/scrollbars/headers are the largest remaining GUI gap.
- The Daedric font is converted but unused; the big Century Gothic font is unused (books use the regular one).
- HUD/map fog is the saved 32×32 grid, not smooth per-pixel fog; Tribunal custom map markers are not drawn.
- Terrain texture-layer edges are a converter representation limit; far (>400-unit) textures are deferred by the memory budget, as documented.
- Physical PSP L4/L5, real GE/VRAM and Memory Stick timing remain blocked (no hardware).
The inventory header still uses the Magic Cards font's baked shadow. The book/scroll art and Century Gothic page font now work; the class editor and level-up picture use the original `icons\k`/`textures/levelup` art.

## Handoff 2026-12-14 (in-game render follow-up: shader light parity, viewmodel, item icons, button badges; L3 clean)

Branch `psp/render-texture-correctness`, worktree based on `929d050` with uncommitted changes. PPSSPP 1.20.4, windowed captures (no fullscreen), local `out/region9` package for the visual run and the 128-texel profile as the default. **L1/L2/L3 PASS** for the follow-up; **L4/L5 NOT RUN**.

**Shader light parity.** The 3DS vertex shader adds two runtime terms the PSP fixed-function path ignored: the low sun's side light (the colour's alpha is east/west facing) and the lamps' share at night (the packed vertex w is brightness). `source/psp/cell_renderer.cpp::makeVertex` now bakes both, using `World::sunSide`/`World::daylight`; the static cache is rebuilt when the sun's side light or land tint changes materially. Static cell geometry, doors, shared placements and the exterior fallback now also receive the 3DS `worldTint()` (the hour's land tint), which the PSP had skipped. Interior scenes are unchanged (land tint 1, side light 0). A/B captures of the town's west-facing walls are unchanged because those facets point away from the side sun; their hard facets are the inherited baked face/vertex shading, not a PSP light-path bug. The term matters on east-facing walls and at night lamps.

**Terrain wedges are data, not a PSP shadow path.** A ray-hit audit of the town sampled the actual base layer under a dark wedge and under a bright ground patch: both hit `tx_bc_moss.ptx` with vertex colours ~250; the wedge texel is `(24,52,49)` and the bright patch `(49,80,82)`. The expected `texture x vertex colour` matches the rendered wedge. The dark triangles are the converted moss texture and the inherited per-chunk texture-layer approximation; they are not a missing texture, bad depth or a PSP-only effect. This is documented as a converter/lighting limitation, not claimed fixed.

**Viewmodel.** The converted chargen save sheaths the weapon (`ViewModel::update` correctly hides `VM_NONE`). Verification builds now honour `host0:/mwpsp-force-play.txt` (AUTOINPUT only): menus enabled, `weaponDrawn=true`, `vm.action=VM_IDLE`, `sheatheTimer=0`. The viewmodel then logs **15 mesh draws**; the PSP path was missing the 3DS view-model depth squeeze (`C3D_DepthMap(-0.1, 0.9)`). `pspRenderViewModel` now clears the world depth, draws the arms with their own depth, and uses a 75° first-person projection (the arms sit just below the world camera's 60° view). Evidence: `/tmp/mwpsp-vm-window.png` shows the Imperial arm and iron dagger in the office, fully textured. No fullscreen was used.

**Inventory icons and button badges.** `drawPspInventory`, `drawPspContainer` and `drawPspBarter` now load the original item-icon pages on demand (three-page cache, 256×256 pages, 8×8 icons) and draw each row's `Object::iconIx`. The shared `uiText` path detects button words in hints (`CROSS`, `CIRCLE`, `SQUARE`, `TRIANGLE`, `TRI`, `START`, `SELECT`, `DPAD`, `L`, `R`, arrows) and draws coloured PSP badges (X/O/square/triangle/L/R/d-pad) instead of the words. Evidence: `/tmp/mwpsp-inv-evidence.png` — Iron Dagger, Common Pants, Common Shirt and Common Shoes rows with icons, and X USE / square DROP / triangle ENCHANT / L + d-pad QUICKKEY / L + triangle CHARGE / O BACK badges. The office also shows the forced viewmodel arm behind the panel.

**HUD boxes and icons (superseded by the original-layout section above).** `drawPspHud` now shows the equipped weapon and selected spell in a bordered box (weapon icon from the item pages), up to six active-effect icons at the top right, the sneak icon when sneaking, the original health/magicka/fatigue `icons\k` pictures beside the bars, and a scrolling compass tape with ticks, N/E/S/W and the original rose, the cell name (the local part of a long region/cell name), a spell-cost bar under the spell, a weapon-charge bar under the weapon icon, aimed-actor name + red health bar over the crosshair, and the breath/drowning bar. The item-icon page cache now stays resident during play for these HUD icons. Evidence: `/tmp/mwpsp-hud16.png` shows WATER SPEAR + the weapon charge bar, DRAIN DEST + the spell-cost bar, the compass tape + E, BREATH, CENSUS AND EXCISE OFFICE, GANCIELE DOUAR + red health and the three bar icons. The verification force-play file equips the first charge-bearing enchanted weapon, selects a costed spell, points the HUD target at an actor and sets breath for the capture; the log records `hud: weapon charge 150/150`, `hud: spell drain destruction cost 56, magicka 60`, `hud: compass tape 160x26 yaw 1.57 heading E`, `hud: target Ganciele Douar hp 170/170`, `hud: breath 10.0`, `hud: cell Census and Excise Office` and `hud: weapon water spear icon 641, spell drain destruction icon 532, effects 1, sneak 0`.

**Title contrast.** The full-screen title art put the menu over the bright logo, hiding New. Each menu button now draws a translucent dark plate under its art; the logo stays visible between buttons and New/Load/Options/Credits/Exit gain their own background. Evidence: `/tmp/mwpsp-title-final5.png`.

**Audit.** `tools/test/psp_render_audit.py` now accepts `--expect-inventory`, `--expect-viewmodel`, `--expect-animation`, `--expect-icons` and `--expect-hud`, combines evidence from multiple logs, and fails on UI load errors. The office logs contain `profile state: ... screen 4`, `viewmodel draw: 15 mesh draws`, `actors 6.94 ... deform 1.35`, `ui: item icon page ...`, `ui: button-word hints use PSP badges` and `hud: weapon iron dagger ... effects 1`. Final run:

```text
python3 tools/test/psp_render_audit.py --data /tmp/mwpsp-psp128 \
  --expect-inventory --expect-viewmodel --expect-animation --expect-icons --expect-hud \
  --log /tmp/mwpsp-inv3/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log \
  --log /tmp/mwpsp-hud9/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log \
  --screenshot /tmp/mwpsp-inv-evidence.png --screenshot /tmp/mwpsp-vm-window.png \
  --screenshot /tmp/mwpsp-hud16.png --screenshot /tmp/mwpsp-title-final5.png
RENDER AUDIT: NO ISSUES FOUND
```

The 128-texel package remains the PSP default for memory; the 256 package was used only because the 128 tree in `/tmp` was cleaned before the final visual captures. The cell/UI asset audit still passes for all 57 cells.

**Builds.** Strict `build/psp-ui-release15/EBOOT.PBP` is **2,500,288 bytes** (no profile, autoinput, chargen or capture flags). Verification `build/psp-capture-ui/EBOOT.PBP` is 2,514,600 bytes; the direct town capture build is 2,504,696 bytes. The viewmodel/inventory/HUD captures are verification builds; the release carries the same renderer/UI code.

**Limitations.** The per-button plates keep the logo but New still sits over the logo's title line (it is legible on its plate). The HUD was later moved to the exact OpenMW 65×12 composition and the minimap landed; see the handoff above. The remaining GUI gaps are listed there and in [research/M4_UI_GAP.md](research/M4_UI_GAP.md). The inventory header's Magic Cards glyphs show the font's baked shadow (inherited). The terrain's texture-layer edges and the far (>400 unit) deferral policy are the known converter/streaming limits. Physical PSP L4/L5, real GE/VRAM and Memory Stick timing remain pending. Dialogue reward and character-creation icon widgets are still tracked GUI gaps.

## Handoff 2026-12-13 (M4 rendering audit; 128-texel PSP profile; L3 clean)

Branch `psp/render-texture-correctness`, worktree based on `929d050` with uncommitted changes. PPSSPP 1.20.4 with a locally regenerated PSP package at `--max-tex 128` (the new PSP default). **L1/L2/L3 PASS** for the rendering audit; **L4/L5 NOT RUN**.

**Texture residency fixes.** The 256-texel Seyda Neen cell holds 5,895 KB of textures beside its geometry and actors; only 3,584–3,744 KB fit, so 76 textures were deferred and drawn in vertex colours. That was the cause of the pale walls and the white/green triangular roof patches. The PSP converter now defaults to a 128-texel world-texture edge (the 3DS profile keeps 256), the streaming reserve is 64 KB instead of 256 KB, and the per-cell cap is 4,096 KB instead of 3,584 KB. In the audit run the cell loaded **0 missing, 28 far textures deferred**; the streaming pass held **203 resident textures (3,965 KB) with 904 KB free**, and **no texture within 400 units was deferred**. Roofs, walls, ground and doors keep their pictures.

**Overlap fixes.** The exterior fallback no longer draws coarse terrain for loaded cells or for the 3×3 streamed area around the camera, and it no longer draws a neighbour's simplified distant buildings inside that area. Those coarse surfaces could win the depth test over the detailed cell and cover it with large untextured polygons. The distant land beyond the streamed area still draws.

**Other checks.** The first-person viewmodel is invisible in the chargen save because `weaponDrawn` is false during character generation (`ViewModel::update` correctly clears `visible` in `VM_NONE`); the 12 meshes and dagger load, so this is game state, not a missing mesh. Actor animation ran in both scenes (`actors` draw 5.5–6.8 ms, `deform` 0.4–0.5 ms per frame); a second town frame shows an NPC walking into view. The interior shows the office, NPC, furniture, candles, tapestries and HUD bars fully textured.

**Final audit.** `python3 tools/test/psp_render_audit.py --data /tmp/mwpsp-psp128 --log .../boot.log --screenshot ...` checks every cell texture file, every batch texture index and triangle index, all UI atlas/font/icon/menu files, the runtime log and the screenshots. The last run printed **`RENDER AUDIT: NO ISSUES FOUND`**. Evidence (local, not committed): `/tmp/mwpsp-town-final1.png`, `/tmp/mwpsp-town-final2.png`, `/tmp/mwpsp-office-128.png`, `/tmp/mwpsp-office-128b.png`, `/tmp/mwpsp-psp128/`, and the boot logs under `/tmp/mwpsp-town-final/` and `/tmp/mwpsp-office-128/`.

**Builds.** Strict release `build/psp-ui-release3/EBOOT.PBP` is **2,485,904 bytes** (no `MWPSP_PROFILE`, `MWPSP_AUTOINPUT` or `MWPSP_CHARGEN_DONE`). Verification town `build/psp-verify-town/EBOOT.PBP` (2,500,864 bytes) and direct office `build/psp-verify-office/EBOOT.PBP` (2,501,024 bytes) carry only the profile/script flags needed for L3.

**Limitations.** The terrain's baked vertex-colour shadows are still very dark and hard-edged in places (inherited MW3DS/Morrowind lighting approximation, not a missing texture or geometry hole). Textures farther than 400 units may remain deferred until the player approaches; the 28 deferred in this cell are all outside that radius. Physical PSP L4/L5 and real GE/VRAM sampling remain pending.

## Handoff 2026-12-13 (M4-UI full original theme conversion; font and frames; L2 only)

No PPSSPP run was made for this change, by the maintainer's instruction. Branch `psp/render-texture-correctness`, worktree based on `929d050` with uncommitted changes. The previous title/game-menu L3 evidence predates this work; the new font/frame code has **L2 only** and visual verification is **NOT RUN**.

- **Full static UI conversion.** `build_ui_psp` now emits the complete original static theme: 737 item icons in 12 PTX1 pages, 39 window frame pieces, 130 individual menu/HUD textures (bars, scrollbars, dots, dividers, target, compass, cursors, scroll, all `menu_*` files), 39 `icons\k` attribute/skill/HUD icons, four original fonts (Magic Cards, Century Gothic regular/big, Daedric; Magic Cards is A8-in-T8, 311 glyphs), the 7 menu-button images, and 18 `[Font Color]` colours. `artassets.py` also emits PTX1 for the title logo, 11 loading splashes, 21 level-up pictures, 35 book pictures, 14 book/scroll/button pieces, 13 birthsign constellations and the sneak eye. Bink movies (intro, menu background loop, credits) remain unconverted. The local `out/region9` package carries all static assets in `game.json`/`game_ui.json` and `art/`; 1,543 objects have icon indices and the six school icons are set. All assets derive from the player's own installation and stay local. The complete gap list is in [research/M4_UI_GAP.md](research/M4_UI_GAP.md).
- **Runtime font/frames/HUD.** `pspThemeText` draws UTF-8 text with the original glyph metrics; `uiText` uses it automatically whenever the theme is open and falls back to the 5×7 font otherwise. `pspFrame` draws the original 9-slice `menu_thin_border` / `menu_thick_border`. `pspUiThemeTick` loads the font and frame atlas only while a menu or message is up and releases them on returning to play. Message boxes, confirmations, Options and the save/load list use the frame+font. The title draws the original Morrowind logo picture, menu focus uses the original `_over` button art, and the HUD bars/crosshair use the original `menu_bar_red/blue/green`, `menu_small_energy_bar_*` frame and `target` textures. `gameLoadUiTheme` now falls back to `game_ui.json`, which is where a normal conversion splits the `ui` section; without that fallback a fresh package would have lost the title menu/logo. Other screens render their text in Magic Cards but still use the port's panel layouts and do not draw item icons.
- **L1 PASS.** `python3 -m py_compile tools/convert/psptexture.py tools/convert/uiassets.py tools/convert/level.py`; PTX headers checked for font (format 3, 256×256, alpha 0–255, palette white with alpha), atlas/menu/icons (format 2, 256×256); `psp_texture_profile.py` and `psp_asset_manifest.py` pass.
- **L2 PASS.** Strict `make -j8 -f Makefile.psp PSP=1 BUILD=build/psp-ui-release2 TARGET=build/psp-ui-release2/mwpsp-bootstrap` emitted a 2,485,776-byte EBOOT.PBP. Diagnostic with `BUILD=build/psp-ui-test ... MWPSP_PROFILE=1 MWPSP_AUTOINPUT=1 MWPSP_LOG_KB=512 MWPSP_BOOT_MENU=1` emitted a 2,499,824-byte EBOOT.PBP.
- **L3/L4/L5 NOT RUN.** No emulator or hardware run for the font/frame change. The earlier L3 menu flow (title New, Save/Load, Quit-to-title, title Load) used the 2,465,776/2,480,016-byte build before this code and remains valid only for that build.
- **Remaining.** The audit in [research/M4_UI_GAP.md](research/M4_UI_GAP.md) lists the exact gaps: HUD weapon/spell/sneak/effect boxes and minimap, original energy-bar 9-slice frame, per-window layouts/icons for inventory/dialogue/journal/book/map/character creation and services, Century Gothic/Daedric font routing, book/loading/level-up/birthsign art use, scrollbar/checkbox/slider/pressed states, menu video/credits and physical PSP validation. The next work is in [BACKLOG.md](BACKLOG.md).

## Handoff 2026-12-13 (M4-UI: original title and game menus)

Branch `psp/render-texture-correctness`, worktree based on `929d050` with uncommitted changes. PPSSPP 1.20.4 with the local `out/region9` package, patched locally with the new UI atlas. **L3 PASS** for the title/game menu flow; **L4/L5 NOT RUN**.

**What changed.**

- `tools/convert/uiassets.py` now builds a PSP UI theme. It reads the player's own `textures/menu_newgame`, `menu_loadgame`, `menu_options`, `menu_credits`, `menu_exitgame`, `menu_return` and `menu_savegame` images, scales the original 128×64 art to 96×48, and packs it into a 256×256 PTX1 RGBA4444 atlas at `ui/menu.ptx` (131,092 bytes). `level.py`'s PSP branch calls `build_ui_psp` instead of writing an empty `ui` section. The labels are part of the art, so the menu wording does not depend on a re-typed font.
- `source/mwgui/uitheme.hpp` and `source/mwworld/esmstore.cpp` carry `menuFile`, `menuW`, `menuH` and `menuPieces` in `UiThemeDef`; `gameLoadUiTheme` accepts a menu-only theme (the title screen loads before a cell exists).
- `source/psp/cell_runtime.cpp` has the original title and game menu screens. `MWPSP_BOOT_MENU` (default 1) boots to the title menu before loading a cell; direct-start verification builds set it to 0. Main menu: **New, Load, Options, Credits, Exit**. In game: **Return, New, Save, Load, Options, Quit**. The title menu is bottom-centred with the version line bottom-right; the game menu is vertically centred over the paused scene. Save and Load are shown dimmed when unavailable, as in the original set. New and Quit ask for confirmation; Quit returns to the title screen (the manual's "Quit returns to the Start screen"), and the menu atlas is freed before a cell loads.

**L3 flow (PPSSPP).** The title loaded the original atlas (`ui: original menu buttons 256x256 ... 7 pieces`), New started the census office at `-48,-135,192` with `MWPSP_CHARGEN_DONE`, the game menu opened with original art, Save wrote 7 KB in 30 ms, Load restored the same office and feet, Exit confirmed and returned to the title, then the title's Load reopened `save_001` and resumed at `-48,-135,192`; the runtime exited cleanly at 65.1 s. The final run used the Dec 13 2026 17:55:35 build (2,465,776 / 2,480,016-byte EBOOTs). Local visual evidence: `/tmp/mwpsp-menu5.png` (title), `/tmp/mwpsp-game-menu2.png` (in-game), `/tmp/mwpsp-confirm.png` (in-game New confirmation; its footer is shortened after that capture). Game data, saves and screenshots stayed local.

**Verification.**

- **L1 PASS.** `python3 -m py_compile tools/convert/uiassets.py tools/convert/level.py`; `python3 tools/test/psp_texture_profile.py` (4 tests); `python3 tools/test/psp_asset_manifest.py` (3 tests).
- **L2 PASS.** Strict: `make -j8 -f Makefile.psp PSP=1 BUILD=build/psp-ui-release2 TARGET=build/psp-ui-release2/mwpsp-bootstrap` emitted a 2,465,776-byte EBOOT.PBP with the title menu enabled. Diagnostic: `BUILD=build/psp-ui-test TARGET=build/psp-ui-test/mwpsp-bootstrap MWPSP_DATA_ROOT=host0:/data MWPSP_START_CELL=seyda_neen__census_and_excise_office MWPSP_CHARGEN_DONE=1 MWPSP_PROFILE=1 MWPSP_AUTOINPUT=1 MWPSP_LOG_KB=512 MWPSP_BOOT_MENU=1` emitted a 2,480,016-byte EBOOT.PBP. A direct-start build with `MWPSP_BOOT_MENU=0` also compiled and started the office at `-48,-135,192` and exited cleanly, so scripted route work keeps its old entry point. The artifact-free build with no `manifest.json` still takes the synthetic renderer path.
- **L4/L5 NOT RUN.** Physical PSP-2000/3000 remains unavailable.

**Limitations of this slice.** The original title background video and credits movie are not converted for PSP, so the title uses the dark screen and Credits reports that the movie is unavailable. Focus is a gold outline rather than the original `_over` button art (the normal art is packed to keep the atlas at 128 KB). The save/load list, Options, message boxes and the other windows still use the port's layouts; the original Magic Cards font and 9-slice window atlas are converted by `uiassets.py` for 3DS but are not wired into PSP yet. An old package without `ui/menu.ptx` falls back to text buttons. The in-game New confirmation was displayed and captured; its **Yes** branch was not completed (title New and Quit exercise the same start/teardown helpers). The next M4-UI slice is the original font/frames and the message-box/save/options windows.

## Handoff 2026-12-13 (M4 census office ↔ Seyda Neen round trip, saves on both sides)

Branch `psp/render-texture-correctness`, worktree based on `929d050` with uncommitted changes. PPSSPP 1.20.4 with the local `out/region9` PSP package, one isolated emulator profile per run. **L3 PASS** for the route and both reloads; **L4/L5 NOT RUN**.

**Route and controls.** A scripted pad (`MWPSP_AUTOINPUT=1`) started in the census office at its converted entry, walked the office path, opened the hall door with Use, and left through `chargen door exit`. It saved and reloaded in Seyda Neen, returned through `ex_nord_door_01`, saved and reloaded in the office, then repeated the round trip. The shared `Session` activation path logged every transition:

```text
use: tap on 5 (chargen door exit)
door: chargen door exit -> Seyda Neen (unconverted 0, grid 1, index 243)
travel: Seyda Neen in 4869 ms, feet -11056 -72286 190
...
use: tap on 20 (ex_nord_door_01)
door: ex_nord_door_01 -> Seyda Neen, Census and Excise Office (unconverted 0, grid 0, index 1)
travel: Seyda Neen, Census and Excise Office in 5505 ms, feet 673 896 192
...
travel: Seyda Neen in 3988 ms, feet -11056 -72286 190
...
travel: Seyda Neen, Census and Excise Office in 5476 ms, feet 673 896 192
```

All four arrivals restored the exact destination feet with `controls 1`; the body settled on `ground 1` within a second. Movement after each reload changed the feet (exterior `-11056,-72286` → `-11282,-72058` and back to the door; office `673,896` → `654,896` → `345,896`), and collision ran every frame (exterior ~830–966 triangles/frame; office ~48–149). Every outdoor stage reported `1 cells loaded`; the interiors had one cell. The exterior had all 13 actors. The route ended with `bootstrap clean exit`.

**Saves and reloads.**

| Stage | Save written | Free heap before / after destructor / after start | Cell textures | Resident cells |
|---|---|---|---|---|
| Office, direct start (short run) | 7 KB in 30 ms | 131 / 6,681 / 287 KB | 2,923 KB (0 deferred) | 1 |
| Seyda Neen, first arrival | 12 KB in 56 ms | 400 / 10,392 / 990 KB | 2,727 KB (115 deferred) | 1 |
| Office, return by door | 15 KB door autosave, then 7 KB in 31 ms | 3,558 / 10,404 / 3,997 KB | 2,923 KB (0 deferred) | 1 |
| Seyda Neen, repeated arrival | no save | — | 1,614 KB (160 deferred) | 1 |
| Office, repeated arrival | no save | — | 2,923 KB (0 deferred) | 1 |

Each reload applied the save at the recorded cell and feet: Seyda Neen `-11056,-72286,190`, office `673,896,192`; the direct office run restored `-48,-135,192`. The save format was unchanged. The door autosave writes on its writer thread; the menu save is synchronous. The repeated office visit ended with `world: ext_m2_m9 objects out of memory (316, changes kept)` and `268 objects in memory, 1 cells' changes kept` under final memory pressure, but the route and both saves stayed usable.

**Headroom.** After the first cell loads, the largest-malloc probe (`linearSpaceFree`) settles at 1,840–1,872 KB outdoors and in the office; the office also reports 5,648 KB linear free on the very first start. The newlib free-inside-arena figure is much lower (58–159 KB after textures) and is not total free memory. The second outdoor arrival is the tight case: its per-cell texture budget fell to 1,614 KB of 3,584 KB because the largest free block was 1,840 KB, so only 73 of 233 town textures were resident (137 on the first arrival, 3,104 KB). Repeated transitions therefore reduce texture residency before they fail; no unbounded growth or crash was observed.

**Frame time (PPSSPP only, not PSP performance).** Steady office frames were 16.6–16.9 ms (update 1.4, draw 3.6–3.8, vblank ~11). Seyda Neen frames were 51–52 ms (update 4.6–5.7, draw 24–25, vblank ~22). The first seconds after each load include 4.9–5.6 s emulator stalls (PPSSPP shader/load), excluded from the steady figures.

**New diagnostic knob.** `MWPSP_LOG_KB` sets the boot-log file cap (default 64 KiB; Memory Stick bytes only, no heap or EBOOT growth). The per-second profile report had filled 64 KiB at about 57 s and hidden the route tail; this run used `MWPSP_LOG_KB=512`. Documented in [BUILD.md](BUILD.md).

**Maintainer request — original menus (future M4-UI).** All menus, popups and the main menu must reproduce the original Morrowind presentation rather than the port's provisional layouts. The reference is OpenMW `apps/openmw/mwgui/` and its `.layout` files under `files/mygui/`; the task and acceptance criteria are recorded in [ROADMAP.md](ROADMAP.md). It is a future presentation task and does not change this route's gameplay evidence.

- **L1 PASS.** `python3 tools/test/psp_cell_collision.py`, `python3 tools/test/psp_collision_grid.py`, `python3 tools/test/psp_texture_profile.py`, the save replacement/recovery test in [BUILD.md](BUILD.md), the `tools/test/psp_uv_animation.cpp` host check, `tools/test/data_path_safety.cpp`, and the host manifest validator against `out/region9` all passed.
- **L2 PASS.** Strict: `make -j8 -f Makefile.psp PSP=1 BUILD=build/psp-route-release2 TARGET=build/psp-route-release2/mwpsp-bootstrap` emitted a 2,445,408-byte EBOOT.PBP. Diagnostic: `make -j8 -f Makefile.psp PSP=1 BUILD=build/psp-route2 TARGET=build/psp-route2/mwpsp-bootstrap MWPSP_DATA_ROOT=host0:/data MWPSP_START_CELL=seyda_neen__census_and_excise_office MWPSP_CHARGEN_DONE=1 MWPSP_PROFILE=1 MWPSP_AUTOINPUT=1 MWPSP_LOG_KB=512` emitted a 2,459,552-byte EBOOT.PBP.
- **L3 PASS, route.** Evidence is local at `/tmp/mwpsp-route-full/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log` (1,371 lines) and the office-only run at `/tmp/mwpsp-route2/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log`. Converted game data and saves stayed outside the repository.
- **L4/L5 NOT RUN.** Physical PSP-2000/3000 remains unavailable here. The work list is in [BACKLOG.md](BACKLOG.md); the original-menu fidelity task is tracked as **M4-UI** in [ROADMAP.md](ROADMAP.md).

## Handoff 2026-12-13 (M4 exterior save and reload)

Branch `psp/render-texture-correctness`, worktree based on `929d050`. This entry supersedes the earlier save-load results below.

- `World::freeAll` clears the current-cell selection during teardown so the streaming guard releases that cell's geometry and actors. In the baseline save replay, the free-heap reading after the session destructor rose from 4,193 KiB to 11,582 KiB with this fix alone.
- Exterior saves identify the grid under the player's feet. Reload resolves that grid before opening a cell, including for older saves that name the adjacent grid. Interiors use their saved cell identity. The save format stays the same.
- PSP cells load geometry, collision and actors before assigning optional texture residency. The loader measures available heap without adding overlapping free-space figures and reserves 2 MiB for subsequent work. The initial and streaming residency limits count actual PTX payload bytes, including shared handles. Distant terrain reuses its file-backed index on reload.
- **L1 PASS.** `python3 tools/test/psp_cell_collision.py` covers the valid and corrupt cell fixtures, exact-fit and too-small texture caps, and shared texture lifetime. `python3 tools/test/psp_collision_grid.py`, `python3 tools/test/psp_texture_profile.py`, and the PSP save replacement test in [BUILD.md](BUILD.md) also passed. The modified shared units passed a host syntax check using the native 3DS stubs.
- **L2 PASS.** `make -j8 -f Makefile.psp PSP=1 BUILD=build/psp-save-release TARGET=build/psp-save-release/mwpsp-bootstrap` emitted the ELF, map, and 2,445,408-byte EBOOT.PBP. The diagnostic build uses `BUILD=build/psp-save-verified TARGET=build/psp-save-verified/mwpsp-bootstrap MWPSP_DATA_ROOT=host0:/data MWPSP_START_CELL=ext_m2_m9 MWPSP_CHARGEN_DONE=1 MWPSP_PROFILE=1 MWPSP_AUTOINPUT=1`.
- **L3 PASS for repeated legacy reload.** PPSSPP 1.20.4, local PSP `region9` conversion, and the pause menu's Load Game flow. A local copy of a save stored `ext_m2_m10` with coordinates inside `ext_m2_m9`. Two consecutive loads opened `ext_m2_m9` first and entered with one resident cell, all 13 actors, 3,584 KiB of town textures and distant terrain. Both restored the saved position and accepted controller movement. The runtime exited cleanly. The startup free-heap readings after reload were 390 and 388 KiB, so arrival still has a narrow margin. Evidence is local at `/tmp/mwpsp-save-check.hakuiyq1/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log`.
- **L4/L5 NOT RUN.** The next M4 check is a controller-driven census office exit and return, with saves on both sides and repeated transitions. The next work is in [BACKLOG.md](BACKLOG.md).
- **Maintainer request (recorded 2026-12-13):** the native PSP menus, popups and main menu must reproduce the original Morrowind UI rather than the port's re-invented layouts. Tracked as **M4-UI** in [ROADMAP.md](ROADMAP.md), with OpenMW `apps/openmw/mwgui/` and its `.layout` files as the reference; it does not block the current door/save slice.

## Handoff 2026-12-13 (Fargoth's dialogue, a written save, and the draw cost that sorting did not move)

PPSSPP (L3) only; physical PSP (L4/L5) still **NOT RUN**.

**Dialogue with a walking NPC.** The harness gained `goto npc <id>` and `face npc <id>` (the live
position each frame, `World::findRefAnywhere`, waiting rather than "arrived" when the ref's cell is not
read) and `talk <id>` (the Use action on that reference, through the same `Session::playerActivate` the
ray calls; a dev step, not a player input). In Seyda Neen:

```
use: tap on 4 (fargoth), controls 1
profile state: screen 1 menu 1 dialogue 1 ... yaw -1.405
dialogue: the talk read 0 topics back whole (0 KB) and probed 6 (163 responses walked, 33 decoded), 2 reads of the card, 92 ms
```

Fargoth's greeting and topics render (PERSUASION, RING); DOWN + CROSS fetches the RING response.

**A save is written.**

```
save: ms0:/PSP/GAME/MWPSP/saves/save_001.json written (Seyda Neen): 11 KB in 54 ms
      (put together 3, packed 23, card 28), file 3 KB, 1 cells' changes kept, 24 refs changed
```

Loading it back in the same session is **not verified**. `TextureCache` had no destructor (a torn-down
session dropped its entry pointers and left their textures allocated); it now frees them, and the reload
drains after the destructor. The measured stages:

```
reload: free before shutdown            893 KB
reload: free after shutdown (cells)   3,072 KB
reload: free after the session        4,189 KB destructor
world: outside in Seyda Neen (0 cells loaded), linear free 32 KB
```

The reload's fixes so far: `cellLoad` now takes its texture budget from the heap it actually finds
(largest block + spare, less a reserve; 4 MB normally, 8 MB when a save is loading), and a save's load
frees the distant land before reading the cell and skips it for that session. The saved cell now loads
with 0 missing textures and the session starts:

```
cell: ext_m2_m9.cel: texture budget 855 KB of 3584 KB: the heap has 9047 KB for everything
cell: ext_m2_m9.cel: 336 batches, 85,438 tris, 13 actors, geometry 1,938 KB,
      textures 866 KB (0 missing, 196 deferred)
world: outside in Seyda Neen (1 cells loaded), linear free 688 KB
cellmem: Seyda Neen entered, 224 KB linear free: textures 1412, cells 1938, actors 1125, sounds 247 KB
frame 55.4 ms (update 30.2, draw 11.5)  [the first seconds, while the save's objects stream in]
```

The reloaded session **is at the saved position and playing**:

```
profile state: screen 0 menu 0 ... cell Seyda Neen grid -2,-9
               player=(-10826.65,-71259.99,187.08)
frame 55.4 ms (update 30.2, draw 11.5)   [first seconds after the load]
```

But the same save writes cell `ext_m2_m10` while the player stands in `ext_m2_m9` (the world's current cell
did not follow the feet on this start path), so the load enters `m2_m10` and then streams `m2_m9`: two
cells, 0 KB free, 196 deferred textures and 55 ms. The saved cell and the saved position must agree, and the
second cell must not load, before the reload meets the 30 fps and fidelity goals; that is the next fix.

**Draw cost did not move.** The batches now draw in a texture-sorted order (`Cell::drawOrder`) and a batch
whose nearest point is past the cell's fog end is skipped; at Fargoth's corner the frame stayed
**33.8-35.2 ms** (draw 14.4-14.8, actors 7.2-7.4) against 33.2-34.4 before. The converter already grouped
textures; the actor expansion of the two or three people in view is the remaining cost, and the square
can reach 54 ms with thirteen actors. 30 fps is still not met there.

## Handoff 2026-12-13 (Seyda Neen enterable on a texture budget; actors culled; the live-read palette fault)

PPSSPP (L3) only; physical PSP (L4/L5) still **NOT RUN**.

**The town cell loads and plays.** Seyda Neen's `ext_m2_m9` is 233 textures, 5,895 KB, beside 5.7 MB of game tables.
Loading all of them ran the heap dry (`18,331 KB in use`, `new` for 203 KB returned null) and the game stopped before
its first profile second. The loader now reads to `g_profile.cellTextureBudget` (3.5 MB on PSP, unlimited on 3DS),
nearest the player's feet first; the rest are deferred and drawn in their vertex colours:

```
cell: ext_m2_m9.cel: 336 batches, 85,438 tris, 13 actors, geometry 1,938 KB, textures 3,594 KB (0 missing, 80 deferred)
start: Seyda Neen, chargen skipped, feet -12104 -74572 364
bootstrap clean exit
profile body: swim 0 ground 1 vz 0 waterZ 0
```

**Actors no longer expand off-screen.** A box around each actor is frustum-tested before its meshes are expanded; in the
square that took actors from 19.8 ms to 1.0 ms a frame:

```
before  frame 54.5 ms  draw 27.3 (actors 19.8, expand 19.4)
after   frame 25.8-29.5 ms  draw 8.9-12.4 (actors 1.0, expand 5.7 with the player's body)
        standing in the square: 17-19 ms
```

**The heap probe is out of the streaming pass.** `heapLargestBlock()` (13 real mallocs, one a failed 128 MB request that
took a third of a second on a full heap) ran every half second and showed as 20-28 ms a frame of "stream". It is probed
every ten seconds now; steady state is 0.07-0.10 ms.

**The rainbow walls were a use-after-free, now fixed.** `cellFree` released *every* name in `cell.textureNames`. A
deferred texture has a name and no handle, so that release took a reference off a texture another cell or an actor still
held and freed it under the GE; the resident-bytes line's absurd totals (777,637 KB / 4,094,046 KB) came from the same
freed handles. `cellFree` now releases only slots that hold a handle, and streaming reads are clean:

```
tex: 157 resident textures (3,581 KB) across 1 cells, free 1,184 KB
tex: 179 resident textures (4,068 KB) across 1 cells, free   882 KB
```

`g_profile.cellTextureStreaming` is on: the town's textures follow the player (the screenshot at Fargoth's corner shows
the stone tower, timber walls, ground and people correctly textured; only the far end of town stays in vertex colours).
A 3.0 MB budget was tried for headroom and starved the view model instead (`no block of 227 KB`, 16 KB free), so 3.5 MB
stays. The worst spot measured in Seyda Neen is **33.2-34.4 ms** a frame (update 3.0, draw 14.4, vblank 15.3-16.8) — 29-30
fps, not comfortably above the line; the 336 batches' state changes and CLUT loads are the next draw-side target.

**Dialogue interaction.** The harness gains `face x y` (goto's steering without the walk) so a tap can be aimed. With
it, Ergalla's dialogue rows are selected with DOWN + CROSS, and TRAINING opens with his skills and prices
(SNEAK 5 → 6, 57G) — a dialogue row's branch rendered end to end. A live training purchase and save/load are **not yet**
exercised; Fargoth wanders from his reference position, so blind aiming cannot reach him (a `face npc <id>` step using the
live actor position is the next harness addition).

## Handoff 2026-12-13 (first cell crossing, dialogue and inventory verified; Seyda Neen's texture wall measured)

Verified in PPSSPP (L3). Physical PSP (L4/L5) still **NOT RUN**.

**A boundary crossing, on the ground.** On a region package whose walkable rectangle contains the cells (`--towns "Seyda
Neen" --margin 9`: 464 cells, 277 actors, 5.7 MB of game data, 2 interiors), a scripted walk south from `ext_m7_0` across
`y=0` logs:

```
world: outside in Bitter Coast Region (2 cells loaded), linear free 8448 KB
world: outside in Bitter Coast Region (-7 -1)
profile state: t28.0 grid -7,-1 player=(-52743.59,-44.64,212.18) ...
profile body: swim 0 ground 1 vz 0 waterZ 0
cellmem: Bitter Coast Region entered, 5040 KB linear free (visit 2): textures 1737, cells 2321, actors 706
```

Two cells resident, 16 actors inflated, standing on land (not swimming, no fall, no held-at-edge), frame 26.0 ms (draw
10.1: two full cells). The earlier failures were not steering: `MWPSP_START_CELL` had selected a horizon-ring cell whose
spawn lies outside the package's walkable rectangle, so `clampPlayerToBounds` pinned the feet to the rectangle's corner.

**Neighbours wait for room for their whole read.** `g_profile.streamMinFree` is 5 MB as before and 8 MB on PSP: a 3 MB
cell begun with 5.8 MB free ran the heap to its last kilobytes (`new` for 3 KB returned null, 18.3 MB in use) and stopped
the game mid-load.

**Dialogue and inventory.** In the census office, `tap` on Socucius Ergalla gives `use: tap on 2 (chargen class)` and
`screen 1 menu 1 dialogue 1`, with a wrapped greeting, service rows and the footer legend; `circle` held opens the
inventory (`INVENTORY`, `GOLD 100`, iron dagger / common pants, shirt, shoes, `WEIGHT 3`, control hints). Screenshot
review found and fixed three UI defects: `uiText` cut every string at 30 characters (the hints ended mid-word), the 5×7
font had no punctuation at all (`LEFT/RIGHT` drew as `LEFT RIGHT`, `FILTER:` as `?? TILTED OIL`), and the filter/weight
lines overlapped the item rows. The harness's `tap` also pressed nothing; it now sends CROSS.

**The blocker this exposed — Seyda Neen's town cell.** `ext_m2_m9` (336 batches, 85,438 triangles, 13 actors) needs
**5,895 KB of textures and 1,938 KB of geometry**; with the 5.7 MB of game tables the heap is left with **416 KB**. A
session that starts inside this cell hangs before its first profile second, and no neighbour can ever load. The cells
around it (`ext_m2_m10`, 152 KB) fit, so the town itself is the pressure point — exactly where the main quest begins.

This is a maintainer decision: keeping the original textures at full resolution does not fit beside the game tables on
the PSP. The options are (a) downscale the largest tiling textures (visual compromise, needs approval), (b) keep them and
stream textures per batch from the card (no visual loss, large renderer change), or (c) 4-bit palettes where the colours
allow it (measured: only 6 of 278 textures have ≤16 colours, so this buys little).

Reproduce: `MW3DS_PROFILE=psp MW3DS_OUT=out/region9 /tmp/mwpsp-conv/bin/python tools/convert/level.py --towns "Seyda Neen"
--margin 9 --interiors office --jobs 14`, then `python3 tools/convert/palettize.py out/region9`.

## Exterior renderer follow-up

The PSP world pass now draws visible loaded neighboring cells and fills gaps with coarse terrain
from `distant.bin` and a tiled sea surface. The coarse terrain uses a single reusable CPU scratch
cell and the detailed and coarse passes share the existing view distance. Distant static objects
still need a PSP draw path.

Terrain overlays keep the converter's layer order after opaque geometry has filled depth. The blend
pass writes depth for alpha-tested surfaces and honors an actor material's explicit depth-write
setting at full opacity. The static vertex cache retains the live index buffers so that a script or
item pickup can hide geometry immediately. A two-MiB staging buffer and the existing 64-KiB GU list
are reused only after GE completion when either fills. Regular PSP conversion includes eight indexed
water frames by default.

Final rendering verification was deferred at the maintainer's request. Visual camera sweeps, cell
transitions, underwater rendering and physical PSP execution remain unverified for this change.

## Current issue triage

See [RUNTIME_ISSUE_TRIAGE.md](RUNTIME_ISSUE_TRIAGE.md) for the active opening-scene issues and per-issue evidence. The user visually confirmed the lower hull stays visible without stripes, Jiub's eyes are red, and his face is upright. Source review found the opaque texture bug: PSP PTX RGB565 encoded red and blue in opposite bit positions from PSPSDK `GU_PSM_5650`. PTX1 is version 3 and the PSP conversion cache key is version 3. The user's existing original-derived package was converted in-place by swapping only those color bitfields; raw source reconversion was unavailable because Python `miniaudio` is missing.

## Handoff 2026-12-12 (8-bit paletted textures: two exterior cells resident)

Measured first, then fixed. `ext_m2_m10` needs **4.33 MB** of textures and its neighbour `ext_m2_m9` **11.06 MB** (8.6 MB of
them not shared) at 16 bits — every one of those textures is a 256×256×2-byte blob — so the neighbour could never fit and
outdoors stayed at one cell. Halving the bytes per texel is what makes two cells possible.

- `source/platform/ptx1_format.hpp`: PTX1 gains format 3, **8-bit indices plus a 256-entry RGBA8888 palette** at the end of
  the payload (palette offset aligned to 16, as the GE's CLUT load wants it). Old packages (formats 1 and 2) are still
  valid; the version stays 3.
- `source/platform/psp_texture.cpp`: format 3 becomes `GU_PSM_T8` with `texture->palette` pointing into the same block.
  `source/psp/cell_renderer.cpp` loads the CLUT (`sceGuClutMode(GU_PSM_8888, …)`, `sceGuClutLoad(32, palette)`) before
  drawing an indexed texture.
- `tools/convert/psptexture.py`: `encode_indexed`, palette by median cut on the colours actually present, pixels mapped
  through a 5-bit-per-channel lookup. On a real cell texture: 131,092 → 66,580 bytes, **PSNR 40.1 dB**, 0.1 s each.
  `tools/convert/palettize.py` re-encodes a converted package's textures (in place or `--dry-run`, `--cell` to choose).
- `source/mwrender/objects.cpp`: the cache's byte count is now one function (`platformTextureBytes`) used by both the add
  and the release. Before that the indexed size was added and the 16-bit size subtracted, so the count wrapped to 4 GB.

Result in PPSSPP (L3), same run as before: the 278 textures of the two Seyda Neen cells went **12.7 MB → 6.6 MB**, the
first cell's texture spend fell `4,435 → 2,314 KB`, and **`ext_m2_m9` now loads whole** — `336 batches, 85,438 tris, 2 doors,
3 sky, 13 actors, collision 15,706 tris, textures 4,444 KB, 0 missing` — where before it ended at 0 batches. A screenshot of
the paletted exterior looks the same as the 16-bit one (no banding, HUD intact).

What this exposed, measured on the next run: with **both** cells in, the heap is at 48 KB, and a build that *starts* in the
bigger cell (`MWPSP_START_CELL=ext_m2_m9`) fails outright — `cell: ext_m2_m9.cel: 336 batches … textures 5895 KB` then
`world: failed to load ext_m2_m9`, `16276 KB of heap used, biggest free block 48 KB`. So the port now has two cells in the
worst case and needs the next step on memory (4-bit paletted textures, eviction of cells behind the player, or a smaller
distant-land/sound budget) before a grid boundary can be crossed in this area.

Scripted-run harness additions (`MWPSP_AUTOINPUT=1`, dev builds only): a `tap <button>` step (one frame, so the game sees
a Use tap rather than a hold) and a `goto <x> <y>` step that steers the pad toward a world point using the player's pose
(`pspAutoInputPose`, provided by the runtime). With them the door path is instrumented end to end:

```
use: tap on 8 (ex_nord_door_01), controls 1
door: ex_nord_door_01 is shut (lock 100, gate 0)
```

That door is the census office's, locked at 100 until chargen ends — faithful to the original. The office has three other
doors to Seyda Neen (unlocked), and the ship has `chargen_shipdoor`; none of those transition runs completed yet because
straight-line pursuit keeps meeting furniture and NPCs inside the office, and the exterior walk needs the memory headroom
above. That is the next task.

## Handoff 2026-12-12 (exterior check: Seyda Neen loads and renders)

Built with `MWPSP_START_CELL=ext_m2_m10` (a Seyda Neen grid cell) and run in PPSSPP. `World::load` found the cell by its
file stem, the exterior loaded (**177 batches, 51,701 triangles, 3 sky batches, 6 actors, 11,854 collision triangles,
0 missing textures**), the player stood at `(-12104.00,-74572.00,272.91)` with controls on, and a screenshot shows the
coast, trees, terrain and the HUD. Draw was 0.84 ms of cell plus 1.73 ms of actors; collision queries visited 857–1,667
triangles a frame (exteriors are larger than interiors, still far below the 5,100 the ship had before the grid change).

## Handoff 2026-12-12 (PSP allocation: cells' arena, bounded `new`, resilient log)

The port had three allocation defects that only show once a second cell has to stream in. All three are fixed; the
first two were what kept exteriors to a single cell.

- **The cells' arena was never created.** `cellArenaInit` was only called from the 3DS `engine.cpp`, so on PSP every
  cell block came from the heap and `CellScope` did nothing. `pspCellRuntimeInit` now creates a 2 MB arena before
  `World::load` (`arena: 2048 KB for the cells`). It is deliberately modest: a cell's textures are the larger half of its
  memory and must come from the heap because the GE wants them 64-byte aligned while the arena aligns to 8.
- **`new` had no PSP implementation.** The 3DS `operator new` loops until memory comes back, which on PSP is a hang.
  `source/platform/new_psp.cpp` gives PSP the same routing (cell arena while a `CellScope` is open, then the heap, then
  the arenas' spare, then the reserve once) and, if all of that fails, **logs the size and returns null** instead of
  waiting for ever. `delete` returns a block to whichever arena holds it.
- **`cellLoadHasRoom` asked the wrong question outdoors.** Its PSP branch required `pspHeapFreeBytes() > 5 MB`, but that
  function is `mallinfo().fordblks`: the free space *inside the arena newlib has already taken*, which is ~100 KB after
  the first exterior cell while 5 MB could still be allocated. It now measures `heapLargestBlock() + fordblks + the
  cells' arena's largest`.
- **The boot log disabled itself on one failed sync.** `pspLogVf` called `sceIoSync` per line and set `s_log_disabled` if
  it ever failed, which silently ended logging mid-run (a run looked crashed when it was still playing). Writes now go
  out immediately and the main loop syncs once a second (`pspLogFlush`).
- **A cell read textures before its geometry.** `cellLoad` read each batch's texture as it went, so a cell that could
  not fit its geometry had already spent megabytes of the cache. It now reads the texture names, then the geometry, then
  (only if the room is there) the textures, and asks the cache whether the room it has would hold the textures it does
  not already share: `181 of its 233 textures are new and want about 8277 KB, 3654 KB can be had: it waits`.

What is still open (R11): a neighbouring exterior cell is refused or skipped, and the reservation now says exactly why.
With the arena at 1 MB so the 5 MB gate lets the cell start: `cell: ext_m2_m9.cel: 181 of its 233 textures are new and
want about 8277 KB, 3654 KB can be had: it waits` — the cell's geometry is read and then thrown away rather than
spending the texture cache on it (before the reorder, that cell left **4,494 KB of textures in the cache, 0 batches and
48 KB of heap**). `cellmem` at the first cell reports `textures 1761, cells 1083, actors 216, distant 1, sounds 575 KB`,
so the ~14 MB in use is mostly game data plus allocator overhead, and one Seyda Neen cell's texture set (4.4 MB by the
cache's own count) is what a second cannot fit beside. The next step is texture eviction for cells out of sight (past the
fog, they cannot be seen) and a smaller exterior texture footprint in the PSP conversion profile; both need their own
measurement.

Verified after these changes: the scripted opening still runs end to end — name `"AAA"` committed, `CharGenWalkNPC`
enables the controls, and the player walks `(61.00,-135.00)` → `(67.65,-59.30)` → `(36.98,-3.48)` — with no `memory:`
line and a steady 46 ms frame.

## Handoff 2026-12-12 (collision grid, second performance pass)

Measured with `MWPSP_PROFILE=1` plus a new `profile collision per frame` line (floors, rays and the triangles the
collision grid handed them). In the prison ship the body asked the grid eight times a frame and was handed **5,100
triangles**, because the converter's grid is one cell per 128 world units (right for the land, far too coarse for an
interior whose 3,198 collision triangles then land ~200 to a cell).

`collisionRefineGrid` (`source/mwphysics/physicssystem.cpp`, called after `collisionRead` in `source/mwrender/objects.cpp`)
rebuilds the buckets at about one cell per 16 world units, at most 64×64 cells, each triangle in every cell its XY bounds
touch — the same triangles, so every query answers what it did before. `source/components/debug/profile.hpp` gains
`g_collisionTrisVisited` for the measurement.

| | Before | After |
|---|---|---|
| Collision triangles visited per frame | 5,100 | ~500 |
| Player update | 4.6 ms | 0.76 ms |
| Update | 10.7 ms | 5.3 ms |
| Frame (PPSSPP, vblank-paced at ~20 fps) | 53.4 ms | 46.4 ms |

`tools/test/psp_collision_grid.cpp` (+ `.py` runner) proves the equivalence on the host: a 876-triangle room on the
converter's 128-unit grid, refined to 16, then 1,230 floor and ray answers compared — all bit-identical, every sphere
contact flag the same, and the centre identical wherever the sample is a body's own position. It also reports the
triangles visited (10% of before). The 36 samples where a sphere is buried in a wall from outside the room push out
through whichever face each grid meets first; that ordering was never part of the behaviour.

A scripted PPSSPP run afterwards still walks the player out of the hold (`(61.00,-135.00)` → `(57.97,-95.49)` at
`moveY` 1.0, feet on the floor at -105.26), so the refined grid did not change what the body does. L4/L5 remain
**NOT RUN**.

## Handoff 2026-12-12 (performance pass, message boxes, name entry, scripted runs)
**State:** the opening is playable end to end in PPSSPP under scripted input: Jiub's greeting, the name panel, the guard's walk and tutorial messages, `EnablePlayerControls`, and walking with the nub. Frame time in the same opening scene is 51–54 ms (19 PPSSPP FPS) against 94–101 ms before. **This is emulator (L3) evidence only; L4/L5 physical PSP is NOT RUN.**

Changes since `4678025` (all on `psp/render-texture-correctness`):

- `source/psp/cell_renderer.cpp`: a cell's unchanging batches are expanded once per cell into the front of the 4 MiB frame arena and reused every frame; animated (flipbook/scrolling), transformed, tinted and overflowing draws keep the old per-frame path with a bounded fallback. 116 of 117 opening-ship batches are cached (2,360 KB), leaving 1,735 KB a frame. Draw submission fell from ~35 ms to ~6 ms.
- `source/platform/audio_psp.cpp`, `source/mwsound/soundmanager_psp.cpp`: music is handed to the mixer through a lock-free ring (`pspAudioStreamSubmit` no longer takes the voice mutex), the mixer mixes in 128-frame chunks, and the music file is read 8 blocks at a time. The sound part of the update fell from 11.5–19 ms to ~0.02 ms.
- `source/psp/cell_runtime.cpp`: new native message-box screen (script `MessageBox` text, L/R scroll, CROSS to answer) — without it the chargen escort script froze at its `MenuMode` guard and player controls never came back; name entry redrawn (letters in their own grid, SPACE/DELETE/DONE as wide buttons, cursor that enters the button row) and the 3D scene skipped while it is up; a `profile state`/`profile scripts` line for run diagnosis.
- `source/psp/autoinput.c/.h`, `MWPSP_AUTOINPUT=1`, `host0:/mwpsp-input.txt`: scripted pad input for reproducible runs (never compiled into a normal build).
- `MWPSP_PROFILE=1`: the per-second update/draw breakdown is now opt-in; the counters stay, the report does not, because it filled the 64 KiB log within a minute.
- `source/mwscript/controlextensions.cpp`: logs which script disables/enables player controls.
- `source/mwsound/soundmanager_psp.cpp`: logs each spoken line (ref, voice file, duration, subtitle).

Measurements (one PPSSPP instance per run, closed after each):

| | Before | After |
|---|---|---|
| Frame | 94–101 ms | 51–54 ms |
| Update | 18–25 ms | ~11 ms (player 4.5, world 0.7, scripts 0.3, sound 0.02) |
| Draw | 34–35 ms | ~6 ms (cell 0.7, actors 5.2, expand 3.8, deform 0.9) |
| vblank | ~41 ms | ~37 ms (now the bound) |

Remaining known costs and gaps:

- Update's largest item is the player update (~4.5 ms) followed by the interior scene/aim path (~0.9 ms); draw's is actor skinning plus submission (~5.2 ms). The frame is vblank-bound, so the next meaningful step is a hardware measurement before more micro-optimization.
- The music `fread` is still on the game thread. It costs ~0.02 ms in steady play but spikes to a few ms when refilling after a stall; moving it to its own thread is the clean fix if hardware shows it.
- The guard's visible walk-out (R7) is not yet confirmed by screenshots; his script reaches every state through `AIEscort` in the logs.
- PPSSPP shows a 6–8 s `sceDisplayWaitVblankStart` stall once after the cell loads (shader compilation); it is treated as an emulator artifact and the scripted harness ignores single frames over 100 ms so it does not corrupt a run.
- `docs/psp/BUILD.md` documents `MWPSP_AUTOINPUT` and `MWPSP_PROFILE`.

## Current handoff (2026-12-12)

**Do not treat the engine as ready for PSP release.** The latest PPSSPP run validates the specific hull edge and Jiub face/color fixes, but performance, sound/animation pacing, guard behavior, input after dialogue, name-entry layout and physical PSP compatibility remain open. PPSSPP was closed after the run.

Latest commits on `psp/render-texture-correctness`:

- `3648667 psp: establish native runtime and gameplay port baseline` — commits the existing PSP runtime port and related docs/tools that had been uncommitted in the worktree.
- `431545e psp: encode alpha textures in GE channel order` — fixes PTX1 RGBA4444 packing to PSP GE ABGR nibble order and bumps the converter cache key.
- The PTX1 schema/version follow-up bumps PTX1 and the manifest's `texture_version` to 3; runtime rejects v1/v2 assets because their RGB565 order has red and blue reversed. The matching converter/runtime fixtures and documentation are updated.

The renderer fixes already in the committed baseline include removal of GU clip-plane state that caused vertical red stripes; per-draw vertex/index storage in a bounded 4 MiB frame arena with CPU cache writeback and frame-boundary reset after GE synchronization; explicit texture-coordinate mode, unit UV scale and zero offset; sky depth-state handling; PSP CPU skinning instead of interpreting PICA packed skin vertices as float vertices; opaque/decal depth comparison adjustments; and near-plane adjustment. The user confirmed screenshots where stripes were absent, but textures/background remained corrupted. These changes have **not** produced confirmed correct final output.

Remaining rendering work should focus on measured CPU draw submission (34–35 ms/frame), actor CPU skin/pose, scene batch/object reduction and correct visibility. PTX1 v3 is visually confirmed for the eye-color symptom, but full texture/background parity and physical PSP output still need checking. Preserve source game assets; do not recolor them.

Verification for the pending PTX1 version follow-up:

- L0 source review: **PASS** for synchronized encoder, runtime decoder, manifest validator and fixtures.
- L1: **PASS** — `python3 tools/test/psp_texture_profile.py` (4 tests), `python3 tools/test/psp_asset_manifest.py` (3 tests), `python3 tools/test/psp_cell_collision.py` (1 test); strict host C++ PTX header and import fixtures both pass.
- L2: **PASS** — strict PSP build with `-Wall -Wextra -Werror`, command: `make -f Makefile.psp PSP=1 BUILD=build/psp-host0-renderfix TARGET=build/psp-host0-renderfix/mwpsp-bootstrap MWPSP_DATA_ROOT=host0:/data`; output `build/psp-host0-renderfix/EBOOT.PBP`.
- L3: **PARTIAL PASS** — one PPSSPP run using PTX1 v3; user confirmed hull clipping, no stripes, red Jiub eyes and upright face. The same run measured 10–11 FPS with long update/vblank stalls, audio underruns increased during stalls, and the user confirmed the guard still does not walk out.
- L4/L5: **NOT RUN**; physical PSP unavailable.

Next owner: continue from the issue-by-issue evidence in `RUNTIME_ISSUE_TRIAGE.md`: optimize update and draw CPU cost; profile physics, actor animation and audio; fix guard escort animation and post-dialogue controls; redesign name entry and reduce its input lag. Test a coherent set of changes once per PPSSPP run, close the instance afterward, then validate on PSP hardware. Do not claim smooth performance from emulator timing.

**Texture rendering lifetime fix:** The PSP world/actor renderer reused one expanded vertex array for every `sceGumDrawArray`. GE draw commands retain vertex pointers until `sceGuSync`, so later batches could overwrite positions, UVs and vertex colors before earlier batches were consumed. It now allocates each draw's vertices and indices from a bounded 4 MiB frame arena, with cache writeback, and resets the arena at the start of the next frame after the previous frame's GE sync. Textured draws explicitly select UV coordinates with unit scale and zero offset; sky geometry no longer writes or tests world depth. These source/build fixes are committed, but their final texture and geometry appearance remains unverified.

**2026-12-12 rendering follow-up:** The user screenshot after removing `GU_CLIP_PLANES` shows the red stripes are gone, while actors and distant ship surfaces remain visibly broken. Source inspection found that the PSP build still enabled the inherited PICA GPU skinning format, which the PSP renderer interpreted as float vertices. PSP now uses the shared CPU deformation path; the latest PPSSPP log confirms 15 CPU-skinned meshes and zero GPU-skinned meshes in the opening ship. Opaque depth comparison now uses `GU_GREATER`, decals use `GU_GEQUAL`, and the world near plane is 5 units as in the inherited renderer. A strict PSP build and PPSSPP startup passed; the appearance after these actor/depth changes is awaiting visual confirmation. PPSSPP was closed after the run.

**State:** PSP EBOOT builds and links Session start/update, shared gameplay systems, synchronous cell loading, exterior streaming, and a GU world renderer. Native UI covers guard arrest decisions, death recovery/save selection/new-game restart and end-of-game continuation, plus name entry, race/head/hair selection, class quiz/result and class-list selection, birthsign and review, basic dialogue/topic/choice, Persuasion, Barter, Travel, spell buying and spellmaking, a magic menu for learned spells/powers/enchanted items, a top-down local map with interior fog-of-war/pan/zoom, the enchanter Enchanting service, Training, smith Repair and companion Share services, container transfer and pocket looting, inventory list with inherited All/Weapon/Apparel/Magic/Misc filters and item ordering, equip/consume, single-item and counted-stack drops, repair-tool use, alchemy brewing, filled-soul-gem self-enchant and recharge actions, L+D-pad quick-key assignment, character stats with summary/attribute/skill pages, a book/scroll reader with artwork, picture tags, pagination and skill-book progression, and journal entries with questline filters/search, linked-topic navigation, and a browsable topic index/detail reader from the pause menu, including manual Save As slot creation. The native Options screen persists gameplay/audio values and applies look speed, radial dead zone and inversion; a native global world-map view draws converted base/detail PTX1 assets, saved undiscovered-cell fog and known-place labels. The user’s PPSSPP capture confirms the converted Imperial Prison Ship and player meshes render, but the single-page build flickers and shows red striping, dark/missing textures and malformed distant geometry. The green reference triangle shown in an earlier diagnostic run has been removed. The CPU-side PPM capture reads stale/incorrect framebuffer contents and is not visual evidence. The latest EBOOT uses standard GU double buffering (`sceGuSwapBuffers`) and loaded the same cell/update loop in PPSSPP; visual stability and artifact changes from that build are not yet confirmed. Other screens still need implementation; all native screens need runtime verification. UI, save/load, audio and Session gameplay have L2 build evidence. Controller-driven gameplay, UI workflows, save/load and physical PSP behavior remain unverified.

PSP cell rendering now applies inherited world-time flipbook UV offsets and per-axis scrolling, including the local map path. Host checks cover loop timing, repeat wrapping, invalid values and very large finite times (`g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/psp_uv_animation.cpp -o /tmp/mwpsp-uv-animation`, then `/tmp/mwpsp-uv-animation`); PPSSPP and physical PSP validation of the UV animation path remain unverified.

The optional bootstrap capture is enabled with `MWPSP_CAPTURE_FRAME=1` and writes the display and alternate VRAM page as PPM. Those PPMs contain only the initial clear color and are not valid visual evidence. The user’s PPSSPP screenshot confirms that the converted ship and player meshes are visible, with flicker, red striping, dark/missing textures and malformed distant geometry in the single-page build. The temporary green diagnostic triangle has been removed. The frame loop now uses the SDK’s standard two-page setup and `sceGuSwapBuffers`; its visual stability and artifact changes remain pending review. Real PSP behavior is unverified.

When a converted cell starts successfully, the bootstrap records the post-Session newlib heap arena, used/free bytes, and largest successful allocation block. The largest-block probe now tests real malloc requests up to its fixed 128 MiB ceiling instead of incorrectly capping the search at `mallinfo().fordblks`; it can grow the C heap and perturb allocator state. The 2026-12-12 PPSSPP run recorded post-startup heap and linear-memory values; no physical PSP measurement has been collected. The current PSP build includes first-person view-model and VFX sprite passes and emits a 2,402,752-byte EBOOT.PBP (2026-12-12).

The PSP GU renderer now submits the inherited first-person actor meshes after world transparency. It positions the animated rig at the camera bone, uses the shared CPU deformation and bone transforms, preserves mesh visibility/fade and weapon visibility, uses the view-model texture table, and keeps only the shield-bone mesh for the inherited idle-torch case. This is cross-build evidence only; arm orientation, depth behavior, and appearance have not been checked in PPSSPP or on PSP. The renderer also evaluates driven first-person mesh tracks and bounded first-person particle sprays; these additions have compile/link evidence only.

The cell renderer draws spell/world VFX meshes and particle sprites, creature spray sprites, and resolves magic-effect PTEX overrides through the Session texture cache. Sprites share the bounded back-to-front transparent queue and a 400-quad frame cap; adjacent sorted quads with the same texture and blend mode are submitted together. The PSP build passes, emitting a 2,402,752-byte EBOOT.PBP. The host math helper check passed earlier; VFX pixels, sorting quality and GE cost remain runtime-unverified.

A fresh local PSP-profile conversion completed on 2026-12-12 (57 cells, 2,051 PTX1 textures, local audio and manifest). The current 2,402,304-byte host0 EBOOT was then launched from `/tmp/mwpsp-host0/` beside that package in PPSSPP 1.20.4. Its log confirms converted-world startup and the Imperial Prison Ship update loop; VFX appearance and render correctness remain unverified.

## Verified checkout

- Repository HEAD: `73354ee2882c9d628471d826a953aec022e958d1` (`main`, 2026-12-06); local baseline tag: `mw3ds-baseline-73354ee`.
- Git remotes: `origin` (`git@github.com:Kenzuka/MWPSP.git`) for MWPSP and `upstream` (`https://github.com/3ds-conspiracy/mw3ds.git`) for MW3DS.
- Upstream baseline verification: local `HEAD`/`origin/main` is `73354ee2882c9d628471d826a953aec022e958d1`; queried upstream main at `6058182206fd6a7fe5425c5aad57a7ac3e879f1b` and fetched that exact SHA without merging; `git merge-base` returned `73354ee2882c9d628471d826a953aec022e958d1`. The baseline tag pins that commit. No upstream changes were merged.
- Submodules: `morrowind-optimization-patch` at `fb6e075d952c5ff659d4583a1afbf60a0dc59533`; `project-atlas` at `68a838650fb177afb5e6a63c558dc4ae6bf29b56`.
- `Makefile` requires `DEVKITARM`, includes `3ds_rules`, defines `__3DS__`, uses ARMv6K options and links Citro2D, Citro3D and libctru.
- Runtime entry is `source/main.cpp` → `appMain()` in `source/engine.cpp`. The engine and broad runtime directly use 3DS graphics, input, filesystem, timing and memory APIs.
- Shared ESM, world-store, projectile and UI-theme headers now use portable fixed-width aliases from `source/components/misc/types.hpp`; PSP GCC syntax-check passed for that header set without 3DS includes.
- Local conversion is configured through `MW3DS_MORROWIND_DIR`; the ignored `.env` points to the maintainer's local Morrowind folder. The path and its `Data Files/Morrowind.esm` were verified, and the converter resolves `Morrowind.bsa`. Compiling the asset-free engine does not require game data.
- Cell arena ownership was traced: `CellScope` routes temporary cell-load allocations into a coalescing cell arena, `CellScopeOff` keeps shared caches outside it, and cell/script arenas can supply overflow allocations. The lock and thread-ID needs now have a PSP compile path; heap integration and runtime behavior remain unverified.
- Added `source/platform/cellarena_sync.hpp` for cell-thread identity and `source/platform/mutex.hpp` for PSP lightweight mutexes while retaining 3DS implementations. The allocator and zfile reader use the mutex boundary, and portable log declarations remove their direct debug-header dependency. PSP GCC builds the allocator and file-reader objects; real lock lifecycle, heap behavior, and file access remain unverified.
- `make -f Makefile.psp PSP=1` builds the PSP gameplay archive and EBOOT with collision, ESM, zfile, scripting, world state, AI, mechanics, combat, magic, Session, actor/cell rendering, save metadata, PSP input, audio services and the native UI overlay. The active EBOOT calls `Session::start` and `Session::update`; PSP GCC compiles every `source/mwmechanics/*.cpp` and `source/mwscript/*.cpp` translation unit with warnings as errors. Runtime behavior remains unverified.
- PSP input snapshots map to shared `PlayerInput` actions. The Session update path drives shared movement, scripts, AI, combat, activation, streaming and quick-key actions. The native pause menu uses START, D-pad, Cross and Circle; save and load actions are connected to the Session save/list/restart paths, but none have runtime validation.
- PSP save replacement writes a completed temporary file first and now has a recoverable `.bak` swap path for filesystems that refuse overwrite rename. Session startup and save-list scans recover the backup when the primary file is missing. The host regression test passes for backup restoration and failed-replacement preservation; Memory Stick rename and power-loss behavior remain unverified.
- The interned string pool (`Atom`) is now part of the PSP archive and uses the existing platform mutex boundary instead of importing the 3DS `LightLock` API. It compiles for PSP, but its allocation behavior and lifetime have not yet been measured on hardware.
- The shared dialogue filter, manager, journal, keyword search and topic store now compile into the PSP gameplay archive. Dialogue spill/cache files use the platform cache path, elapsed-time measurements use the monotonic timer, and topic reloads request memory reclamation when the largest available block is too small. These modules compile only; PSP file creation, memory-pressure behavior and actual dialogue are not yet exercised.
- The converter now accepts `MW3DS_PROFILE=psp` for cell and particle textures, emits profile-specific `.ptx` names, uses the PTX1 encoder and cache, caps texture dimensions at 512, and includes the profile in the cell-cache key. It writes a versioned `MWPSP` manifest identifying MWC1 cell versions, PTX1 texture version and SND1 PCM; PSP loading validates the manifest before parsing game data. The profile writes global map/detail assets as PTX1, skips 3DS-only UI/art/movie assets and no longer requires `tex3ds` for world conversion. A full local opening-area conversion produced 57 MWC1 cells, 2,051 PTX1 textures and the manifest; all 108 opening-ship texture references resolve. The output stayed under `/tmp`; conversion does not prove PSP runtime compatibility.
- The shared cell loader and texture cache compile and link for PSP with a PTX1 reader, aligned CPU-side texture storage, cache writeback, format/length validation and deferred frees after GE synchronization. `World::load` invokes them for the configured starting cell; exterior loads use the synchronous PSP path. Deferred resource retirement runs at EBOOT shutdown but remains unmeasured on device.
- M0 source audit now traces PSP audio sample and music-block ownership, save-image/write/backup lifetimes, and cell geometry/texture/GE-buffer retirement in `PORTING_MATRIX.md`. This confirms source structure only; Memory Stick and GE/audio runtime behavior remain unverified.
- `source/psp/cell_renderer.cpp` provides a libGU renderer for ordinary cell batches, shared static placements, loaded actor meshes, swinging-door meshes and the converted sky domes. It converts packed/legacy vertices, applies the shared camera convention, binds PTX1 textures, handles basic alpha test, blending, culling and clamp state, and draws placements with transforms, baked colors and `maxDist` cutoff. It filters hidden/moved placements and actors, applies actor rigid-bone transforms, deforms skinned/morph meshes with the shared CPU path, honors actor mesh visibility/fade and weapon visibility, and uses the loaded cell's actor texture table. Door meshes use the current ref position, rotation, scale and shared World door angle. Linear GU fog uses cell/weather ranges and colors; visual parity with inherited rendering is unverified. Transparent cell batches, shared placements, actor meshes, and swinging doors now enter a 1,024-item bounded back-to-front queue keyed by view-space center; intersecting meshes may still have sorting artifacts and queue overflow fails the render; texture glow, animated particles, lights, dynamic sun/moon bodies, cloud scrolling and visual parity remain unverified. The player body is now rendered for the race preview using shared body meshes and textures; the preview has only cross-build evidence.
- The configured EBOOT initializes PSP audio and calls `Session::start(dataRoot, cellFile)`, loads the first-person view model when its converted skeleton exists, and calls the inherited `Session::update`. PSP input reaches shared movement, scripts, AI, combat, activation, streaming, weather/audio state and gameplay actions. The PSP draw path adds native resource bars, crosshair and pause/save/load menu overlays to the cell renderer. Character creation and most other screens remain unavailable, so the opening is not playable end-to-end. The shared console profile uses current free user memory and remains provisional. Converted-world startup and the Session update loop now have partial PPSSPP evidence; save-load restart, controller interaction and hardware behavior remain unverified.
- The inherited `zfile.cpp` now compiles for PSP and is included in the archive. Raw reads and whole-file `MWZ1` decompression use the PSP stdio/zlib path; it does not yet have the 3DS incremental cookie stream and can need a large contiguous buffer.
- `source/mwworld/scene.cpp` is included in the linked PSP World path. PSP cell loads are synchronous, and the room check uses PSPSDK's free-user-memory query plus largest-block/cell-arena checks. Exterior cell streaming follows the player; cross-cell door and paid-travel arrivals now call shared `Session::finishTravel` through the PSP update loop. Transition behavior and memory limits have not been run on target.
- Session-only cell-memory management lives in `source/mwbase/sessionmemory.cpp`. The PSP linker uses function/data sections and garbage collection while `source/psp/nid_keep.ld` retains import stub/NID pairs for PSPSDK's import fixup. The linked EBOOT now includes `Session::start` and `Session::update`, plus first-person resource load/free, actor equipment selection, compressed text helpers, shared player movement preparation and cell-boundary clamp. PSP drawing/UI remains outside the Session renderer path.
- The PSP target compiles and links the inherited NPC step/gravity and projectile collision/damage logic into the active Session update path. The current link map includes `Session::update`, VFX lifecycle, weather timing, ambient sound and projectile update symbols.
- PSP Session services include inherited interior map-fog reveal, visited-cell bookkeeping, queued script-menu transitions, rest handling, magic-effect flags, camera updates, cycling and quick-key use. L + D-pad dispatches quick keys from the active Session frame loop. Nearby-water ambience, region sounds, weather sounds and thunder timing now update through `Session::update`. Dynamic celestial layers and dynamic lighting report explicit unsupported-feature diagnostics; tracked spell/world VFX meshes and spell/world particle sprites now have PSP renderer paths. Creature spray sprites now share that path; magic-effect PTEX overrides are wired through the Session texture cache.
- `source/mwrender/animation.cpp` compiles for PSP using the shared cache-writeback and mutex contracts; its actor/skeleton data loader and CPU deformation path are linked into World loading/rendering. `source/mwrender/objectpaging.cpp` uses `platformCachePath` for distant-land caching, bounds grid and static-record ranges before allocation, and uses the PSP small-heap file-backed path without a full-memory fallback if cache preparation fails. Actor/door/distant rendering and runtime loading are unverified.
- Shared cell/world declarations use an opaque `TextureHandle` (an alias for `C3D_Tex` on 3DS) and `TextureCache` uses `PlatformMutex`. The PSP texture-resource implementation is in `source/platform/psp_texture.cpp`. This removes Citro3D resource definitions from the shared world header so the interpreter translation unit compiles for PSP.
- Dialogue `Word` no longer carries an unused `C2D_Text` member; its only declaration was removed after searching for all readers/writers. Widget input/list/grid/page state and save-list records live in device-header-free state headers. Shared session state uses `PlatformTexture`; the PSP texture loader and cell renderer consume its GE resource representation, while map/UI textures remain unported.
- World helper, state serialization, cell record/state, inventory, weather and global/local script translation units no longer import 3DS headers just for an unused heap symbol or unused graphics libraries. The MWC1 parser, PTX1 cache, World loader and synchronous cell lifecycle are linked into the EBOOT; broad gameplay and runtime behavior remain unverified.
- `/opt/pspdev/bin/psp-gcc` (GCC 15.2.0) and PSPSDK tools are available. `make -f Makefile.psp PSP=1` emits an ELF, map and EBOOT.PBP. The latest build links and calls both `Session::start` and `Session::update`; the current EBOOT also loaded a converted cell and ran the shared update loop in PPSSPP, with visible output and interaction still unverified.
- The bootstrap configures 480×272 GU framebuffer/depth buffers, reports free/largest heap, reports frame count with a monotonic timer, and exits on START in the renderer fallback or through the system exit callback. In a loaded game, START opens/closes the native pause menu. The bootstrap submits a synthetic indexed triangle with a generated 16×16 RGBA8888 checker texture through libGU/libGUM.
- `source/psp/input.c` samples held/pressed/released button masks and a normalized radial-dead-zoned nub vector. `source/psp/input_game.cpp` maps snapshots to shared `PlayerInput`; the Session frame loop consumes those actions for movement and gameplay. The native pause menu uses D-pad up/down, Cross to select, Circle to return and START to open/close; other UI navigation and focus remain unimplemented.
- `source/psp/log.c` writes bounded diagnostics to `ms0:/PSP/GAME/MWPSP/logs/boot.log`, rotates the prior run to `boot.previous.log`, synchronizes only per emitted diagnostic (startup and once-per-second status), and stops at 64 KiB or on write/sync failure. Logging reports unavailable storage visibly; hardware persistence is unverified.
- The bootstrap queries and displays firmware devkit version, CPU MHz, and bus MHz at startup; these are code paths only until run on a PSP.
- PPSSPP 1.20.4 offscreen ran the current asset-free EBOOT and synthetic GE fixture for at least eight seconds at 58–60 emulated frames/s (PSP 6.60; emulator reports 222/111 MHz). This is L3 bootstrap execution only; no converted game data or input was exercised, and emulator timing is not PSP performance evidence.
- PPSSPP reports 764 KiB total and 512 KiB largest through the system-memory APIs; bounded direct allocations from `PSP_MEMORY_PARTITION_USER` also max out at 512 KiB, with 1 MiB and larger requests returning `SCE_KERNEL_ERROR_MEMBLOCK_ALLOC_FAILED` (`0x800200d9`). `mallinfo()` reports a 17 KiB arena with 13 KiB used and 3 KiB free before Session starts. These pre-Session probe values do not explain the successful world load and are not a usable gameplay heap measurement. The linked PSPSDK `pspSdkTotalFreeUserMemSize` implementation stalls in PPSSPP; memory capacity and high-water marks remain unverified until allocation accounting is corrected and hardware is measured. A one-off `MEMSIZE=1` SFO build reported the same 512 KiB user-partition block and PPSSPP exited with status 139 after the synthetic fallback; the standard `MEMSIZE=2` package was restored. Large fixed heap requests also faulted and were reverted.
- The persisted PPSSPP boot log for the December 11 standard EBOOT confirms that run never attempted a converted cell: it looked for `ms0:/PSP/GAME/MWPSP/data/manifest.json`, reported the manifest absent, then ran the synthetic fixture. The local Memory Stick data directory has no PSP manifest and contains legacy `.pms`/`.pfc` cells rather than MWC1 `.cel` and PTX1 `.ptx` assets. The documented converter environment has since been restored under `/tmp`; the opening-area conversion produced a 551 MiB PSP package with 57 cells and 2,051 textures, and the host runtime manifest validator **PASS**ed against it. The generated package remains outside the normal `ms0:` tree, but was made available through PPSSPP `host0:/data` for a separate converted-world run.
- A separate `build/psp-host0/EBOOT.PBP` was cross-built with `MWPSP_DATA_ROOT=host0:/data`; `/tmp/mwpsp-host0/data` points to the converted package. A later offscreen PPSSPP launch using `host0:/data` created a complete EBOOT log and is counted as partial L3 runtime evidence. Flatpak reports an active PPSSPP instance, but this execution environment cannot attach to it (`flatpak enter` reports no such PID), and another `flatpak run` cannot allocate an instance ID. The standard `ms0:` EBOOT and saved PPSSPP Vulkan/model settings remain intact.
- The earlier temporary EBOOT copy from PPSSPP's virtual Memory Stick reached the startup probe and synthetic fallback, then PPSSPP exited with status 139. Passing the `ms0:` virtual path directly to its CLI is unsupported. The temporary copy was removed; the saved PPSSPP Vulkan/model settings were restored.
- The bootstrap SFO uses PSPSDK defaults for firmware 6.60 (`MEMSIZE=2`, expanded-memory request); physical loader/firmware behavior has not been confirmed.

## Port milestone

M0 remains incomplete because no reproducible inherited 3DS baseline build has been produced. The inherited build was probed with `make -n`; it stops at the Makefile prerequisite because `DEVKITARM` is unset, and `arm-none-eabi-gcc` is unavailable on `PATH`. The repository baseline itself is confirmed: `HEAD`/`origin/main` is `73354ee2882c9d628471d826a953aec022e958d1`, `upstream` is configured, and the local tag `mw3ds-baseline-73354ee` records the merge base with pinned upstream SHA `6058182206fd6a7fe5425c5aad57a7ac3e879f1b`. No upstream changes were merged.

M2 has an L2 cell-package loader/render integration path plus the PTX1 converter profile. A host test loads a synthetic MWC1 mesh and its sharded PTX1 texture through shared `cellLoad`, checks geometry, indices, texture data and collision, verifies shared-cache references and last-release accounting, rejects a malformed collision grid, and confirms caller cleanup releases the imported texture after rejection. The PSP PTX1 importer and host cell harness stub GU cache writeback, so GE sampling and hardware cache behavior remain unverified. PPSSPP has now loaded the converted Imperial Prison Ship cell and entered the shared game loop; visual correctness, controller actions, transitions and hardware cache behavior remain unverified.

Next: correct and measure the PSP application heap, verify controller input and visible cell rendering in PPSSPP, verify audible PCM/music behavior, then test opening-scene interactions and transitions. Use a fresh `BUILD` directory (or clean) after shared-header changes: a stale incremental object set produced an impossible inventory vector size, while a clean build loaded the same package and ran normally. No physical PSP run has occurred. The local map draws current-cell static geometry from above, uses saved interior fog-of-war, shows the player arrow, and supports D-pad panning and L/R zoom; outdoor local view is limited to the current cell and nearby doors; the global view uses converted PTX1 base/detail tiles, discovered place labels and saved explored-cell state, but is not runtime-verified. The native magic menu lists learned spells, racial/birthsign powers and usable enchanted items; Cross readies a selection, while L+D-pad assigns it to a quick key. The native race flow now selects race, sex, and inherited race/sex-specific head and hair body-part IDs before continuing. The journal filters entries by inherited questline prefixes, searches entry text/topic names from a PSP character keyboard, opens inline topic links, and shows a browsable Topics index with full topic logs; D-pad selection and L/R text scrolling are wired. The class quiz uses the inherited class scoring rule through a shared helper. The native dialogue overlay uses shared topics, dialogue choices and script callbacks, with L/R history scrolling; the native dialogue list exposes Persuasion, Barter, Travel, Spells, Spellmaking, Enchanting, Training and smith Repair when offered by the speaker; Training calls the shared ranking, pricing, skill progression, gold, and time rules, and Repair lists damaged weapons and armor and calls the shared price and repair transaction. The PSP Enchanting service supports enchanter purchases with shared item eligibility, known effects, effect-target choices, capacity/chance/price calculation and item creation rules. The inventory opens this same enchantment editor from a selected filled soul gem. Persuasion applies the shared chance, disposition, fight/flee and bribe rules. The book/scroll reader uses shared text substitutions and skill-book progression; it draws converted book/scroll artwork and picture tags, paginates two-page books, and supports page turns, take and close actions. Native inventory supports inherited All/Weapon/Apparel/Magic/Misc filters and item ordering, equip, consume, drop, stack counts, repair tools, alchemy, self-enchant, recharge and L+D-pad quick-key assignment; additional item actions may remain. The stats screen displays player resources, attributes, and all 27 skills with progress across pages. These native routes are compile-verified only. The pause menu includes magic, stats, local map, rest/wait, journal, save, save selection/loading and save-and-quit. Rest progression is shared with the desktop UI; PSP rest offers wait, rest and until-healed, cancellation, health/magicka/fatigue status, outdoor interruption and the native level-up attribute picker. These routes have only cross-build evidence. Save As allocates a fresh PSP slot while preserving the previous current slot if the new write fails; ordinary Save updates the selected slot; load reconstructs Session and tries the configured start cell if loading fails; all UI and persistence paths have only cross-build evidence. The converted Imperial Prison Ship startup completed in PPSSPP and the shared update loop logged repeated emulator frames at about 11 FPS with the audio mixer active; visible rendering and controller-driven gameplay remain unverified. Physical PSP evidence remains required before hardware readiness can be claimed.

Session integration progress: the EBOOT calls `Session::start` and `Session::update`, and now loads view-model assets when present. The update path connects shared movement, scripts, AI, combat, activation, streaming, effects state, audio state and quick-key actions. `source/psp/session_effects.cpp` carries bounded world/spell/ability/creature VFX state; tracked spell/world VFX meshes and spell/world particle sprites are drawn with animated tracks and blended sorting; sprite work is capped at 400 quads per frame and includes creature spray particles; magic-effect PTEX overrides use the Session texture cache. Native GU UI covers name/race/sex/head/hair selection with a shared-body face preview, class list/custom editing/questionnaire/result, birthsign and review; basic dialogue topics/choices and all inherited dialogue service rows, including companion Share; native Barter with staged deals/stack counts/haggling, spell buying, Spellmaking, a magic menu for learned spells/powers/enchanted items, enchanter Enchanting, Training and smith Repair; container and pocket item transfer using shared theft, ownership, weight-capacity, companion-share and corpse-disposal rules; inventory inherited filters and sort order, equip/unequip, potion/ingredient consume, single-item and counted-stack drops, L+D-pad quick-key assignment, player repair tools through shared Armorer repair rules, mortar-opened alchemy brewing, filled-soul-gem self-enchant/recharge; character stats summary/attributes/all skills with skill progress; top-down current-cell map with interior fog-of-war, panning and zoom plus global world-map PTX1 base/detail tiles, saved unexplored-cell shading and discovered place labels; book/scroll reading with converted artwork, picture tags, pagination, take/close and skill-book progression; journal quest entries with questline filters/search/inline topic links plus a browsable topic index/detail reader; and rest/wait with shared progression and the native level-up attribute picker; guard arrest pay/jail/resist, death save recovery/save selection/new chargen restart and release/end continuation. The pause menu provides magic, stats, local map, rest/wait, journal, options, save, Save As, save selection/loading and save-and-quit. All UI and persistence behavior is unverified at runtime. Dynamic sky and lights explicitly report unsupported rendering. The latest strict PSP cross-build completed on 2026-12-12 and emitted a 2,402,304-byte host0-configured EBOOT.PBP. The current PPSSPP log confirms converted-ship startup, initial scripts and repeated shared update-loop frames; rendering correctness and controller-driven gameplay remain unverified. The installed Flatpak CLI lacks `--root`, so the EBOOT was staged beside `data/` and launched on Wayland, with Vulkan falling back to GLES. Travel service selection and door/travel arrival use shared prices, time, follower handling and cell loading. These routes have cross-build evidence only; face appearance, transitions and frame cost have not been checked in PPSSPP or on hardware.

## Verification levels

- L0 source inspection: **PASS** for current source/build facts.
- L1 host checks: **PASS** for PSP manifest generation and runtime validation (`python3 tools/test/psp_asset_manifest.py`, host-compiled `tools/test/psp_asset_manifest.cpp` against both fixtures and the real converted package), synthetic world-map conversion (`python3 tools/test/psp_map_profile.py`), PTX1 pixel encoding (`python3 tools/test/psp_texture_profile.py`), PTX1 header validation (`g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/psp_texture_format.cpp -o /tmp/mwpsp-ptx1-format`, then `/tmp/mwpsp-ptx1-format`), actual PTX1 memory/file import (`g++ -DPSP -std=c++11 -Wall -Wextra -Werror -Itools/test/psp_texture/stub -Isource source/platform/psp_texture.cpp tools/test/psp_texture_import.cpp -o /tmp/mwpsp-ptx1-import && /tmp/mwpsp-ptx1-import`), MWC1 triangle-list validation (`g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/mwc1_format.cpp -o /tmp/mwpsp-mwc1-format && /tmp/mwpsp-mwc1-format`), synthetic MWC1 textured-triangle writer output (`python3 tools/test/psp_cell_profile.py`), and shared MWC1 `cellLoad` plus collision-reader valid/corrupt fixtures (`python3 tools/test/psp_cell_collision.py`: the host loader decodes a textured batch, indices, PTX1 dimensions/format/payload through the actual PSP importer and cache, confirms two cells share one allocation until the last release, verifies caller cleanup releases imported texture bytes when malformed collision data rejects the cell, and checks collision). The host harness stubs GU cache writeback; actual GE rendering and hardware cache behavior remain unverified. The `physim` executable for this run was built with system g++; the configured Zig runner could not be exercised because the `ziglang` Python module is absent. PSP save replacement/recovery also passes (`g++ -DPSP -std=c++11 -Wall -Wextra -Werror -I source tools/test/psp_save_replace.cpp source/mwstate/savemeta.cpp -o /tmp/mwpsp-save-replace && /tmp/mwpsp-save-replace`); Python syntax compilation passed for `asset_manifest.py`, `worldmap.py` and `level.py`; `tools/test/data_path_safety.cpp` rejects traversal in cell and texture paths. MWC1 and MWD1 distant-land parsing bound dimensions, file ranges and count-derived allocations; MWC1 rejects incomplete drawable triangle index lists and validates vertex indices, non-finite geometry and collision grids. These parsers still lack broader malformed-file host fixtures. PTX1 host fixtures verify RGB565/RGBA4444 byte order, stride, bounds, payload sizes, malformed headers, aligned memory/file payload copies, truncation and trailing-byte rejection. Game-data rendering and Memory Stick behavior remain unverified.
- L2 PSP cross-compile/package: **PASS**. `make -f Makefile.psp PSP=1 BUILD=build/psp-host0-current TARGET=build/psp-host0-current/mwpsp-bootstrap MWPSP_DATA_ROOT=host0:/data` completed with `-Wall -Wextra -Werror` on 2026-12-12 and emitted a 2,402,752-byte EBOOT.PBP, ELF and map. The shared `MWZ1` inflater now streams compressed files through a 16 KiB input buffer on PSP and 3DS; runtime memory savings remain unmeasured. The linked target calls `Session::start` and `Session::update`; native name/race/sex/head/hair preview/class-quiz/class-list/result/birthsign/review, basic dialogue topic/choice, Persuasion, Barter, Travel, spell buying and spellmaking, magic spell/power/enchanted-item selection and quick-key assignment, local top-down map rendering with interior fog/pan/zoom and global PTX1 map/detail rendering with saved discovery overlays, the enchanter Enchanting service, Training and smith Repair services, container transfer/pocket looting, filtered/sorted inventory list/equip/consume/drop/stack-count/repair-tools/alchemy/self-enchant/recharge/quick-key assignment, character stats summary/attributes/skills/skill progress, companion Share service, book/scroll reader with artwork/picture tags/pagination, journal entry/topic index/detail/filter/search/links, custom class editor, travel list and cell-arrival path, rest/wait and level-up paths, guard arrest/death recovery/end screens, pause menu, native gameplay/audio/look-control options, multi-slot Save As, save list, load restart and view-model setup compiled and linked.
- L3 PPSSPP: **PARTIAL** for visible converted-cell output and Session update. The user’s screenshot shows the Imperial Prison Ship and player geometry, but reports flicker; the image also has red vertical striping, dark/missing textures and malformed geometry in the distance. The latest double-buffered EBOOT loaded the manifest, 57 cells and game tables; entered the ship with 117 batches, 82,894 triangles, 3 actors, collision and no missing textures; ran startup scripts and continued the Session update loop for over 20 seconds at about 11 PPSSPP FPS. The renderer logged 117 cell draw submissions. That build’s visual stability has not been confirmed. CPU PPM capture is stale/incorrect and cannot be used to judge output. Controller input, UI, persistence, transitions and hardware performance remain unverified; emulator heap/FPS values do not establish PSP capacity or performance.
- L4/L5 PSP hardware: **NOT RUN**.
