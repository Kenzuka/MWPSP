# PSP port status

Current snapshot: 2026-12-22. `main` is pushed to `origin` (`Kenzuka/MWPSP`). Baseline upstream MW3DS commit
`73354ee2882c9d628471d826a953aec022e958d1` is tagged `mw3ds-baseline-73354ee`; inherited 3DS source is preserved.
Full build, conversion, test and PPSSPP launch commands are in [BUILD.md](BUILD.md). Open work is in
[BACKLOG.md](BACKLOG.md).

## Verified state

| Level | State | Evidence |
|---|---|---|
| L0 source inspection | PASS | Platform boundaries and ownership notes in [ARCHITECTURE.md](ARCHITECTURE.md), [PORTING_MATRIX.md](PORTING_MATRIX.md), [ASSET_FORMAT.md](ASSET_FORMAT.md). |
| L1 host tests | PASS | PTX1/MWC1 profile, manifest, map, render audit, weather-art conversion, guard-band clipping, VFX/UV animation, input mapping, texture pack, save replacement, data-path safety and converter helper checks. |
| L2 PSP build | PASS | Strict `-Wall -Wextra -Werror` release and profile builds via `Makefile.psp` (`PSP=1`); release contains zero verification hooks. |
| L3 PPSSPP | PASS for sampled flows | Scripted opening through ship, race/class creation, Census Office, Seyda Neen, dialogue/services, inventory, map, save/load and clean exit; default-level package cells load with 0 missing/deferred textures. Weather rain and ashstorm precipitation verified. PPSSPP timings are emulator-only. |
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

### Full-island conversion package (local only; streaming runtime and bounded caches landed)

- `out/full` (converted local-only, not staged, no game data in git): `--world --max-tex 128 --jobs 8` completed in
  956 s, 1.5 GiB on disk. Contains 3,290 cell files: every one of the **2,538** ESM `CELL` records (1,134 interiors +
  1,404 exteriors, 0 missing) plus 752 generated exterior grid tiles for seamless ocean/horizon; 3,524 textures;
  `tex.pak` 40,853,648 B.
- Raw ESM counts verified from `Morrowind.esm`: 2,538 `CELL`, 11,927 object records (2,675 `NPC_` + 260 `CREA`),
  2,358 `DIAL` (1,698 topic, 632 journal, 28 greeting/persuasion/service) and 23,693 `INFO`. Package exports 1,721
  runtime dialogue topics / 20,883 speaker-filtered responses and 620 journal quests; unreachable data omitted (5
  placeholder/`Alarm` topics; 12 journal quests with no script or dialogue reference).
- `python3 tools/test/psp_render_audit.py --data out/full`: `NO ISSUES FOUND`.
- **Current streaming runtime (ADR 0001 Option A, slice 2 landed):** PPSSPP `out/full` with `record_store` manifest
  loads both interiors and exteriors:
  - `imperial_prison_ship`: `world: entered Imperial Prison Ship (262 refs), textures 1196 KB, linear free 40,992 KB`
    (64 MB mode); `chargen_shipdoor` → `ext_m2_m9`: `textures 2750 KB (0 missing, 0 deferred)`, 5 cells loaded,
    `travel: Seyda Neen ... feet -8482 -73627 230`, `profile body: swim 0 ground 1`, 60 fps; ship save/load round-trip
    succeeds (`Imperial Prison Ship at 61 -135 -105`) with `audio: music music_explore_...` and streamed ambient loop.
  - direct exterior start in matching spawn cell `ext_m2_m10`: `0 missing, 0 deferred`, 36,432 KB linear free; with
    the ship save-load and repeated reloads (`save-load=4`) 19,584–19,824 KB with 9 neighbours.
  - `out/world` on `ms0:/PSP/GAME/MWPSP/data`: background worker streamed `ext_m2_m9` and neighbours at 60 fps;
    PPSSPP L3 logs `world: streamed ext_m2_m9 ... (in the background)`.
  - Bounded streamed record definitions (ADR 0001 slice 3): `GameData::trimStreamedCaches` and
    `ActorCollection::evictUnpinned` evict oldest-loaded streamed `Object`/`ActorDef` records not pinned by a live
    `Ref`, player inventory or active stream job, keeping budgets 256 objects / 64 actors (live pinned definitions are
    never evicted; boot-marked `fx` world-visual objects and player-made `mw3ds_*` objects are pinned/skipped).
    `Session::update` runs `World::trimStreamedDefinitions` on the 5 s eviction tick; eviction invalidates
    `InventoryItem::obj` caches via `g_gameGeneration`, clears `carriedLights`, and reloads evicted records on demand
    through the record store. PPSSPP L3: natural ship→Seyda Neen run `stream: evicted 149 objects, 0 actors (cache 256
    objects, 61 actors; pins 240 objects, 21 actors)`; forced-budget `stream-trim` `evicted 151 objects, 41 actors`
    (24 MB fallback: `150 objects, 41 actors`) with the exterior still `0 missing, 0 deferred` and stable frames.
  - Remaining P0-A/P2-G limits: broader main-quest/faction/escort semantic coverage (P3-B); the 24 MB fallback leaves
    ~1.2–3 MB (warns and remains playable); physical hardware L4/L5 deferred.
- **Memory Stick open-file limit + audio fix (current branch, PPSSPP L3; physical retest pending):** the user's hardware
  log for the pre-64 MB EBOOT (`f0d407…`) showed `viewmodel: no ms0:/PSP/GAME/MWPSP/data/fp/skeletons.skl` even though
  the file exists, no music opening, and the log stopped at 38.6 s (one transient `sceIoSync` failure disabled logging
  for the rest of the run). The full package adds five persistent `.mwrs` record-store descriptors plus `texts.bin`,
  `scripts.bin`, `dialogue.bin`, `tex.pak`, log and loop/music handles; the PSP allows only ~9–11 simultaneous opens
  (`SCE_KERNEL_ERROR_MFILE`, `0x80020320`), which PPSSPP's 60 handles hid. Fix: `source/platform/cardfile.*` is a
  two-slot PSP Memory Stick handle cache used by `RecordStore`, `CardText`, `scriptstore`, `topicstore` and the long
  ambient loop reader (host0 verification builds keep a game-thread loop descriptor because PPSSPP cannot chdir
  `host0:` in worker threads; `ms0:` uses the cache); `audio: music open failed` retries after releasing cached data
  handles; dirty cache files invalidate cached handles; boot now probes and logs `open-file probe ... opened N more`.
  Also fixed: title music now starts on the PSP title screen and streams via `audioUpdate()`; loop streams are mixed
  even when no music/voice is active; loop refills read full blocks instead of hundreds of tiny reads; `pspLogFlush`
  retries a failed sync instead of disabling the log; mixer output errors log once. PPSSPP L3: release/profile title
  screens log `title music: playing` + `audio: music music_special_morrowind_title.snd`; `full-ship-door`,
  `full-ship-race`, `full-ship-save-load`, `full-exterior-save-load` and `save-quest-state` (setup journal/global/equipped item persisted across save-load), `full-seyda-neen` PASS with no `card: open failed`;
  legacy `out/world` opening-duties/dialogue-topic/book/scroll/menu-save/menu-load 6/6 PASS. Physical L4 retest required.
  **Hardware follow-up log (2026-12-22, release `4e47d0…`, 24 MB fallback):** `open-file probe ... opened 9 more, next
  error 0x80020320` confirmed the PSP open-file limit; title music played, viewmodel loaded 12 meshes, ship door landed
  at Seyda Neen (`feet -8482 -73627 230`, `profile body: ground 1`), game music and ambient loops opened (underruns=1).
  The run later ended when approaching the dock guard (`CharGenRaceNPC` disabled controls) with only ~480–800 KB
  linear/heap free in the 24 MB fallback. Fix: `preloadRacePreview` now builds the preview-only body (6 visible
  meshes instead of the full 27-mesh/21-piece body — `full-ship-door` checks `playerbody: redguard male, 6 meshes`);
  `Session::openPendingMenu` on PSP frees non-current neighboring exterior cells plus idle audio/skeleton caches and
  returns deferred texture blocks when opening `SMENU_RACE` under 2 MiB free (24 MB PPSSPP run: `chargen: race menu
  freed 2 neighbouring cells`, heap free 175 KB -> 4,167 KB, race screen 30 fps); `full-ship-race` covers ship door →
  race menu. Physical retest of this 24 MB path (and enabling CFW extra memory for 64 MB mode) is still pending.

### PPSSPP L3 checks on the current code

- Seyda Neen exterior: `ext_m2_m9` 233/233 textures and `ext_m2_m10` 97/97, 0 missing/0 deferred.
- Balmora, Caius Cosades' house: 0 missing/0 deferred, 1 actor, entered cleanly.
- Arkngthand, Weepingbell Hall: 0 missing/0 deferred, 3 actors, 6 doors, entered cleanly.
- Pack-only run (no `tex/` files, only `tex.pak`): both Seyda Neen cells load 0 missing/0 deferred; no-pack fallback
  also loads cleanly.
- Music: 0.25 s synthetic tracks loop continuously for 30 s with `underruns=0`; playlist wraps to next track.
- Seyda Neen walk/turn: 56–60 fps standing/walking in PPSSPP (`CPUSpeed=333` software/OpenGL verification run), with
  compact multi-cell static caches, direct GE actor meshes, GE state caching and zero GE list flushes.
- Weather precipitation (`mwpsp-force-weather.txt` verification runs on `ext_m2_m9`):
  - Rain: 311 streaks, two far-rain sheet rings and landing splashes drawn and captured (`/tmp/weather-rain3.png`),
    `weather: precipitation Rain ...`, all required weather textures loaded, 53–60 fps in PPSSPP, no OOM after lazy art
    loading.
  - Ashstorm: 240 ash flakes and 24 dust clouds (`ash_cloud`) drawn/captured (`/tmp/weather-ash3.png`),
    `weather: precipitation Ashstorm ...`, 53–60 fps, no OOM.
  - `psp_render_audit.py --data out/world --log ... --screenshot ... --expect-weather`: `NO ISSUES FOUND`.
  - Bloodmoon Snow/Blizzard with real converter art (`MW3DS_BLOODMOON=1` into a local test package): forced Snow logged
    `weather: precipitation Snow ...` + `weather: snow_flake texture loaded` (496 KB free, 57–60 fps,
    `/tmp/weather-snow.png`); forced Blizzard logged `snow_flake` + `blizzard_cloud texture loaded` (480 KB free,
    57–60 fps, `/tmp/weather-blizzard.png`). Host `psp_weather_art.py` now covers synthetic snow_flake/blizzard_cloud.
- Long looping ambient sounds stream (`5bc8638`): `sound_fx_envrn_*` loops >=128 KB (rain, dock creak, water waves, sea)
  now feed four small audio-driver loop rings (4×16 KB + 8 KB scratch static) from the existing reader thread instead
  of the decoded PCM sound cache. Game thread opens/validates descriptors; reader refills and wraps at SND1 end;
  channels are `kVoiceCount + slot`, fully integrated with play/stop/setMix/scales/voiceUse/cache clear/exit.
  PPSSPP on `ext_m2_m9` (`Clear` + force-play): `audio: streaming loop sound_fx_envrn_rain.snd ... (slot 0)`,
  `...dockcreak... slot1`, `...watr_wave... slot0`; `cellmem ... sounds 44 KB` (was 866 KB), linear free **864 KB**
  (was 32–64 KB). The 131 KB original `ui/menu.ptx` atlas now loads (`ui: original menu buttons 256x256 ... (7 pieces)`,
  `menu: game menu opened ... original art buttons`, `/tmp/menu-loop-original.png`); HUD/icon cache still trims on menu
  open and reloads on resume. Music/weather underrun logs stayed 0 in sampled runs.
- Dynamic sky (`88f2590`): `source/psp/cell_renderer.cpp` now computes and draws the 3DS/OpenMW sun arc, glare,
  star dome (night fade), both moons (rise increments, phases, axis offset, fade angles, disk + phase picture,
  Secunda script colour) and the current/next weather cloud picture blended on the converted cloud dome. Sky textures
  are owned per slot (`tex.pak`/sharded fallback), released when time/weather no longer uses them (peak 6–7 loaded,
  ~64–112 KB). `Session::updateSky` no longer logs dynamic sky as unavailable. PPSSPP `ext_m2_m9` with
  `mwpsp-force-hour.txt`:
  - noon Clear: `sky: texture tx_sun_05.ptx / tx_sky_clear.ptx / tx_sun_flash_grey_05.ptx loaded`, 800 KB free,
    `/tmp/sky-noon.png`;
  - midnight Clear: `tx_stars.ptx`, `tx_mooncircle_full_m.ptx`, `tx_masser_full.ptx`,
    `tx_mooncircle_full_s.ptx`, `tx_secunda_full.ptx`, `tx_sky_clear.ptx` loaded, 752 KB free;
  - noon Cloudy: `tx_sky_cloudy.ptx` loaded (dynamic cloud override path), 800 KB free.
  - `psp_render_audit.py --data out/world --log ... --expect-sky`: `NO ISSUES FOUND`.
- Dropped items and in-flight projectiles: `pspRenderCellBatches` now draws `World::spawned` dropped refs (within
  3000 units, using the fp item model + `dropDrawOffset`, ref yaw and enchanted caustic glow) and
  `Session::projectiles` (arrow/bolt/thrown item fp pieces with velocity-oriented basis + enchant glow; modelled spell
  bolts animate track/billboard/alpha/UV/flip/path frames and shed bounded `#pfx` sprites; 3-projectile PPSSPP run:
  `projectile: modelled bolt fx/age 0.00 (pfx_destructbolt_auto)`, effects ~1.9 ms, 53–56 fps; spell bolt
  pieces when present). PPSSPP `ext_m2_m9` with `mwpsp-force-worlditem.txt` logged dropped `iron dagger` ref 523,
  loaded `w_iron_dagger_item` / `w_iron_arrow_item`, and ran 57 fps (`effects` ~0.6 ms steady; first piece read ~29 ms
  modelled as effects time). GLOW shimmer and base draw share `drawFpPieceItems`; spell-bolt glow fallback/trail is
  drawn as bounded untextured additive billboards (`projectile: additive glow fallback (0xFF4080FF)`, 57–60 fps in PPSSPP
  forced run); projectile particles
  sprite fallback and fp piece track animation remain open.
- Exterior terrain seams (P2-C, `bb4506e`): default `out/world` reconverted with the shared terrain texture order and
  audited in PPSSPP at noon Clear on three representative exterior cells (Ashlands `ext_1_m1`, Ascadian Isles
  `ext_m3_m5`, West Gash `ext_m2_m3`). Terrain across chunk boundaries showed no visible weight/tiling seam
  (`/tmp/ext-1-m1-a.png`, `/tmp/ext-1-m1-e1.png`, `/tmp/ext-m3-m5-s.png`, `/tmp/ext-m2-m3-n.png`); `ext_m2_m3` logged
  0 missing/0 deferred and 60 fps; `psp_render_audit.py --data out/world --screenshot ...`: `NO ISSUES FOUND`.
  `tex.pak` is unchanged (`31e405533aa13331903caf92bb24f34b73c3f858b559fd8d5c8e22a153ac39c3`).
- GUI fonts: dialogue history text and journal entry/element text now use the converted original Century Gothic face
  (`ui/font_gothic.ptx`) via `pspGothicTextScaled`, with Magic Cards fallback when absent; reading screens already used
  it. PPSSPP `force-screen dialog` logged `book: font gothic 256x256`, rendered at 57 fps, no OOM; `journal` empty
  screen ran 58 fps (font loads when entries are present).
- Caustic residual: enchanted swinging doors now draw the additive caustic second pass in both cached and fallback door
  paths (`DoorMesh::glow` looked up once from `GameObject::enchantGlow`), and when caustic frames are absent the
  shimmer falls back to the 3DS flat pulse (`0.30 + 0.12×sin(time×4)`). Lying refs/actors/viewmodel were already
  covered, as are dropped items and in-flight projectiles (above).
- Carried light + Night Eye on world geometry: each PSP frame reads the equipped REC_LIGH item (radius, colour ×0.8 at
  eye+forward 20/z+100), Night Eye magnitude (`0.7 × min(1, effectTotal(43)/100)`) and the player's carried light,
  bakes them into expanded/cached cell vertex colours. Night Eye triggers the same relight path as day/night. Carried
  light updates only cached batches intersecting the current/previous light sphere and only vertices inside the sphere;
  the light sphere refresh is gated to 8-unit movement/colour/radius changes. PPSSPP `ext_m2_m9` midnight with
  `mwpsp-force-light.txt` (`light_com_lantern_01_128`, radius 128):
  `light: carried radius 128 rgb 0.77 0.44 0.13 ...; 28 cached batches relit`; walking holds **57–58 fps** with
  draw ~6 ms (vs no relight 60). World library actor meshes (GE layout) keep a copy of their loaded GE colours
  (RGB565, ~84 KB for Seyda Neen's 42,078 verts) and relight at 15 Hz from day/night actor tint, nearby lamps/other torches
  (`Session::updateLights` computes `Actor::lampNow` every 4th frame), Night Eye ambient and the player's carried
  light; no writes when tint/ambient/carried state is unchanged, fine grain >8-unit carried refresh, 343 input meshes
  relit once (`light: actors relit 343 meshes, 42078 verts`). PPSSPP night lantern: 464 KB linear free, 60 fps steady
  / 57–58 walking, actors 0.01 ms after the initial relight. Night Eye verification hook `mwpsp-force-nighteye.txt`
  (magnitude 100) adds a real active effect: midnight Clear logs `force-nighteye magnitude 100`,
  `light: Night Eye ambient add 0.70`, `light: actors relit 312 meshes, 39174 verts`, 480 KB free, 60 fps
  (`/tmp/nighteye.png`). Door/shared-model carried-light relighting, dressed-piece and first-person held-torch tints,
  per-pixel torch falloff is not available on PSP fixed-function GE (3DS uses a fragment stage; OpenMW per-vertex
  falloff is the final PSP path, recorded compromise; P0-C closed PPSSPP), and hardware cost measurement is deferred
  with L4/L5. Cached swinging-door batches also
  relight through their composed door transform (`light: relit 1/2/4 cached door batches` walking to the Census office
  door with the lantern; 60 fps). Per-frame expanded piece meshes (race-preview/player body and `npcDress` dressed
  actors) now pass `dynamicActorTint` into `drawOrDefer`; PPSSPP forced race preview logged `playerbody: redguard
  male, 15 meshes` then `light: piece meshes tinted 56 (dressed/player pieces, per-frame expansion)`, 60 fps.
  `npcDress`'s mesh cleanup now frees library `baseColors`. The first-person `ViewModel` receives the same tint
  (day/night + Night Eye/carried light per vertex): PPSSPP midnight Clear with the forced lantern logged
  `light: piece meshes tinted 32 (dressed/player pieces, per-frame expansion)`, 496 KB linear free (RGB565 actor bases), 60 fps steady /
  57–58 walking (`/tmp/nightlantern-viewmodel.png`).
- Enchantment caustic shimmer: 32 converted `art/magicitem/caustNN.ptx` frames load before cell loading (66 KB; log
  `renderer: 32 enchantment shimmer frames`). Enchanted lying refs (`LoadedCell::glowRefs`), actor/player body meshes
  (`ActorMesh::glow`) and the first-person view model draw an additive, decal-depth second pass with vertex colour =
  enchantment RGB and caustic texture tiled 2×, animated at 20 FPS. No per-frame heap allocation (frame arena scratch).
  PPSSPP `force-play` (`demon katana` enchanted) on `ext_m2_m9`: `shimmer: enchanted caustic pass (524 verts, 90
  indices, frame 2/32)`, 704 KB free, 60 fps profile. Door meshes and in-flight dropped/projectile shimmer still follow
  the remaining door/projectile paths.
- Save/load dialog and low-memory save (PPSSPP `mwpsp-force-play` scripted route on `ext_m2_m9`):
  - Game menu → Save opens a modal confirmation (`Save game?` / Yes-No, original thick frame + button badges); Yes writes
    a save through the PSP streaming path with zlib state from the arena when the heap is fragmented. Evidence:
    `save: ms0:/PSP/GAME/MWPSP/saves/save_001.json written (Seyda Neen): 12 KB ... 27 refs changed` (file 3903 B).
  - Load list renders thick frame/header, `saveRow` left column (`Autosave:`, `Starting point:`, name/place) and right
    column (level and date/time), scrollbar when >5 saves, and `CROSS LOAD / CIRCLE BACK` badges; captured at
    `/tmp/save-confirm3.png`, `/tmp/save-list3.png`; opening the game menu now trims unused audio cache (~45 KB) and frees
  HUD/stat-icon textures (~60 KB, lazily reloaded on resume; verified HUD after closing the menu at
  `/tmp/hud-after-menu.png`). Loading the written save restored Seyda Neen at
    `-12104 -74572 273`, logged `save: loaded ...`, `Game loaded.` and freed memory (800 KB linear free after reload).
  - Fixed a hard crash when opening the game menu under the tight default package: `pspLoadMenuTexture` and
    `pspEnsureUiTheme` copied the whole `UiThemeDef` (maps/strings) at near-zero linear memory; they now reuse the
    parsed theme by reference once loaded. The 131 KB original `ui/menu.ptx` atlas then loads via streamed ambient
    loops (`ui: original menu buttons 256x256 from ui/menu.ptx (7 pieces)`); low-memory fallback remains safe.
- Book/scroll reader art: `drawPspBook` parses `[[img:...]]` markers into reserved page blocks, loads bookart textures
  through a four-slot per-spread cache with explicit `book: picture <key> unavailable` skips, and draws the original
  `take_over`/`close_idle`/`prev_idle`/`next_idle` button art at the original positions (idle buttons stay at 64×32
  source ratio; Take lit when the book lies in the world). PPSSPP Census office `mwpsp-force-screen.txt`:
  `book bk_abcs` loaded both page pictures once, 60 fps (`/tmp/book-abcs.png`); `scroll bk_guide_to_vvardenfell`
  rendered its inline map picture and Close button, 60 fps (`/tmp/book-scroll.png`); a lying `book` picked
  `bk_BriefHistoryEmpire1` and loaded `take_over`, 60 fps. Book/scroll buttons now switch to the original `_pressed`
  art while the corresponding controller button is held (PPSSPP `bk_abcs` with Circle held loaded
  `book: button close_pressed 64x32`, 59 fps). Books remain paginated with the original parchment frames; scrolls now
  scroll continuously line-by-line with a proportional scrollbar (PPSSPP `scroll bk_guide_to_vvardenfell` with Right
  held: map picture/text scroll smoothly, scrollbar visible, 59–60 fps, `/tmp/ui-scroll-continuous.png`).
- Werewolf view (P0-E): in first person `drawPspHud` overlays the converted `werewolf_overlay` fur art full screen
  under the HUD/blind fader, the weapon box shows `werewolf_hand` when unarmed, and the world render call uses
  `firstPerson.werewolfFov` (arms keep their own FOV); missing art is logged and skipped. PPSSPP with converter-generated
  Bloodmoon art (`MW3DS_BLOODMOON=1`): `hud: werewolf_overlay 256x256 loaded`, `hud: werewolf_hand 32x32 loaded`,
  wider FOV with fur/claw visible, 384 KB linear free, 56–60 fps (`/tmp/werewolf-view.png`); default package forced
  werewolf logged `hud: werewolf_overlay art unavailable` + `hud: werewolf_hand art unavailable`, 60 fps. Verification
  hook `mwpsp-force-werewolf.txt` (AUTOINPUT builds only). Full Bloodmoon first-person werewolf piece not converted in
  the default package.
- Inventory chrome: `drawPspInventory` shows all five GMST tabs (All / Weapon / Apparel / Magic / Misc; L/R switches
  tabs), right-aligned encumbrance load + gold header, an 8-column icon grid using the converted equipped/magic cell
  backgrounds (`menu_icon_equip`, `menu_icon_magic`, `menu_icon_magic_equip`), selection outline, stack counts and the
  selected item's name/WT/VAL (plus soul value) below (D-pad navigates the grid). PPSSPP Census office: 60 fps,
  `/tmp/ui-inventory-grid.png` (right-navigation) and `/tmp/ui-inventory-grid-tab.png` (R -> Weapon tab); the
  equipment-doll layout/icon styling remain open (P1).
- Options change log + smoke scenario: profile builds log `options: changed tab N row M -> viewMode X transparency Y`;
  `psp_smoke.py` now includes `options-video` (forced Options, R×2 to Video, Right), verified `PASS` on a fresh test
  build.
- Daedric font routing: `pspLoadBookFont` lazily loads the converted `daedric` face with Century Gothic Big as fallback;
  `pspDaedricTextScaled` draws the Credits placeholder heading, so Gothic regular, Gothic Big and Daedric are all routed
  and freed with reading art. PPSSPP boot-menu runner (3 Downs + Cross → Credits):
  `book: font gothic/gothic_big/daedric`, `menu: title action 5`, `menu: the original credits movie is not converted
  for PSP`, PASS.
- Bevel consistency: remaining flat selection fills in character creation lists, name-entry keyboard and class
  keyboard now use `pspFocusRect`, matching service/journal/inventory/options selections.
- Options checkbox dots: boolean Options rows now draw the original `menu_on_dot`/`menu_off_dot` 16×16 art at 14×14
  with blending (procedural bevel fallback if missing). PPSSPP forced Options: `options: original checkbox dots 16x16`,
  `frames/s`, PASS.
- Terrain chunk seam fix: converter `terrain.py` now precomputes one global `texture_order` per terrain and every
  chunk uses that shared base texture/layer order, so adjacent chunks composite identical boundary weights; added
  synthetic `tools/test/psp_terrain_seam.py` (1 test, passes) to CI host checks. Reconvert packages to take effect;
  visual audit on representative exteriors remains.
- Verification snapshot (host, asset-free): `psp_texture_profile.py`, `psp_asset_manifest.py`, `psp_map_profile.py`,
  `psp_weather_art.py`, `psp_runner_test.py` (3 tests), `psp_render_audit_test.py` (4 tests) and
  `psp_render_audit.py --data out/world` all pass / report `RENDER AUDIT: NO ISSUES FOUND`; release EBOOT hook-string
  scan is clean. PPSSPP smoke matrix on a fresh profile EBOOT: 10/10 scenarios PASS (`inventory`, `stats`, `journal`,
  `options`, `map`, `map-zoom`, `detect`, `detect-hud`, `dialogue`, `magic-tooltip`, `skill-tooltip`).
- Credits screen framing: the Credits title sub-screen now draws an original thick frame panel with a Century Gothic
  Big heading and centered explicit unavailable notice (Bink credits movie is still not converted for PSP).
- Skill description tooltip: on Stats skill pages (1–3), holding SELECT over the highlighted skill opens a framed panel
  with its original `SkillDef::desc` wrapped in Century Gothic Big title/body lines, with a no-description fallback.
  PPSSPP runner Stats + R + SELECT: `stats: skill tooltip Block`, 59 fps, PASS.
- Magic effect tooltip: holding SELECT on the Magic screen (without a D-pad direction, so quick-key assignment
  keeps working) draws a framed `EFFECTS` panel listing each selected spell/enchantment effect with magnitude,
  duration, area and Self/Touch/Target range. PPSSPP runner Magic + SELECT: `magic: effect tooltip Star of the West`,
  59 fps, PASS.
- Service header dividers: added `pspDialogRule(y)` (gold rule x46..434) under the title/subtitle block of Persuasion,
  Spell Shop, Travel, Training, Repair and Recharge panels; existing rows/highlights/scrollbars unchanged.
- Inventory item stats line: the selected-item panel now shows category stats in a compact gold line (weapons:
  CHOP/SLASH/THRUST or ATTACK + COND; armor: ARMOR + COND; lockpick/probe/repair: QUALITY/USES; apparatus:
  QUALITY), with selected name/WT/VAL rescaled and hints moved down so nothing overlaps. PPSSPP forced Inventory
  (iron dagger): `CHOP 4-5 SLASH 4-5 THRUST 5-5 COND 400/400`, 59 fps
  (`/tmp/ui-inventory-stats.png`).
- Inventory equipped-gear strip: up to 8 equipped items show as icons on original `menu_icon_equip` backgrounds in the
  left margin (2 columns × 4 rows), keeping equipped gear visible across all tabs. PPSSPP forced Inventory:
  `inventory: equipped strip 4 items`, 59 fps (`/tmp/ui-inventory-equip-strip.png`).
- Lazy caustic frames: `pspRendererLoadCausticFrames` is no longer called unconditionally before cell load; the first
  shimmer request sets `s_causticWanted` and the next update loads the ~66 KB frames safely, falling back to the flat
  pulse for that first frame. PPSSPP forced Inventory: no `enchantment shimmer frames` log (not loaded without a
  glow); PPSSPP start in `Balmora, The Razor Hole` (enchanted `steel claymore of hewing`): `renderer: 32 enchantment
  shimmer frames` loaded lazily on the update after first shimmer request.
- World-map texture reclamation: closing the map screen releases `map.ptx` (257 KB) and any loaded detail tiles
  (513 KB each), resetting the lazy loader for the next open; the previous shutdown block now shares the helper.
  PPSSPP runner forced Map then Circle: `map: released world map textures after closing the map`, 59 fps, PASS.
- Journal parchment entry page: `drawPspJournal` loads the converted `scroll.ptx` art and draws its central unrolled
  parchment crop behind entry/topic text with dark ink, keeping the Century Gothic Big title; dark-panel/light-text
  fallback remains when art is absent. PPSSPP forced Journal with the new build: `force-screen journal`, frames
  rendering, `psp_runner: PASS` (empty office journal does not hit the entry-detail branch).
- Dialogue parchment page: `drawPspDialogue` loads the converted `scroll.ptx` art (`pspLoadBookArt`) and draws its
  central unrolled parchment crop behind the history text with dark ink, falling back to the dark panel/light text if
  the art is missing. PPSSPP forced dialogue (Ganciele Douar): `dialog: parchment history page (scroll 256x256)`,
  `book: font gothic 256x256`/`gothic_big 256x256`, 59–60 fps (`/tmp/ui-dialogue-parchment.png`).
- Options four-tab layout: PSP options now match the original tabs (`Prefs`, `Audio`, `Video`, `Controls`) with
  compact scaled tab labels; Video owns the persisted `View Distance` choice (Auto/Max/Mid/Min → `view=`) and
  `Menu Transparency` slider, Audio keeps the two volume sliders, Controls keeps sensitivity/dead-zone/invert. PPSSPP
  runner forced Options, R×2 to Video, Right: `settings.txt` wrote `view=max` and `menutransparency=57`.
- Century Gothic Big routing: `pspLoadBookFont` lazily loads the converted `gothic_big` font alongside regular
  Century Gothic; `pspGothicBigTextScaled` renders the dialogue speaker name and journal entry title, falling back to
  Magic Cards if absent; both fonts free with the reading art when closing dialogue/journal or opening the menu.
  PPSSPP runner forced dialogue: `book: font gothic 256x256`, `book: font gothic_big 256x256`, `psp_runner: PASS`.
- Message HUD_Box fill edge: message panels add a dim top/left inset highlight and dark bottom/right inset shadow
  inside the original thin frame, matching the HUD_Box fill detail noted in M4_UI_GAP.
- Reading-font/art reclamation: `pspFreeBookArt` now runs when closing dialogue or journal, and when opening the
  paused game menu (in addition to closing a book), returning the cached Century Gothic font and book pictures/buttons
  to the heap during play; they reload lazily the next time a reading screen needs them.
- PSP smoke matrix: `tools/test/psp_smoke.py` runs 68 default hook/screen scenarios plus 404 location-specific ones
  (472 total) through `psp_runner` (including
  book/scroll, level-up, rest/wait, arrest/death/end and magic/skill tooltip SELECT holds) and asserts
  force-screen/art/detection/marker/tooltip/frame log lines; 10/10 and the newly added 7/7 scenarios passed on fresh
  verification EBOOTs. Later `dialogue-topic` (opens dialogue, selects a real topic and checks the second response and
  parchment history), `worlditem` (dropped iron dagger + arrow/bolt projectile path), `opening-duties` (`talk
  chargen captain` + `topic duties`, response + journal + 187 gold), `theft-crime` (take the owned limeware platter
  with the guard watching -> pickup/theft/bounty 650/crime greeting), `persuasion`/`persuasion-intimidate`/`persuasion-bribe`/`persuasion-taunt` (open dialogue with the guard,
  enter Persuade, attempt Admire -> roll/disposition log + response), `nighteye` (Night Eye active effect -> ambient
  add + actor relight), `light` (equipped lantern -> carried radius relight) and `werewolf` (forced change ->
  transformation + witnessed/reported state), `combat-swing` (held Cross attack -> `combat: swing hits nothing`), `combat-exchange` (Seyda Neen mudcrab: player hit/damage and creature hit/damage), `combat-ranged` (Long Bow + iron arrows: fire, projectile hit and damage), `spell-damage` (Vampire Touch cast kills mudcrab), `spell-fail` (fire bite cast at default skill -> magic: cast fire bite + You failed casting the spell.), `alchemy-brew` (inventory apparatus -> alchemy -> two ingredients -> Drain Fatigue Potion), `alchemy-fail` (default Alchemy skill russula+coprinus attempt -> `alchemy: failed (2 shared effects, factor 13)` + potion failed notice), `scroll-cast` (Magic screen Scroll of Hellfire -> cast kills mudcrab, scroll consumed), `enchanted-item-cast` (Magic screen Feather Belt -> two on-use casts), `lockpick-chest` (Security 100 + Master's Lockpick on level-15 chest -> Lock pick success), `lockpick-fail` (default Security + ROLL:99 on level-15 chest -> chance 9%, failed + Lock pick failed.), `probe-trap` (Security 100 + Grandmaster's Probe on trapped chest -> Trap disarmed), `probe-fail` (default Security + ROLL:99 on level-75 trap -> chance 23%, failed + Disarm trap failed.), `pickpocket-take` (sneak pickpocket Baladas -> robe taken), `pickpocket-caught` (fixed roll 99 -> caught, crime +25 seen), `dagoth-gares-dialogue` (Ilunibi TP/ENABLE dialogue stages 40/48/49), `caius-corprus-orders`/`divayth-fyr-corprus`/`yagrum-boots`/`divayth-fyr-potion`/`caius-promotion` (corprus cure stages 5/15/20/25/40/50 + promotion), `milo-note`/`mehra-escape-scroll`/`holamayan-prophecy` (Milo arc stages 10/20/50), `nibani-incarnate`/`sulmatuul-third-trial`/`sulmatuul-third-trial-tokens` (Incarnate stages 1/10/15), `cavern-moon-and-star` (Moon-and-Star pickup, Nerevarine faction, stage 50), `urshilaku-hortator`/`zainab-nerevarine`/`zainab-bride`/`zainab-counsel`/`ahemmusa-safe-place`/`erabenimsun-wise-woman`/`han-ammu-ashkhan`/`erabenimsun-seizing` (tribal Nerevarine stages B1/B2/B3/B4), `redoran-sarethi`/`redoran-arobar`/`redoran-llethri`/`redoran-morvayn`/`redoran-ramoran`/`redoran-venim`/`redoran-hortator` (Redoran Hortator B5 stages 30/50/70), `hlaalu-omani`/`hlaalu-ules`/`hlaalu-hortator`/`hlaalu-bero`/`hlaalu-yngling` (Hlaalu Hortator B6 stages 50/65/50), `telvanni-aryon`/`telvanni-baladas`/`telvanni-dratha`/`telvanni-neloth`/`telvanni-therana`/`telvanni-hortator` (Telvanni Hortator via persuade + choice, final robe), `assembly-danso`/`assembly-saryoni`/`assembly-vivec` (final assembly stages 5/30/50/55 + Wraithguard/plan), `dagoth-ur-final-questions` (C3_DestroyDagoth stage 5), `heart-equip` (Wraithguard/Sunder/Keening equip + wraithguard global), `heart-destroy` (Sunder/Keening hits -> heartdestroyed=1), `endgame-destroy` (EndGame detector -> destroyblight -1, C3 stage 20), `azura-ending` (Azura spirit ending to C3_DestroyDagoth 50), `post-endgame-nibani` (post-endgame Nibani dialogue),
  `message-long`, `message-short`, `hudfx`, `quick-keys` (Select-held quick-key overview), `quick-key-assign` (Select+Right assigns Iron Dagger), `quick-key-empty` (empty D-pad quick key notice), `quick-key-use` (assigned quick key equips Iron Dagger), `menu-pause` (START opens the game menu), and the character-creation/service screens `race`, `birth`, `classcreate`, `classlist`, `method`, `quiz`,
  `review`, `spellmake`, `enchant`, `options-prefs`, `options-audio`, `options-video`, `options-controls`, `options-binding`, `options-binding-use`, `options-reset` (Square restores tab defaults) (rebound Circle triggers Use in gameplay) and the location-specific `barter` (Arrille tradehouse buy offer -> `barter: deal`) and `barter-sell` (sell mode deal, player gets 1),
  `weather-rain` (exterior rain precipitation), `weather-ash` (exterior Ashstorm precipitation), `weather-thunder` (Thunderstorm sky/precipitation), `sky-noon` (exterior Clear noon sky texture), `sky-midnight` (stars/moons night sky), `sky-cloudy` (Cloudy sky texture), `door-travel`
  (Census office exit door -> Seyda Neen cell entry), `caius-orders` (Caius Cosades Orders topic response) and
  `join-mages` (Ranis Athrys -> Mages Guild join choice -> `faction: joined mages guild`), `mages-mushrooms` (Ajira mushroom sample hand-in choice -> `MG_BCShrooms` 100 finished + 4 Cheap Restore Health), `mages-mushroomsstart` (Ajira mushroom samples quest start -> `MG_BCShrooms` 10), `mages-reports` (Ajira stolen reports hand-in -> `MG_StolenReport` 100 finished + shield potions/spell absorption), `mages-reportsstart` (Ajira stolen reports quest start -> `MG_StolenReport` 10), `mages-sabotagestart` (Ajira fake soul gem quest start -> `MG_Sabotage` 10 + Fake Soul Gem), `mages-warlockstart` (Ajira Warlock's Ring quest start -> `MG_WarlocksRing` 10), `mages-warlock` (Ajira Warlock's Ring hand-in -> `MG_WarlocksRing` 100 finished), `mages-staffstart` (Ajira Staff of Magnus quest start -> `MG_StaffMagnus` 10), `mages-staff` (Ajira Staff of Magnus hand-in -> `MG_StaffMagnus` 100 finished), `mages-flowers` (Ajira flower samples -> `MG_Flowers` 100 finished + 6 Cheap Restore Magicka), `mages-flowersstart` (Ajira flower samples quest start -> `MG_Flowers` 10), `mages-huleendone` (Edwinna Elbert Huleen's hut report -> `MG_Apprentice` 100 finished + 2 Scroll of The Fifth Barrier), `mages-huleenscamp` (Edwinna Elbert dead Scamp branch -> `MG_Apprentice` 20), `mages-bowl` (Ajira ceramic bowl hand-in -> `MG_Bowl` 100 finished), `mages-bowlstart` (Ajira ceramic bowl quest start -> `MG_Bowl` 10 + 10 gold), `mages-retbookstart` (Edwinna Elbert Chimarvamidium quest start with MG_Apprentice 100 -> `MG_ReturnBook` 10 + Chimarvamidium), `mages-retbookdone` (Edwinna Elbert Chimarvamidium report with MG_ReturnBook 30 -> `MG_ReturnBook` 100 finished + Almsivi/Divine Intervention amulets), `mages-excavstart` (Edwinna Elbert excavation report quest start rank 4 with MG_Science 100 -> `MG_Excavation` 10), `mages-excavdone` (Edwinna Elbert excavation report hand-in choice 1 -> `MG_Excavation` 100 finished + report removed), `mages-nchustart` (Edwinna Elbert Chronicles of Nchuleft quest start choice 1 -> `MG_NchuleftBook` 10 + 250 gold), `mages-nchudone` (Edwinna Elbert Chronicles of Nchuleft hand-in choice 3 -> `MG_NchuleftBook` 100 finished + book removed), `mages-nchukeep` (Edwinna Elbert Chronicles of Nchuleft choice 4 keep branch -> response and journal remains `MG_NchuleftBook` 10), `mages-stopcompstart` (Ranis Athrys unsanctioned training quest start rank 2 with MG_JoinUs/PayDues 100 -> `MG_StopCompetition` 10), `mages-stopcompdone` (Ranis Athrys unsanctioned training report choice 1 -> `MG_StopCompetition` 100 finished), `mages-stopcompkill` (setup KILL onlyhestandsthere + Ranis report choice 1 -> `MG_StopCompetition` 100 finished + 4 Scroll of Elemental Burst:Fire), `join-fighters`
  (Eydis Fire-Eye -> `faction: fighters guild rank 0`), `fighters-quest` (Eydis orders contract), `join-hlaalu` (Nileno Dorvayn ->
  `faction: joined hlaalu`), `hlaalu-velfred` (Crassius Curio Velfred respect report -> `HH_NordSmugglers` 100 finished + 1000 gold), `hlaalu-velfredstart` (Crassius Curio Velfred the Outlaw quest start with HH_EbonyDelivery 100 -> `HH_NordSmugglers` 10), `hlaalu-retaliation` (setup KILL Thanelen Velas -> Nileno report completes `HH_Retaliation` 110 + 1000 gold), `hlaalu-retalboth` (setup KILL both Nine-Toes and Thanelen Velas + Nileno Dorvayn report -> `HH_Retaliation` 120 finished + 1000 gold), `hlaalu-retalnine` (setup KILL Nine-Toes + Nileno Dorvayn report -> `HH_Retaliation` 100 finished + 1000 gold), `hlaalu-retalstart` (Nileno Dorvayn Ralen Hlaalo quest start -> `HH_Retaliation` 10 + Hlaalo Manor Key), `hlaalu-eggmine` (setup KILL Kwama Queen_HHEM -> Nileno report completes `HH_EggMine` 100 + 500 gold), `hlaalu-eggminekill` (setup KILL kwama queen_hhem before quest + Nileno Dorvayn report -> `HH_EggMine` 100 finished + 500 gold), `hlaalu-eggminestart` (Nileno Dorvayn Inanius egg mine quest start -> `HH_EggMine` 10), `hlaalu-bandits` (Dondos Driler final bandit order -> `HH_Stronghold` 270), `hlaalu-build0` (Dondos Driler stronghold foreman errand -> `HH_Stronghold` 60), `hlaalu-build2` (Dondos Driler stronghold phase 2 order -> `HH_Stronghold` 170), `hlaalu-build1` (Dondos Driler stronghold phase 1 order -> `HH_Stronghold` 90), `hlaalu-rent` (Odral Helvi rent and taxes hand-in -> `HH_RentCollector` 100 finished), `hlaalu-rentrefuse` (Odral Helvi rent and taxes choice 2 refusal with 100 gold held -> journal remains `HH_RentCollector` 10), `hlaalu-rentkill` (setup KILL Manat Varnan-Adda and Llovyn Andus + Odral Helvi report -> `HH_RentCollector` 110 finished, 100 gold removed), `hlaalu-rentstart` (Odral Helvi rent and taxes quest start -> `HH_RentCollector` 10), `hlaalu-camonna` (Vedam Dren Camonna Tong support -> `HH_WinCamonna` 100 finished + Hlaalu rank 2), `hlaalu-camonnastart` (Vedam Dren Camonna Tong quest start with HH_WinSaryoni 100 -> `HH_WinCamonna` 10), `hlaalu-bero-support` (Crassius Curio Dram Bero support report -> `HH_BeroSupport` 100 finished), `hlaalu-berostart` (Crassius Curio Dram Bero support quest start with HH_DestroyTelUvirith 100 -> `HH_BeroSupport` 10), `hlaalu-papers` (Dondos Driler stronghold papers -> `HH_Stronghold` 50), `hlaalu-strongstart` (Dondos Driler stronghold quest start rank 4 -> `HH_Stronghold` 10), `hlaalu-disguise` (Neminda orders hand-in to Nileno -> `HH_DisguisedArmor` 100 finished + 500 gold), `hlaalu-disgstart` (Nileno Dorvayn Orphan of Arnesia quest start choice 1 -> `HH_DisguisedArmor` 10/11 + Gah-Julan Bonemold Helm), `hlaalu-replacedocs` (Odral Helvi erroneous deed hand-in -> `HH_ReplaceDocs` 100 finished + 6 scrolls), `hlaalu-replstart` (Odral Helvi erroneous documents quest start with HH_CaptureSpy 100 -> `HH_ReplaceDocs` 10 + Odral's Land Deed), `hlaalu-literacy` (Ilmeni Dren literacy report -> `HH_LiteracyCampaign` 100 finished), `hlaalu-literacystart` (Ilmeni Dren people cannot read quest start -> `HH_LiteracyCampaign` 10), `hlaalu-books` (Vala Catraso book hand-in -> `HH_LiteracyCampaign` 50), `hlaalu-curio` (Crassius Curio ebony shipment report -> `HH_EbonyDelivery` 110 finished + rings), `hlaalu-bankfraud` (Odral Helvi sealed orders report -> `HH_BankFraud` 100 finished), `hlaalu-bankfraudstart` (Odral Helvi sealed orders quest start with HH_BankFraud 5 -> `HH_BankFraud` 10 + Treasury Orders), `hlaalu-ashebony` (Edryno Arethi Zainab ebony report -> `HH_AshlanderEbony` 100 finished + 1000 gold), `hlaalu-ashebonystart` (Edryno Arethi ebony trade quest start with HH_TheExterminator 100 -> `HH_AshlanderEbony` 10), `hlaalu-escort` (Edryno Arethi Tarvyn Faren escort report -> `HH_EscortMerchant` 100 finished + 500 gold), `hlaalu-escortstart` (Edryno Arethi Tarvyn Faren quest start with HH_BuriedTreasure 100 -> `HH_EscortMerchant` 10), `hlaalu-wakizashi` (Edryno Arethi wakizashi hand-in -> `HH_SunkenTreasure` 100 finished + 500 gold), `hlaalu-wakistart` (Edryno Arethi Prelude quest start with HH_AshlanderEbony 100 -> `HH_SunkenTreasure` 10), `hlaalu-bank` (Edryno Arethi sealed report -> `HH_BankCourier` 100 finished + 50 gold), `hlaalu-bankstart` (Edryno Arethi sealed report quest start -> `HH_BankCourier` 10 + Treasury Report), `hlaalu-ebony-delivery` (Odral Helvi shipment report -> `HH_EbonyDelivery` 100 finished + 500 gold), `hlaalu-ebdeliverystart` (Odral Helvi shipment of ebony quest start with HH_RentCollector 100 -> `HH_EbonyDelivery` 10 + 5 Raw Ebony), `hlaalu-ebony` (Nileno ebony trade report -> `HH_IndEsp4` 100 finished + 1000 gold), `hlaalu-ebonystart` (Nileno Dorvayn ebony trade quest start with HH_Retaliation/IndEsp3 100 -> `HH_IndEsp4` 10), `hlaalu-hides` (Nileno guar hides report -> `HH_IndEsp2` 100 finished + 1000 gold), `hlaalu-hidesstart` (Nileno Dorvayn guar hides quest start with HH_EggMine 100 -> `HH_IndEsp2` 10), `hlaalu-bivale` (Nileno Bivale Teneran report -> `HH_IndEsp3` 100 finished + 500 gold), `hlaalu-bivalestart` (Nileno Dorvayn Bivale Teneran quest start with HH_IndEsp2 100 -> `HH_IndEsp3` 10 + Orders for Bivale Teneran), `cult-almshalf` (Iulus Truptor alms donation choice 3 -> IC_8_Nord_alms 50 finished + 2 Fortify Personality), `cult-alms` (Iulus Truptor alms donation -> `IC_8_Nord_alms` 60 finished + Shoes of Conviction), `cult-almsfail` (Iulus Truptor alms failure choice 2 -> `IC_8_Nord_alms_not` 1 finished), `cult-scrib` (Synnolian Tunifus scrib jelly hand-in -> `IC4_scrib` 50 finished + potions/alembic), `cult-scribfail` (Synnolian Tunifus scrib jelly failure choice 2 -> `IC4_scrib_not` 1 finished), ``cult-marshmerrowstart` (Synnolian Tunifus lay healer greeting choice 1 -> `IC1_Marshmerrow` 1 + Quality Fortify Strength potion), `cult-marshdone` (Synnolian Tunifus 5 marshmerrow hand-in -> `IC1_Marshmerrow` 50 finished + Restore Health potion and Apprentice's Mortar and Pestle, `cult-marshfail` (Synnolian Tunifus marshmerrow failure choice 2 -> `IC1_Marshmerrow_not` 1 finished), 5 marshmerrow removed), `cult-muckstart` (Synnolian Tunifus muck lay healer task greeting -> `IC2_Muck` 1 + 4 Bargain Restore Health + 80 gold), `cult-muckdone` (Synnolian Tunifus 5 muck hand-in -> `IC2_Muck` 50 finished + Cure Common Disease potion, `cult-muckfail` (Synnolian Tunifus muck failure choice 2 -> `IC2_Muck_not` 1 finished), `cult-willowdone` (Synnolian Tunifus 5 willow anther hand-in -> `IC3_willow` 50 finished + Cure Paralyzation potion and The Four Suitors of Benitah, `cult-willowfail` (Synnolian Tunifus willow anther failure choice 2 -> `IC3_willow_not` 1 finished), `cult-corkdone` (Synnolian Tunifus 5 corkbulb root hand-in -> `IC5_corkbulb` 50 finished + Cure Common Disease and Restore Health potions, `cult-corkfail` (Synnolian Tunifus corkbulb root failure choice 2 -> `IC5_corkbulb_not` 1 finished), `cult-ratdone` (Synnolian Tunifus 5 rat meat hand-in -> `IC6_rat` 50 finished + Cure Poison potion, `cult-ratfail` (Synnolian Tunifus rat meat failure choice 2 -> `IC6_rat_not` 1 finished), `cult-netchdone` (Synnolian Tunifus netch leather hand-in -> `IC7_netch` 50 finished + 5 Quality Magicka Resistance and Belt of Balyna's Soothing Balm, `cult-netchfail` (Synnolian Tunifus netch leather failure choice 2 -> `IC7_netch_not` 1 finished), Netch Leather removed), The Wraith's Wedding Dowry and Charwich-Koniinge Volume 1, 5 Rat Meat removed), 5 Corkbulb Root removed), 5 Willow Anther removed), Alchemists Formulary and Apprentice's Retort, 5 muck removed), `cult-argonianstart` (Iulus Truptor Argonian alms quest start with IC_8_Nord_alms 50 -> `IC9_Argonian_alms` 1), `cult-buckalms` (Iulus Truptor Buckmoth alms choice 3 with 100 gold -> 100 gold removed, `cult-buckfail` (Iulus Truptor Buckmoth alms failure choice 2 -> `IC10_Buckmoth_not` 1 finished), `cult-shirtalms` (Iulus Truptor shirt and vest hand-in choice 3 -> `IC11_shirt` 50 finished + Common Shirt removed and A Dance in Fire, `cult-shirtfail` (Iulus Truptor shirt and vest failure choice 2 -> `IC11_shirt_not` 1 finished), `cult-dinneralms` (Iulus Truptor Cyrodilic brandy hand-in choice 3 -> `IC12_dinner` 50 finished + brandy removed and Right/Left Hand of Zenithar), `cult-dinnerfail` (Iulus Truptor Cyrodilic brandy failure choice 2 -> `IC12_dinner_not` 1), `cult-richalms` (Iulus Truptor 500-drake Cunius Pelelius donation choice 3 -> `IC13_rich` 50 finished + 500 gold removed and scrolls added), `cult-richfail` (Iulus Truptor Cunius Pelelius donation failure choice 2 -> `IC13_rich_not` 1 finished), `cult-poniusalms` (Iulus Truptor Canctunian Ponius pledge choice 3 -> `IC14_Ponius` 50 finished + 1000 gold removed and Zenithar Whispers), `cult-poniusfail` (Iulus Truptor Canctunian Ponius pledge failure choice 2 -> `IC14_Ponius_not` 1 finished), Chapter 7 added), Scroll of Fphyggi's Gem-Feeder and Scroll of Didala's Knack added, `IC10_Buckmoth_alms` 50 finished), `redoran-helm` (Neminda Founder's Helm turn-in -> `HR_FoundersHelm` 100 finished), `redoran-helmkeep (Neminda Founder's Helm choice 2 keep branch -> journal remains `HR_FoundersHelm` 10), `redoran-helmstart (Neminda Founder's Helm quest start with HR_Courier/FindDalobar 100 -> `HR_FoundersHelm` 10), `redoran-guard` (Neminda guard report -> `HR_GuardSarethi` 100 finished + 200 gold), `redoran-guardstart` (Neminda Athyn Sarethi guard quest start rank 3 -> `HR_GuardSarethi` 10), `redoran-dalobar` (Neminda Mathis Dalobar report -> `HR_FindDalobar` 100 finished), `redoran-dalobarstart` (Neminda Mathis Dalobar quest start with HR_MudcrabNest/Courier 100 -> `HR_FindDalobar` 10), `redoran-madmilk` (Athyn Sarethi Arethan Mandas report -> `HR_MadMilk` 110 finished), `redoran-madmilkstart` (Athyn Sarethi Arethan Mandas quest start -> `HR_MadMilk` 10), `redoran-slander` (Athyn Sarethi duel report -> `HR_HonorChallenge` 100 finished), `redoran-slanderstart` (Athyn Sarethi slander quest start with HR_ClearSarethi 100 -> `HR_HonorChallenge` 10), `redoran-varvur` (Athyn Sarethi Varvur rescue report -> `HR_RescueSarethi` 100 finished + Redoran rank 1), `redoran-varvurstart` (Athyn Sarethi Varvur Sarethi quest start -> `HR_RescueSarethi` 10), `redoran-persius2` (Percius Mercius guard referral -> `HR_Stronghold` 130), `redoran-persius` (Percius Mercius guard report -> `HR_Stronghold` 150), `redoran-council` (Galsa Gindu councilor order -> `HR_Stronghold` 210), `redoran-guards` (Galsa Gindu guard recruitment -> `HR_Stronghold` 110), `redoran-build0` (Galsa Gindu foreman errand -> `HR_Stronghold` 60), `redoran-build3` (Galsa Gindu final phase order -> `HR_Stronghold` 270), `redoran-build2` (Galsa Gindu phase 2 order -> `HR_Stronghold` 170), `redoran-build` (Galsa Gindu phase 1 order -> `HR_Stronghold` 90), `redoran-stronghold` (Galsa Gindu contract + 5000 gold -> `HR_Stronghold` 50), `redoran-shurin` (setup KILL Daroder Helni + Enjine -> Athyn report completes `HR_Shurinbaal` 100), `redoran-shurinkill` (setup KILL Shurinbaal leaders before quest + Athyn Sarethi report -> `HR_Shurinbaal` 100 finished), `redoran-shurinstart` (Athyn Sarethi Shurinbaal quest start -> `HR_Shurinbaal` 10), `redoran-clear` (Athyn Sarethi Bralen Carvaren report -> `HR_ClearSarethi` 100 finished), `redoran-clearstart` (Athyn Sarethi Bralen Carvaren quest start -> `HR_ClearSarethi` 10), `redoran-courier` (Neminda Cure Disease potion turn-in -> `HR_Courier` 100 finished), `redoran-courierstart` (Neminda Cure Disease potion quest start -> `HR_Courier` 10 + Cure Common Disease potion), `join-temple` (Feldrelo Sadri -> `faction: temple rank 0`), `temple-quest` (Pilgrimages duties),
   `join-thieves` (Habasi -> `faction: joined
  thieves guild`), `temple-ihini` (setup KILL Bjadmund -> Endryn report completes `TT_StAralor` 100 + Ancestral Wisdom Staff), `temple-ihinistart` (Endryn Llethan Ihinipalit quest start rank 5 -> `TT_StAralor` 10 + scrolls), `temple-ihinikill` (setup KILL Bjadmund before quest + Endryn Llethan report -> `TT_StAralor` 100 finished + Ancestral Wisdom Staff), `temple-hassour` (setup KILL Dagoth Fovon -> Tuls Valen report completes `TT_Hassour` 100 + 2 potions/2 scrolls), `temple-hassourstart` (Tuls Valen Hassour quest start -> `TT_Hassour` 10), `temple-galomdeus` (setup KILL Raxle Berne -> Tharer report completes `TT_GalomDeus` 100), `temple-galomkill` (setup KILL Raxle Berne + Tharer Rotheloth report -> `TT_GalomDeus` 100 finished + Warden's Ring/Saint's Shield/Veloth's Judgement), `temple-galomsstart (Tharer Rotheloth Galom Daeus quest start -> `TT_GalomDeus` 10 + Warden's Ring/Veloth's Judgement/Belt of Balyna's Soothing Balm), `temple-ebonystart` (Tholer Saryoni Ebony Mail start -> `TT_Assarnibibi` 10), `temple-ebonymail` (Tholer Saryoni Ebony Mail hand-in -> `TT_Assarnibibi` 110 finished + Temple rank 9), `temple-sanctus` (Endryn Llethan Sanctus Shrine report -> `TT_SanctusShrine` 100 finished + 4 books), `temple-sanctusstart` (Endryn Llethan Sanctus Shrine quest start -> `TT_SanctusShrine` 10), `temple-sanctusvow` (Endryn Llethan Sanctus Shrine choice 1 vow of silence -> `TT_SanctusShrine` 20), `temple-disease` (Endryn Llethan Tanusea Veloth report -> `TT_DiseaseCarrier` 100 finished + 2 Cure Blight potions), `temple-diseasestart` (Endryn Llethan leave Vivec City quest start -> `TT_DiseaseCarrier` 10), `temple-diseasekill` (setup KILL Tanusea Veloth + Endryn Llethan report -> `TT_DiseaseCarrier` 110 finished), `temple-kand` (Tharer Rotheloth Mount Kand report -> `TT_MountKand` 110 finished), `temple-lette` (Tharer Rotheloth Lette cure report -> `TT_CuringTouch` 100 finished + BookSkill_Restoration4), `temple-lettestart` (Tharer Rotheloth Lette quest start -> `TT_CuringTouch` 10), `temple-lettekill` (setup KILL Lette + Tharer Rotheloth Lette report -> `TT_CuringTouch` 200 finished), `temple-shoes` (Endryn Llethan Shoes of St. Rilms hand-in -> `TT_RilmsShoes` 100 finished), `temple-shoesstart` (Endryn Llethan Shoes of St. Rilms quest start -> `TT_RilmsShoes` 10 + heroism/health potions), `temple-shoeskeep` (Endryn Llethan Shoes choice 2 keep branch -> journal remains `TT_RilmsShoes` 10), `temple-hairshirt` (Uvoo Llaren Hair Shirt of St. Aralor hand-in -> `TT_HairShirt` 100 finished), `temple-hairshirtstart` (Uvoo Llaren Lost Kogoruhn quest start -> `TT_HairShirt` 10), `temple-cleaver` (Uvoo Llaren Cleaver of St. Felms hand-in -> `TT_FelmsCleaver` 100 finished), `temple-cleaverstart` (Uvoo Llaren Cleaver of St. Felms quest start rank 5 -> `TT_FelmsCleaver` 10), `temple-cleaverkeep` (Uvoo Llaren Cleaver choice 2 keep branch -> journal remains `TT_FelmsCleaver` 10), `temple-crosier` (Uvoo Llaren Crosier of St. Llothis hand-in -> `TT_LlothisCrosier` 100 finished), `temple-crosierstart` (Uvoo Llaren Crosier of St. Llothis quest start -> `TT_LlothisCrosier` 10), `temple-crosierkeep` (Uvoo Llaren Crosier choice 2 refusal -> journal remains `TT_LlothisCrosier` 10), `temple-heathen` (Uvoo Llaren Assantus Hansar report -> `TT_MinistryHeathen` 100 finished + 3 Cure Common potions), `temple-heathenstart` (Uvoo Llaren Assantus Hansar quest start -> `TT_MinistryHeathen` 10), `temple-heathenkill` (setup KILL Assantus Hansar + Uvoo Llaren report -> `TT_MinistryHeathen` 200 finished), `temple-compassion` (Tuls Valen compassion cure hand-in -> `TT_Compassion` 110 finished + BookSkill_Restoration3), `temple-compassionstart` (Tuls Valen compassion quest start -> `TT_Compassion` 10 + Cure Blight potion), `temple-compassionkeep` (Tuls Valen compassion no-potion choice 2 -> `TT_Compassion` 100 finished), `temple-maargan` (Tuls Valen Maar Gan report -> `TT_MaarGan` 100 finished + Death Blow of Abernanit), `temple-maarganstart` (Tuls Valen Maar Gan quest start -> `TT_MaarGan` 10), `temple-fourstart` (Tholer Saryoni Four Corners first corner -> `TT_DagonFel` 10), `temple-gambol` (Tholer Saryoni Gambolpuddy completion response), `temple-fourdone` (all four Four Corners journals done -> Tholer Saryoni completion response), `temple-fourfourth` (Tholer Saryoni Four Corners fourth corner + Gambolpuddy -> `TT_AldDaedroth` 10), `temple-foursecond` (Tholer Saryoni Four Corners second corner -> `TT_AldSotha` 10), `temple-fourcorners` (Tholer Saryoni Four Corners third corner -> `TT_BalUr` 10), `temple-false` (Tuls Valen False Incarnate report -> `TT_FalseIncarnate` 100 finished + 3 Restore Health), `temple-falsestart` (Tuls Valen False Incarnate quest start -> `TT_FalseIncarnate` 10), `temple-falsekill` (setup KILL Elvil Vidron + Tuls Valen False Incarnate report -> `TT_FalseIncarnate` 100 finished), `temple-graces-complete` (all seven pilgrimage journals done -> `TT_SevenGraces` 100 finished), `temple-graces` (Feldrelo Seven Graces topic -> `TT_SevenGraces` 10 + The Pilgrim's Path), `fighters-ratsstart` (Eydis cave rat quest start -> `FG_RatHunt` 10), `fighters-rats` (Drarayne Thelas cave rat topic -> `FG_RatHunt` stage 50 + Storage Key), `fighters-debtstart` (Eydis debt money quest start -> `FG_DeseleDebt` 10), `fighters-debt` (Eydis debt repayment -> `FG_DeseleDebt` 100 finished + 100 gold share), `fighters-verethi` (setup KILL Dovres Verethi -> Eydis report completes `FG_VerethiGang` 100 + 1000 gold), `fighters-tonguestart` (Lorbumol gro-Aglakh Tongue-Toad quest start -> `FG_TongueToad` 10), `fighters-magistratestart` (Lorbumol gro-Aglakh Rufinus Alleius quest start -> `FG_SilenceMagistrate` 10), `fighters-tonguedone` (setup KILL Tongue-Toad + Lorbumol report -> `FG_TongueToad` 100 finished + 500 gold), `fighters-tenimstart` (Hrundi Rels Tenim quest start -> `FG_TenimBounty` 10), `fighters-dissaplastart` (Hrundi Dissapla Mine quest start with FG_Nchurdamz 100 -> `FG_DissaplaMine` 10), `fighters-dissapladone` (Hrundi Dissapla Mine report with FG_DissaplaMine 70 -> `FG_DissaplaMine` 100 finished + 250 gold), `fighters-engaerstart` (Hrundi Engaer quest start -> `FG_EngaerBounty` 10), `fighters-engaerdone` (setup KILL Engaer + Hrundi report -> `FG_EngaerBounty` 100 finished + 1000 gold), `fighters-tenimdone` (setup KILL Rels Tenim + Hrundi report -> `FG_TenimBounty` 100 finished + 200 gold), `fighters-suranstart` (Percius Mercius bandits in Suran quest start with FG_BeneranBounty 100 -> `FG_SuranBandits` 10), `fighters-vasstart` (Percius Mercius Vas quest start -> `FG_Vas` 10), `fighters-beneranstart` (Percius Mercius Nerer Beneran quest start with FG_Vas 100 -> `FG_BeneranBounty` 10), `fighters-verethistart` (Eydis Verethi Gang quest start -> `FG_VerethiGang` 10), `fighters-hunger` (setup KILL Hunger -> Eydis report completes `FG_HungerLoose` 100 + 1000 gold), `fighters-hungerstart` (Eydis Sarano Tomb quest start -> `FG_HungerLoose` 10), `fighters-agentsstart` (Eydis Telvanni agents quest start -> `FG_Telvanni_agents` 1), `fighters-agents` (setup KILL four Telvanni agents -> Eydis report completes `FG_Telvanni_agents` 100 + 400 gold), `fighters-poachersstart` (Eydis egg poachers quest start -> `FG_Egg_Poachers` 1), `fighters-poachers` (setup KILL Sevilo Othan + Daynila Valas -> Eydis report completes `FG_Egg_Poachers` 100 + 100 gold/4 potions), `fighters-durastart` (Eydis Dura gra-Bol quest start -> `FG_OrcBounty` 10), `fighters-dura` (setup KILL Dura gra-Bol -> Eydis report completes `FG_OrcBounty` 100 + 250 gold), `fighters-orcsstart` (Eydis Orcs quest start -> `FG_AlofsFarm` 10), `fighters-orcs` (setup KILL Burub gra-Bamog -> Eydis report completes `FG_AlofsFarm` 100 + 500 gold), `fighters-codebookstart` (Eydis code book quest start -> `FG_Sottilde` 10), `fighters-codebook` (Eydis code book hand-in -> `FG_Sottilde` 100 finished + 50 gold), `thieves-quest` (Habasi `jobs` diamond request), `thieves-diamond` (Habasi diamond hand-in choice -> `TG_Diamonds` 100 finished + Exclusive Invisibility), `thieves-diamondstart` (Habasi diamond quest start -> `TG_Diamonds` 10), `thieves-vintagestart` (Habasi Vintage Brandy quest start -> `TG_VintageBrandy` 10), `thieves-vintage` (Habasi Vintage Brandy hand-in -> `TG_VintageBrandy` 100 finished + 1000 gold), `thieves-neranostart` (Habasi Nerano Manor quest start -> `TG_ManorKey` 10), `thieves-nerano` (Habasi Nerano Manor key hand-in -> `TG_ManorKey` 100 finished + 500 gold), `thieves-bitterfail` (Stacey Bitter Cup failure choice -> `TG_BitterBribe` 110 finished), `thieves-enemyparley` (Stacey `help us fight` report -> `TG_EnemyParley` 100 finished + 500 gold), `thieves-enemystart` (Stacey `help us fight` quest start -> `TG_EnemyParley` 10), `thieves-balstart` (Stacey Bal Molagmer intro -> `TG_SS_Generosity1` 1 + both Bal Molagmer gloves), `thieves-hlervustart` (Stacey Hlervu Locket quest start with Bal Molagmer gloves -> `TG_SS_Generosity1` 10), `thieves-hlervudone` (Stacey Hlervu Locket report -> `TG_SS_Generosity1` 100 finished), `thieves-hlervukill` (setup KILL Braynas Hlervu + Stacey Hlervu Locket report -> `TG_SS_Generosity1` 110 finished), `thieves-deedstart` (Stacey forged land deed quest start with Bal Molagmer gloves -> `TG_SS_Generosity2` 10), `thieves-deeddone` (Stacey forged land deed report -> `TG_SS_Generosity2` 100 finished), `thieves-slaverstart` (Stacey Brallion ring quest start with Bal Molagmer gloves and TG_SS_Enamor 100 -> `TG_SS_GreedySlaver` 5), `thieves-slaverdone` (Stacey Brallion ring report -> `TG_SS_GreedySlaver` 100 finished), `thieves-nadsstart` (Stacey Nads Tharen quest start -> `TG_BrotherThief` 10), `thieves-nadsdone` (Stacey Nads Tharen key hand-in choice 1 -> `TG_BrotherThief` 100 finished + 500 gold), `thieves-nadskeep` (Stacey Nads Tharen choice 2 keep key -> response and journal remains `TG_BrotherThief` 10), `thieves-plutostart` (Stacey history books quest start -> `TG_SS_Plutocrats` 10), `thieves-plutodone` (Stacey history books report -> `TG_SS_Plutocrats` 100 finished), `thieves-corruptstart` (Stacey corruption quest start with TG_SS_Generosity1 100 -> `TG_SS_Yngling` 10), `thieves-corruptdone` (Stacey Yngling ledger hand-in choice -> `TG_SS_Yngling` 100 finished), `thieves-corruptfail` (Stacey Yngling destroyed-ledger branch -> `TG_SS_Yngling` 110 finished), `thieves-gobletstart` (Stacey Dwemer goblet quest start with TG_SS_Plutocrats 100 -> `TG_SS_ChurchPolice` 10), `thieves-gobletdone` (Stacey Dwemer goblet report -> `TG_SS_ChurchPolice` 100 finished), `thieves-enamorstart` (Stacey Enamor quest start -> `TG_SS_Enamor` 10 + Note to Salyn Sarethi + Enamor), `thieves-enemypercius` (Percius Mercius `help us fight` dialogue chain -> `TG_EnemyParley` 70), `thieves-bitterstart` (Stacey Bitter Cup quest start -> `TG_BitterBribe` 10), `thieves-bitterdone` (Stacey Bitter Cup report -> `TG_BitterBribe` 100 finished + Grandmaster's Pick), `thieves-bitter` (Eydis Bitter Cup hand-in -> `TG_BitterBribe` 50), `thieves-southwall` (Habasi South Wall master report -> `TG_BalmoraDefenses` 100 finished), `thieves-southwallstart` (Habasi `jobs` start with TG_BrotherBragor 100 -> `TG_BalmoraDefenses` 5), `thieves-bragorstart` (Habasi New-Shoes Bragor quest start -> `TG_BrotherBragor` 10), `thieves-bragor` (Habasi New-Shoes Bragor report -> `TG_BrotherBragor` 100 finished + 1000 gold), `thieves-overduestart` (Habasi Dwemer artifacts quest start -> `TG_OverduePayments` 10), `thieves-overdue` (Habasi Dwemer artifact hand-in -> `TG_OverduePayments` 100 finished + tools), `morag-join` (Ethasi Rilvayn redirect dialogue), `morag-writstart` (Eno Hlaalu join -> probationer writ `MT_WritOran` 10 + Honorable Writ), `morag-brotherhood` (Eno Hlaalu Miun-Gei note -> `MT_DB_Contact` 100 finished), `morag-dbstart` (Eno Hlaalu Dark Brotherhood quest start -> `MT_DB_Contact` 10), `morag-assernerairan` (setup KILL Durus Marius with MT_S_Sublime 100 -> Eno Hlaalu completes `MT_DB_Assernerairan` 100 + 2000 gold), `morag-aldsotha` (setup KILL Severa Magia with MT_DB_Assernerairan 100 -> Eno Hlaalu completes `MT_DB_AldSotha` 100 + Black Hands Dagger), `morag-carecalmo` (Eno Hlaalu ultimatum refusal -> `MT_DB_Carecalmo` 100 + 1000 gold), `morag-darys` (Eno Hlaalu Movis Darys report -> `MT_DB_Darys` 100 + 1000 gold), `morag-fleetness` (Eno Hlaalu Sanguine Fleetness belt hand-in -> `MT_S_Fleetness` 100 + belt removed), `morag-webspinner` (Eno Hlaalu final Thread hand-in with global 25 -> `MT_S_Fleetness` 100, threadswebspinner 26 + SkillMephala_SP), `morag-fleetkeep` (Eno Hlaalu Sanguine Fleetness refusal choice 2 -> journal remains `MT_S_Fleetness` 10), `morag-fleetnessstart` (Eno Hlaalu Sanguine Fleetness quest start -> `MT_S_Fleetness` 10), `morag-hornyfist` (Eno Hlaalu Sanguine Horny Fist glove hand-in -> `MT_S_HornyFist` 100 + glove removed), `morag-redwisdom` (Eno Hlaalu Sanguine Red Wisdom ring hand-in -> `MT_S_Red` 100 + ring removed), `morag-sureflight` (Eno Hlaalu Sanguine Sureflight belt hand-in -> `MT_S_Sureflight` 100 + belt removed), `morag-swiftblade` (Eno Hlaalu Sanguine Swiftblade glove hand-in -> `MT_S_Swiftblade` 100 + glove removed), `morag-grandmaster` (Eno Hlaalu retire choice -> `MT_Grandmaster` 110 finished + Morag Tong rank 9), `morag-writ` (setup KILL Feruren Oran -> Eno Hlaalu completes `MT_WritOran` 100), `morag-yasalmibaal` (setup KILL Odaishah Yasalmibaal -> Eno Hlaalu completes `MT_WritYasalmibaal` 100 + 500 gold), `morag-vendu` (setup KILL Ethal Seloth + Idroso Vendu -> Eno Hlaalu completes `MT_WritVendu` 100 + 1000 gold), `morag-galasa` (setup KILL Galasa Uvayn -> Eno Hlaalu completes `MT_WritGalasa` 100 + 1000 gold), `morag-mavon` (setup KILL Mavon Drenim -> Eno Hlaalu completes `MT_WritMavon` 100 + 1000 gold), `morag-bemis` (setup KILL Mathyn Bemis -> Eno Hlaalu completes `MT_WritBemis` 100 + 1000 gold), `morag-brilnosu` (setup KILL Brilnosu Llarys -> Eno Hlaalu completes `MT_WritBrilnosu` 100 + 1000 gold), `morag-ienith` (setup KILL Navil Ienith -> Eno Hlaalu completes `MT_WritNavil` 100 + 2000 gold), `morag-baladas` (setup KILL Baladas Demnevanni with C3_DestroyDagoth 50 -> Eno Hlaalu completes `MT_WritBaladas` 100 + 5000 gold), `morag-therana` (setup KILL Therana with C3_DestroyDagoth 50 -> Eno Hlaalu completes `MT_WritTherana` 100 + 10000 gold), `morag-varro` (setup KILL Larrius Varro with C3_DestroyDagoth 50 -> Eno Hlaalu completes `MT_WritVarro` 100 + 4000 gold), `morag-bero` (setup KILL Dram Bero with C3_DestroyDagoth 50 -> Eno Hlaalu completes `MT_WritBero` 100 + 3000 gold), `morag-saren` (setup KILL Toris Saren -> Eno Hlaalu completes `MT_WritSaren` 110 + 500 gold), `morag-sarenstart` (Eno Hlaalu Toris Saren quest start -> `MT_WritSaren` 10 + Honorable Writ), `walkto` (L-trigger autoinput `goto` walk -> arrival), `repair-service` (Meldor repair screen), `enchant-service` (Galbedir enchanting screen), `spellmake-service` (Estirdalin spellmaking screen), `mages-quest` (join
  then Ajira `duties` response), `save-load` (real save write + `save: loaded` reload) and `spell-shop` (Masalinie
  Merian spell purchase -> learned Bound Dagger, `spells: bought ... for ...`, cast-without-selection notice), `silt-strider` (Darvame Hleran travel to Balmora) and
  `training` (Caius Cosades training -> `training: skill ... for ... gold`) were added; all passed through
  `psp_smoke.py`. Auto-input gained a `topic <name>`
  step and multi-word ids for `talk`/`topic`/`goto npc`/`face npc`
  (`persuasion` confirms `face npc chargen door guard`). Usage documented in BUILD.md; CI checks `--help`.
- Full default smoke matrix on a fresh office verification EBOOT after key rebinding: **50/50 scenarios PASS**
  (`psp_smoke.py --data out/world`, 2026-12-22; location-specific scenarios verified individually on their required
  start-cell EBOOTs).
- Focused-row bevels: `pspFocusRect` replaces flat `77,59,34` selection fills across service screens, lists,
  journal, inventory tabs and options with a thin gold bevel (bright top/left, dark bottom/right). PPSSPP runner forced
  Inventory: `force-screen inventory`, frames rendering, `psp_runner: PASS`; no allocation failures.
- Async neighbour streaming: `startStreamJob` now uses a bounded 64 KB `MWPSP cell stream` thread for `ms0:` packages
  (real PSP path). The worker sets `ms0:/` as its I/O cwd first (fixing the new-thread `SCE_KERNEL_ERROR_NOCWD`),
  then runs the existing parse/read path; texture-cache, texture-pack and linear-heap locks cover worker/main
  concurrency, and `finishStreamJob` joins/deletes the single job on the main thread. `host0:` PPSSPP regression
  builds keep the synchronous path (PPSSPP cannot set worker `host0:` cwd). PPSSPP with package at
  `ms0:/PSP/GAME/MWPSP/data`: `world: streamed ext_m2_m9 in 2593 ms (in the background)`, frames rendered, no crash;
  same-cell sync comparison (`host0:`, `ext_m2_m10` -> `ext_m2_m9`): `world: streamed ext_m2_m9 in 2591 ms
  (synchronous), textures 3278 KB, linear free 1840 KB, heap used 16150 KB` vs async `2592 ms (in the background),
  textures 3278 KB, linear free 1504 KB, heap used 16480 KB` (emulator-only wall times);
  door travel to Seyda Neen with the same ms0 package measured `loading: travel finished in 1935.9 ms (cell Seyda
  Neen)`, 60 fps after load; its neighbour did not stream there because the post-travel heap had only 3184 KB linear
  free (< streamMinFree), which is reported explicitly. Multi-door A→B→A→B route (Office → Seyda Neen → Fine-Mouth's
  Shack → Seyda Neen → Office) completed with cell unloads (`cellmem: unloaded ...`), travel loads 1938.6 / 1187.2 /
  2765.9 / 558.8 ms, office re-entry 268 refs and 60 fps, no crash/allocation failure. P2-A is DONE (PPSSPP):
  async-vs-sync comparison and A→B→A reclamation are verified; physical hardware timing/soak remain deferred L4/L5.
- Load timing baseline: profile builds log `loading: <start|restart|travel> finished in N ms (cell ...)` around
  `pspCellRuntimeBeginLoad`. PPSSPP runner `force-door=chargen door exit` (Census office → Seyda Neen):
  `loading: travel finished in 1929.4 ms (cell Seyda Neen)`, 60 fps after load. (Historical baseline; the bounded
  async worker and same-cell comparison above superseded it, and P2-A is now closed at L3.)
- PPSSPP runner tool: `tools/test/psp_runner.py` launches one EBOOT in a private PPSSPP root with read-only data
  symlink, writes `--hook NAME=VALUE` files / `--input`, waits for `--expect` regexes in `boot.log`, captures
  `--log-out`, and stops the emulator. Host tests `psp_runner_test.py` (3 tests) run in CI; verified against the real
  zoom test EBOOT: `--hook screen=map --expect 'force-screen map' --expect 'frames/s'` → `psp_runner: PASS`.
  BUILD.md documents usage; P3 case translation/scenario coverage remains.
- Stats skill selection detail: on Stats skill pages (1–3), Up/Down selects a row (highlighted) and its governing
  attribute plus MAJOR/MINOR/MISCELLANEOUS class rank appears right-aligned in the header; page changes reset focus.
  PPSSPP forced Stats + R + Down×2: 59→54 fps during the input, no allocation failures.
- Map compass chrome: local and world map headers draw the converted original `compass` 32x32 picture (26×26,
  placed between the title and zoom gauge) with blend and a once-only profile log. PPSSPP runner forced Map:
  `map: compass chrome compass 32x32`, `frames/s`, `psp_runner: PASS`.
- Map zoom chrome: local and world maps draw a framed `ZOOM n.nX` gauge in the top-right header with a gold
  track/thumb reflecting L/R zoom extent (50%–667% of the home extent). PPSSPP forced Map + R: 59–60 fps, no
  allocation failures; profile log clean.
- Detection map markers: Detect Animal/Enchantment/Key (effects 64/65/66, `effectTotal × 22` units) now draw the original
  `menu_map_dcreature`/`menu_map_dmagic`/`menu_map_dkey` 8×8 markers on the world/local map and HUD minimap, with
  fallback coloured dots and a once-per-change profile log. Verification hook `mwpsp-force-detect.txt` (`creature`,
  `magic`, `key`, `all`, optional magnitude). PPSSPP Census Office + `all 100`: local map `detected markers 2 (magic 1,
  key 1)` (`/tmp/ui-map-detect.png`), HUD minimap `detected markers 1 (magic 1)` (`/tmp/ui-hud-detect.png`), 59–60 fps.
- Menu transparency option: Audio tab now includes `Menu Transparency` (0–100, default 57) saved as
  `menutransparency=` in `settings.txt` and applied to the paused game-menu backdrop alpha. PPSSPP forced Options,
  R to Audio, Down×2, Left: `settings.txt` wrote `menutransparency=47`, 59–60 fps, no allocation failures.
- Map note marker art: Tribunal custom map notes now draw the converted `menu_map_smark` picture (8×8, with the old
  red-square fallback only if absent). PPSSPP forced local Map + `mwpsp-force-mapnote.txt`: `map: original note marker
  menu_map_smark 8x8`, `map: note markers 1`, 59–60 fps (`/tmp/ui-map-marker.png`).
- Object-budget clamp fix: PSP `refBudget()` no longer compares colored heap free to the impossible 6 MiB threshold
  (which shrank 523 objects to a 392 budget and logged every exterior as over budget); it only shrinks when the object
  count is already over budget and the heap is pressured. PPSSPP `ext_m2_m10` → `ext_m2_m9`: 523 objects retained,
  zero over-budget/eviction logs, 57–60 fps. Policy extracted to `psp_object_budget.hpp` with host test
  `tools/test/psp_object_budget.cpp`: `PASS: PSP object budget policy`. CI now builds/runs that plus the guard-band,
  effect-render, UV-animation, input-game, save-replacement, data-path-safety, asset-manifest and PTX1
  texture pack/import host tests, plus `psp_collision_grid.py` in CI and `psp_smoke_test.py` validating all scenario definitions/regexes and the
  location/default split, and `psp_recordstore_test.py` for the proposed P0-A random-access record-store format.
  `MW3DS_RECORD_STORE=1` optionally emits `records_objects.mwrs`/`records_actors.mwrs` (out/world: 3,545 objects ->
  1,221 KB, 274 actors -> 130 KB; out/full: 9,972 objects -> 2,363 KB, 2,885 actors -> 1,417 KB). ADR 0001 Option A
  is approved and the runtime streaming slice is landed: legacy packages without a `record_store` manifest block
  keep JSON loading; with the block, objects load on demand and actors use compact id placeholders/materialize on
  cell refs or spawns. PPSSPP out/world streaming boot: `actor placeholders loaded (274), heap used 3889 KB`,
  `object records streamed (3545), 415 long texts, heap used 3911 KB`, 60 fps; out/full door travel into `ext_m2_m9`:
  `0 missing, 0 deferred` textures, 560 KB linear free, 60 fps; direct exterior start in matching spawn cell
  `ext_m2_m10`: `0 missing, 0 deferred`, 5024 KB linear free, 60 fps. An earlier 4 MB `streamMinFree` probe loaded
  `ext_m2_m9` beside `ext_m2_m10` with only 992 KB textures/138 deferred and OOM at start, so the 8 MB threshold was
  restored. On PSP, distant terrain now keeps its grid on the card (reads one cell's samples on cache miss instead of
  holding ~1.1 MB in the game heap); with the streamed record stores, compact Atom/skeleton/actor storage,
  static-geometry precache with 5-byte/vertex relight metadata, and dialogue/enchantment/leveled data,
  `streamMinFree=4 MB` loads full-package `ext_m2_m10` + neighbour `ext_m2_m9` with `0 missing, 0 deferred` textures at
  55–56 fps PPSSPP. The build now requests `MEMSIZE=1` (`PSP_LARGE_MEMORY=1`, 64 MB mode): after two cells **36,416 KB**
  linear free; with all 9 streamed neighbours **19,824 KB**; four repeated reloads **19,584 / 19,712 / 19,584 KB**,
  all with `0 missing, 0 deferred` and no allocation failures/OOM. The provisional 4 MiB reserve is **met in 64 MB
  mode** (PPSSPP L3; physical L4/L5 deferred). The 24 MB fallback (`MEMSIZE=2` / CFW extra memory off; PSP-1000
  unsupported) leaves **3,648 KB** after initial entry and **2,928 KB** after reload and logs `64 MB mode not granted`.
  All 1,721 dialogue topics (including the 7 Voice topics' 4,596
  responses) are now spilled to the card; retained full-package game tables dropped from 7077 KB to 6626 KB, and
  compacting first-person item slot maps dropped them further to 6508 KB; streaming first-person item records
  (`records_fp_items.mwrs`, 3,063 items, 303 KB) dropped them to 6287 KB and raised ship linear free to 5408 KB
  (`quick-key-use` viewmodel path passes on out/full and legacy out/world); deferring third-person body maps to
  `game_thirdperson.json` dropped retained tables to 6122 KB; packing voice paths into one sorted buffer dropped
  them to 5896 KB; compacting the runtime record-store index reduced retained tables to 5584 KB; streaming
  enchantment definitions (`records_enchantments.mwrs`) reduced them to 5471 KB; streaming leveled lists
  (`records_leveled.mwrs`) reduced them to 5260 KB. A non-default full-island interior (`vivec__arena_hidden_area`)
  loads with 274 refs / 6 actors, `0 missing, 0 deferred`, 5664 KB linear free after entry, 60 fps; Balmora
  exterior `ext_m2_m2` streams through `ext_m2_m1`/`ext_m3_m3` neighbours with `0 missing, 0 deferred`, 2768 KB
  linear free after entry and 60 fps. Collision load now reserves its nine hidden-triangle floats up front (fixing the
  exact-size collision-array reallocation during reload), the PSP cell arena is 1664 KiB, the UI theme ownership is
  transferred without retaining a duplicate, the texture-pack index capacity is released on teardown, and the known
  cell table is reserved once. Full-package `ext_m2_m10` + `ext_m2_m9`: 64 MB mode leaves 36,416 KB linear free
  after two cells and 19,824 KB with all 9 neighbours; 24 MB fallback leaves 3,648 KB after entry and 2,928 KB after
  reload. Default `out/world` legacy `walkto`, save-load, rest-cancel, combat-hit, menu save/load, inventory and
  dialogue-topic scenarios also pass. On
  `out/full` interior start `imperial_prison_ship`: `world: entered
  Imperial Prison Ship (262 refs), textures 1196 KB, linear free 40864 KB` (64 MB mode), 0 missing/0 deferred, 60 fps; its
  `chargen_shipdoor` enters `ext_m2_m9` with 2750 KB textures and 0 missing/0 deferred, 60 fps; full-package ship
  save/load also succeeds (`save: loaded ...save_001.json, Imperial Prison Ship at 61 -135 -105`, 60 fps). On `out/world`
  with `MWPSP_DATA_ROOT=ms0:/PSP/GAME/MWPSP/data`, record
  stores opened from `ms0:` and two cells (`ext_m2_m9` + neighbour `ext_m2_m10`) loaded through the background
  worker with `0 missing, 0 deferred`, 1792 KB linear free and 60 fps. Streamed `Object` and `ActorDef` definitions are now bounded: `GameData::trimStreamedCaches` /
  `ActorCollection::evictUnpinned` evict oldest-loaded definitions not pinned by live `Ref`s, inventory or the
  streaming worker (budgets 256 objects / 64 actors), called from `World::trimStreamedDefinitions` on the 5 s
  eviction tick. PPSSPP evidence: natural `stream: evicted 149 objects, 0 actors (cache 256 objects, 61 actors; pins
  240 objects, 21 actors)`; forced `stream-trim` `evicted 151 objects, 41 actors` (24 MB `150 objects, 41 actors`)
  with cells still 0 missing/0 deferred. Standalone C++ reader prototype `source/platform/record_store.{hpp,cpp}`
  (compact index: ~511 KB index bytes + ~308 KB entries for the full island, no per-id string allocation) +
  `tools/test/psp_record_store.cpp` passes (`PASS: PSP record store reader`); the bounded LRU reference
  `source/platform/record_cache.{hpp,cpp}` + `tools/test/psp_record_cache.cpp` also passes; runtime uses the typed
  pointer-safe pinned cache instead (JSON caching would duplicate memory). CI also has a `psp-emulator-smoke` job: pinned PPSSPP v2.0.1 AppImage
  (sha256 `410bb04b598ff084a469d9cd77885c1c03f190510e9b6875e6a4d9fecc534a78`) under `SDL_VIDEODRIVER=offscreen`
  running the release EBOOT against an empty data root (synthetic fixture). Locally verified with the same pinned
  AppImage under offscreen (`frames/s 48`, `PSP asset manifest absent`); PPSSPP flatpak verification also works under
  offscreen when the desktop has no active outputs. The GitHub Actions job itself is NOT RUN yet. Public API check
  `GET /repos/Kenzuka/MWPSP/actions/runs` returned `total_count: 0` on 2026-12-22 — no runs have executed on this
  fork yet; enabling Actions is a maintainer step.
- Compressed cell inflate hardening: `zfile.cpp` uses a 4 KB per-stream input buffer (12 KB less per open compressed
  file) and both stream and whole-file inflate paths retry once after spending the memory reserve with an explicit
  `zfile: ... spending reserve and retrying` log. PPSSPP `ext_m2_m10` → `ext_m2_m9` neighbor load: both cells loaded
  with 0 missing/0 deferred textures, no inflate failure, 57–60 fps after load.
- Magic screen framing and effect summary: Stats and Magic use the original thick frame; Magic lists 8 rows and shows
  the selected spell/enchantment effect line (name, magnitude range, duration) above the cost/power line; bottom action
  hints were rescaled to fit inside the frame. PPSSPP forced Magic: `Star of the West` shows `Absorb Fatigue 200`,
  59–60 fps (`/tmp/ui-magic-frame.png`).
- Quick-key overview: holding SELECT during normal play draws a framed `QUICK KEYS` panel listing UP/RIGHT/DOWN/LEFT
  with each assigned item or spell name (or `(EMPTY)`), updating live while SELECT+D-pad assigns. PPSSPP scripted
  inventory assignment then SELECT hold: `hud: quick key overview shown`, 59–60 fps (`/tmp/ui-quick-overview.png`).
- Dropped/projectile item preload: the two common item meshes (`iron dagger`, `iron arrow`) are loaded once after
  the cell is ready (`viewmodel: preloaded 2 common item pieces (linear free 1168 -> 1104 KB)`), so the first dropped
  item/arrow draw does not read a piece. PPSSPP `force-worlditem`: no first-use `w_iron_dagger_item`/`w_iron_arrow_item`
  load, 53–56 fps; P2-H open residual closed (64 KB bounded cost).
- Level-up window: thickened original frame, per-attribute `menu_button_frame` rows with picked/focus overlays,
  `xN` multiplier markers and framed OK button. PPSSPP forced levelup renders cleanly
  (`/tmp/ui-levelup-frame.png`), with no allocation failures. Remaining shared dialog metric styling remains P1.
- Options widgets: `drawPspOptions` now draws a dark/gold slider with a bright thumb and value for numeric rows
  (difficulty, volumes, look sensitivity, dead zone) and a bordered checkbox (filled gold when on) for boolean rows
  (hit numbers, best attack, subtitles, invert look). PPSSPP forced Options: 60 fps,
  `/tmp/ui-options-widgets.png`. Original multi-page layout remains port styling; key rebinding (5 gameplay action
  buttons, persisted) and menu transparency are implemented; movement/menu buttons remain fixed. Rebinding verified
  in PPSSPP: changing Controls row 3 from `CROSS` to `CIRCLE` wrote `binduse=1`, `bindcast=0` in `settings.txt`
  (swap with Cast/Sneak); `options-binding` scenario passes.
- HUD quick-key strip: four 26×26 slots left of the minimap draw the U/R/D/L direction letter and the assigned item's
  icon (or spell/ name initials), matching the 3DS `drawQuickStrip`; assignment remains SELECT+D-pad in Inventory/Magic.
  PPSSPP scripted Inventory assignment (`SELECT+UP` then close) logged `hud: quick key slots 1 assigned (U R D L)`,
  57–60 fps (`/tmp/hud-quickkeys.png`). Effect/skill tooltips and a dedicated quick-key overview screen remain open.
- List scrollbars: a shared `pspDrawListScrollbar` uses the original `menu_scroll_bar_vert` / `menu_scroll_button_vert`
  track/thumb art; applied to Barter, Container, Travel, Spell Shop, Repair, Alchemy, Recharge and Journal list/entry
  panes when content exceeds the visible window. PPSSPP forced Journal renders cleanly at 59–60 fps; service/header
  row styling remains P1.
- Dialogue service rows: the topic list now marks service rows (Persuasion/Barter/Travel/Spells/Spellmaking/Enchanting/
  Training/Repair/Share) with brighter gold labels and draws the 3DS `uiWrapList` divider between the service lead and
  topics. PPSSPP forced dialogue (`chargen door guard`): 59–60 fps, `/tmp/ui-dialogue-services.png`. Parchment history
  page art remains open.
- Message boxes: `drawPspMessage` now follows the 3DS/OpenMW sidebar rule: left-aligned word wrap; buttons
  stack full width along the bottom with the original `menu_button_frame` when the text fits, otherwise buttons move to
  a right-hand column and the text scrolls in the left column with a proportional `menu_scroll_bar_vert` /
  `menu_scroll_button_vert` scrollbar. Verification hook `mwpsp-force-message.txt` (`long`/`short`). PPSSPP
  `ext_m2_m9`: long message sidebar and short bottom stack both render cleanly, 57–60 fps
  (`/tmp/ui-message-long.png`, `/tmp/ui-message-short.png`).
- Map chrome/marker: local and world map screens now draw the original thick frame, and the player position marker
  uses the converted `menu_compass_large` texture rotated to the player's heading (falls back to the old triangle if the
  texture is absent). PPSSPP forced Map on `ext_m2_m9`: `map: original player arrow menu_compass_large 32x32`, 57–60 fps,
  capture `/tmp/ui-map-frame.png`.
- Dialog frames: travel, spellmaking, enchanting, rest/wait, arrest, death and end now draw the original
  `menu_thick_border` around their panels. Arrest prose was shortened/mixed-case so it fits inside the frame and no
  longer triggers the `RIGHT` button-badge substitution in narrative text. PPSSPP forced screens (`mwpsp-force-screen.txt`
  `enchant`/`rest`/`arrest`/`death`): 60 fps; captures `/tmp/ui-enchant-frame.png`, `/tmp/ui-arrest-frame.png`
  (`/tmp/ui-death-frame.png`), `/tmp/ui-rest-frame.png`. Remaining: level-up/dialog metric styling.
- Original window chrome on service/menu panels: `pspDialogPanel()` draws the dark interior inside the converted
  `menu_thick_border` 9-slice (with thin-line fallback) for barter, persuasion, spell shop, training, repair,
  container, inventory, alchemy, recharge and journal. PPSSPP Census office forced Inventory shows the frame loaded,
  60 fps (`/tmp/ui-inventory-frame.png`). Internal tab/grid/row layouts remain port styling (P1).
- Opening route verified with controller/scripted input: title → ship → race preview → office → Seyda Neen; opening
  `duties` topic grants journal/package/directions entries and 87 gold; platter pickup/theft lifecycle exercised
  (unwitnessed and witnessed/confiscation) without emulator crash.

- Inherited-case mapping: [research/CASE_COVERAGE.md](research/CASE_COVERAGE.md) records the 1,237 `tools/test/cases/`
  suite composition, the 221 current PSP smoke scenarios, and remaining semantic gaps (escort/pathfinding, full
  quest chapters, ranged/spell combat exchanges (melee exchange now covered), menu save/load round-trips, emulator smoke in CI).

## Current build artifacts (staged in `/tmp/mwpsp-psp-import/`)

- `EBOOT.PBP`: 3,181,199 bytes, sha256
  `065e4cfb7414e235c98c90e865a84b486d6fcdcb3bb117b3d03d69162d230cc0` (`MEMSIZE=1`, 64 MB mode)
- `EBOOT-profile.PBP`: 3,204,895 bytes, sha256
  `4331fe5129954398ddfe9b153289ba48e30d767f39225f6d74c8d53651fbb2e4` (`MEMSIZE=1`)
- `tex.pak` (matching installed full package): 44,146,832 bytes, sha256
  `6a901df78173a0f6bbd84625374b7059028945c487ffa6f45372c0cb909c6438`
- XMB menu art (committed under `tools/build/psp/`): `ICON0.PNG` 144x80 still icon, `ICON1.PMF` 144x80 PSMF/H.264
  animated icon (75 frames, 3 s; version 0014; strict PSMF layout check passes) and `PIC1.PNG` 480x272 background;
  EBOOT title `MWPSP`, `DISC_ID=MWPSP0001`. Source art is the project's own MW3DS emblem plus OFL Cinzel lettering
  (no game art); `tools/build/make_psp_art.py` regenerates deterministic assets. `python3 tools/test/psp_art_test.py
  --check-eboot build/psp/EBOOT.PBP` passes; release hook scan is `RELEASE_CLEAN`.
- Memory Stick `/run/media/kenzuka/disk/PSP/GAME/MWPSP/` carries the full `out/full` package (24,231 files,
  1,522,336,081 bytes, record-store streaming manifest; all sizes and SHA-256 checks verified) and the EBOOTs from
  `335090b` (`a42e15…` / `286b04…`, `MEMSIZE=1`), installed on 2026-12-22 after `4e47d0…` / `23461738…` and
  `e9f8af…` / `008660…`; existing `saves/` (`save_001.json` + `.meta`), `logs/` (including the 58,167-byte hardware
  crash log from the `4e47d0…` run) and card caches are preserved. On 2026-12-23 the Azura-ending/endgame EBOOTs
  `065e4c…` / `4331fe…` (release/profile) were installed via `install-to-psp.sh` with `data/tex.pak` verified to
  `6a901df…`; hashes re-verified after `sync`, then the card was unmounted. The same files remain staged in
  `/tmp/mwpsp-psp-import/`. PPSSPP release-EBOOT boot from the full package on `ms0:` reaches `PSP original main menu ready for
  ms0:/PSP/GAME/MWPSP/data; no cell loaded yet`, `title music: playing`,
  `audio: music music_special_morrowind_title.snd`. Physical PSP L4/L5 remains pending user hardware testing.

- P2-E decision: no optional renderer/audio follow-up applied; PPSSPP profiles show frames vblank-limited at
  16.6 ms with draw CPU ~2.9–4.3 ms and update ~0.6–0.8 ms (GE sync 0.01 ms). Levers are documented for revisit only
  with physical L5 hardware profiles; see BACKLOG P2-E.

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
- **Memory:** PSP user heap measured in PPSSPP is ~18 MiB in the 24 MB partition and ~50 MiB with `MEMSIZE=1` (64 MB
  mode; default build, requires CFW extra memory on PSP-2000/3000). The 4 MiB reserve is met in 64 MB mode
  (36,416 KB after two full-package cells, 19,824 KB with 9 neighbours); the 24 MB fallback leaves 3,648 KB after
  entry and 2,928 KB after reload and logs a warning. Full-world 2,538-cell content uses streamed record stores and
  precached static geometry. See [MEMORY_BUDGET.md](MEMORY_BUDGET.md).
- **Audio:** SND1 PCM16 for PSP. Title music plays on the title screen via `startTitleMusic` equivalent
  (`pspStartTitleMusic` + `audioUpdate()` in the title loop); game-thread descriptor handshake for the reader thread
  (new PSP threads need a device cwd; `cardfile` also retries `SCE_KERNEL_ERROR_NOCWD`); reader stack 32 KiB;
  `pumpMusic()` unconditional and opens the next track after track end; `audioUpdate()` checks/restarts a stopped
  reader and logs bounded starvation messages. Long looping effects (>=128 KB, `loop && pitch≈1`) stream through four
  8192-sample audio-driver loop rings (mixed like extra mono voices, including when no music/voice is active; refilled
  one 4096-sample block at a time through the two-slot card handle cache on `ms0:`, or a game-thread descriptor on
  `host0:` verification runs; the sound cache holds only short loops/effects/voices, ~44 KB on `ext_m2_m9` vs 866 KB
  before). `audio: music open failed` retries once after dropping cached data handles; mixer output failure logs
  `audio: PSP output stopped`.
- **Card file handles:** `source/platform/cardfile.*` keeps a two-slot LRU of raw `sceIoOpen` descriptors on PSP for
  `RecordStore`, `CardText`, `scriptstore`, `topicstore` and streamed loops instead of one per file. It is mutex
  protected, evicts on open failure, retries once after releasing the other slot, and establishes a thread cwd on
  `NOCWD`. `CardSlices`/cache writers close cached handles before rewriting; `pspLogFlush` no longer disables logging
  on a transient `sceIoSync` failure. Boot logs `open-file probe ... opened N more, next error ...`.
- **Weather precipitation:** Rain/Thunderstorm streaks, snow flakes, ash/blight flakes, dust clouds, two far-rain rings
  and landing splashes implemented in `source/psp/cell_renderer.cpp` with the same 3DS boxes/densities/wind/fade/storm
  rules; bounded 64-quad scratch batch drawn through `drawBatch` (frame arena, no per-frame heap), `rainExtras=true`
  and `snowFlakes=240`. Weather art (`art/weather/*.ptx`) loads lazily on first precipitation like the 3DS reference
  (`rain_sheet` 65 KB; rain/splash 68 KB total; ash/blight cloud 33 KB) to leave room for the 244 KB/207 KB weather
  loop sounds. Base package converts rain, ash, blight, rain sheet and splash; Bloodmoon conversion also emits
  snow_flake/blizzard_cloud, now exercised in PPSSPP (Snow/Blizzard logs above, 57–60 fps). First rain art load is
  synchronous (PPSSPP ~40 ms frame; hardware hitch not measured); see BACKLOG P2-F.
- **Saves:** writes `<save>.tmp`, prefers atomic rename, falls back to `.bak` recovery if PSP FAT overwrite rename fails;
  preserves previous save until success. Host-tested; Memory Stick power-loss/rename remains unverified physically.
  PSP writes synchronously via the streaming save path (`SaveImage` skipped; zlib allocations fall back from malloc to
  the cell/script arenas), avoiding a whole-file image copy when linear memory is nearly exhausted. Save/load dialog
  uses `pspSaveRow` (same row semantics as the shared `saveRow`), original thick frame, column headers, scrollbar and
  Save confirmation.
- **Controls:** analog nub = look; L/R = forward/back; D-pad = quick keys 1–4 in play; Cross tap = activate / hold =
  attack; Circle tap = cast / hold = sneak; Square = ready; Triangle = jump; Select tap/hold = POV/orbit; START =
  menu; Select+D-pad assigns quick keys in Inventory/Magic. UI badges: `STA`, `SEL`, `NUB`, button glyphs.
- **Verification-only hooks:** `MWPSP_AUTOINPUT=1`, `MWPSP_CAPTURE_FRAME=1`, `MWPSP_PROFILE=1`, `MWPSP_CHARGEN_DONE=1`
  and `host0:/mwpsp-force-*.txt` are compiled out of release. Check the release EBOOT has zero hook strings before
  staging.
- **Full game gap:** the default `out/world` package covers 167 cells; the full-island package `out/full` converts
  locally (all 2,538 ESM cells plus 752 generated terrain tiles, 0 missing, render audit clean, 1.5 GiB) and now loads
  both interiors and streamed exteriors in 64 MB mode (4 MiB reserve met in PPSSPP L3; bounded streamed object/actor
  caches landed; 24 MB fallback warns and leaves ~1.2–3 MB). Broader main-quest/faction/escort semantic coverage
  (P3-B), a physical L4/L5 verification pass and full 24 MB/64 MB hardware soak remain open; see [BACKLOG.md](BACKLOG.md). Carried-light
  relighting (world, actors, cached doors, pieces, viewmodel), werewolf view/claw, dynamic sky/caustics, weather
  precipitation and projectile/shadow/item paths are implemented and PPSSPP-verified above.
- **L4/L5** remain explicitly set aside until physical hardware is available; never infer hardware timings from
  PPSSPP.
