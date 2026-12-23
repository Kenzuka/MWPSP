# PSP backlog (prioritised)

Derived from current source and L3 evidence. One item per commit/branch; keep [STATUS.md](STATUS.md) as the short
handoff and this file as the ordered open work list. Status values: **OPEN**, **PARTIAL**, **DONE**.
Completed work is recorded in git history, not duplicated here. Items already implemented and verified in PPSSPP but
awaiting physical-PSP validation are not kept as open backlog entries; L4/L5 hardware validation is deferred and
recorded in [STATUS.md](STATUS.md)/[ROADMAP.md](ROADMAP.md).

## P0 — correctness, content and visible features

### P0-A Full Morrowind content: cells, objects, NPCs, dialogue, quests — OPEN
Current default package (`out/world`) covers 167 cells (63 interiors, 104 exteriors), 3,545 objects, 274 actors,
632 scripts, 581 dialogue topics / 7,544 responses, 307 journal entries. Full base game requires **2,538 cells,
11,927 objects, 2,675 NPCs, 2,358 dialogue topics / 23,693 responses**, including all quests/interiors outside the
default level.
- **Blocker:** default package already uses ~16 MiB of the ~18 MiB PSP user heap after an exterior load; plain
  `--world` does not fit.
- **Work:** add bounded ESM/cell object+actor streaming and shared-world persistence so all cells/objects can load on
  demand; extend converter/cell scope to the full island; validate every cell and main-quest chain. Preserve save state
  and object identity. No asset data in git.
- **Streaming design:** evidence and proposed incremental slices (on-demand object/actor record streaming with a
  compact package index, plus alternatives and open questions) are in
  [research/P0A_STREAMING_PROPOSAL.md](research/P0A_STREAMING_PROPOSAL.md); the concrete manifest/runtime
  contract is recorded in
  [decisions/0001-runtime-record-streaming.md](decisions/0001-runtime-record-streaming.md) (approved by maintainer;
  implementation in progress). Slice 1's standalone format prototype
  (`tools/convert/recordstore.py`, synthetic round-trip/checksum/determinism tests) is in CI and has an optional
  `MW3DS_RECORD_STORE=1` converter path (verified on `out/world`: 3,545 objects -> 1,221 KB, 274 actors -> 130 KB;
  `out/full`: 9,972 objects -> 2,363 KB, 2,885 actors -> 1,417 KB; audit clean); a temporary uncommitted runtime
  object-store probe cut boot tables to 8812 KB and raised ext_m2_m9 textures from 191 KB/216 deferred to
  2223 KB/42 deferred, but neighbour ext_m2_m10 still failed at 64 KB free and first frame stalled because lazy
  object materialisation exhausted the remaining 96 KB heap (reverted). **Approved Option A implementation
  (e0b9e94 + runtime streaming commit):** optional `record_store` manifest validation/emission and runtime loading
  are wired. PPSSPP on `out/world` streaming boot: `game: actor placeholders loaded (274), heap used 3889 KB` and
  `game: object records streamed (3545), 415 long texts, heap used 3911 KB` (legacy boot 6052 KB), 60 fps with
  save-load/combat/rest/dialogue scenarios passing. On `out/full` door travel into `ext_m2_m9`: `cell ... textures
  2750 KB (0 missing, 0 deferred)`, `world: outside in Seyda Neen ... linear free 560 KB`, 60 fps. Direct exterior
  start in the matching spawn cell `ext_m2_m10`: `0 missing, 0 deferred`, `5024 KB linear free` after entry, 60 fps.
  Neighbour streaming still does not fit: lowering the PSP `streamMinFree` threshold from 8 MB to 4 MB let
  `ext_m2_m9` stream beside `ext_m2_m10`, but with only `992 KB` textures / `138 deferred` and an OOM at start; the
  threshold was restored to 8 MB. Objectpaging now keeps the distant grid on the card on PSP (reading only one
  cell's 9x9 samples when it is built/cached); with that, plus the streamed stores, compact Atom/skeleton/actor data,
  static-geometry precache and dialogue/enchantment/leveled data, `streamMinFree=4 MB` lets `ext_m2_m10` load
  neighbour `ext_m2_m9` at 60 fps. In 64 MB mode (`MEMSIZE=1`) the two-cell town leaves 36,416 KB linear free
  (19,824 KB with all 9 neighbours; repeated reloads 19,584–19,712 KB), meeting the reserve target; the 24 MB
  fallback leaves 3,648 KB after entry and 2,928 KB after reload (P2-G). Spilling all 1,721 dialogue topics (including the 7 Voice topics' 4,596 responses)
  to the card reduced full-package retained game tables from 7077 KB to 6626 KB; compacting first-person item
  slot maps to vectors reduced it further to 6508 KB; streaming first-person items from `records_fp_items.mwrs`
  (3,063 items, 303 KB on card) reduced it to 6287 KB and raised ship linear free to 5408 KB; deferring third-person
  body maps to optional `game_thirdperson.json` reduced retained tables to 6122 KB; storing voice paths in one sorted
  buffer reduced them to 5896 KB; compacting the C++ record-store index (ids plus 24-byte entries, dropping the
  unused on-disk metadata copy) reduced retained tables to 5584 KB; streaming enchantment definitions
  (`records_enchantments.mwrs`, 573 records, 89 KB) reduced them to 5471 KB; streaming leveled lists
  (`records_leveled.mwrs`, 330 records, 55 KB) reduced them to 5260 KB. A non-default full-island interior
  (`vivec__arena_hidden_area`) loads with 274 refs / 6 actors, `0 missing, 0 deferred`, 5664 KB linear free after
  entry and 60 fps; Balmora exterior `ext_m2_m2` streams through `ext_m2_m1`/`ext_m3_m3` neighbours with `0 missing,
  0 deferred`, 2768 KB linear free after entry and 60 fps; full-package exterior save/load (`ext_m2_m10` + `ext_m2_m9`) writes/reloads the save and
  runs at 60 fps after dropping transient stream caches (`dropStreamedCaches`). Collision load now reserves nine
  hidden-triangle floats up front, the cell arena is 1664 KiB, UI theme ownership is transferred, packed-texture index
  capacity is released, the cell table is reserved once, static cell geometry is precached with source vertices
  released immediately, and skeleton/actor/Atom storage is compacted; measured 64 MB-mode and fallback reserve numbers
  are in P2-G. Dialogue/perception/
  opening, out/world combat voice and quick-key-equip viewmodel paths still pass. On `out/full` interior start `imperial_prison_ship`: `world: entered Imperial
  Prison Ship (262 refs), textures 1196 KB, linear free 4208 KB`, 0 missing/0 deferred, 60 fps; the ship door
  (`chargen_shipdoor`) then enters `ext_m2_m9` on `out/full` with `textures 2750 KB (0 missing, 0 deferred)` and
  60 fps. Full-package ship save/load round-trip also succeeds (`save: ...save_001.json written (Imperial Prison
  Ship)`, `save: loaded ...save_001.json, Imperial Prison Ship at 61 -135 -105`, 60 fps). On the `out/world`
  package with `MWPSP_DATA_ROOT=ms0:/PSP/GAME/MWPSP/data`,
  record stores opened from `ms0:` and the background worker loaded two cells (`ext_m2_m9` + neighbour
  `ext_m2_m10`) with `0 missing, 0 deferred`, 1792 KB linear free and 60 fps, confirming the ms0/background record
  path. Record stores are now wired into the runtime/manifest (`RecordStore` + streamed objects/actors/first-person
  items/enchantments/leveled lists, compact ids+24-byte index) and released on reload by `dropStreamedCaches()`.
  **Bounded streamed definitions (slice 3, implemented):** `GameData::trimStreamedCaches` and
  `ActorCollection::evictUnpinned` evict oldest-loaded streamed `Object`/`ActorDef` definitions not pinned by live
  `Ref`s, inventory or the active stream job; budgets 256 objects / 64 actors; `fx` world-visual and `mw3ds_*` objects
  are skipped/pinned, `objectStore.contains` prevents evicting non-store records, `InventoryItem::obj` caches are
  invalidated with `g_gameGeneration`, `carriedLights` cleared, and reloaded records are re-applied with their `fx`
  flags. `World::trimStreamedDefinitions` runs on the 5 s eviction tick; verification hook `force-trim`/scenario
  `stream-trim` forces budgets 0/0. PPSSPP L3: natural ship→Seyda Neen `stream: evicted 149 objects, 0 actors (cache
  256 objects, 61 actors; pins 240 objects, 21 actors)`; forced `stream-trim` `evicted 151 objects, 41 actors` (24 MB
  fallback `150 objects, 41 actors`), exterior still 0 missing/0 deferred. The standalone `RecordCache` LRU prototype
  stays a host-tested reference; runtime uses the typed pointer-safe pinned cache instead (JSON caching would duplicate
  memory). First-person/enchantment/leveled caches remain small bounded-by-content caches (full counts 3,063 / 573 /
  330 records) and are released on reload; per-cell eviction of those is a follow-up if measurements require it.
- **Progress (2026-12-22):** full-island package conversion now completes locally (not committed): `MW3DS_PROFILE=psp
  MW3DS_OUT=out/full python3 tools/convert/level.py --world --max-tex 128 --jobs 8` produced 3,290 cell files:
  all **2,538** ESM `CELL` records (1,134 interiors + 1,404 exteriors, 0 missing) plus 752 generated exterior grid
  tiles for seamless ocean/horizon; 3,524 textures (`tex.pak` 40,853,648 B), 1.5 GiB on disk, 956 s. Raw Morrowind.esm
  counts checked: 2,538 `CELL`, 11,927 object records (2,675 `NPC_` + 260 `CREA`), 2,358 `DIAL` records (1,698 topics,
  632 journal, 28 greeting/persuasion/service) and 23,693 `INFO`; the package exports 1,721 runtime dialogue topics /
  20,883 speaker-filtered responses and 620 journal quests (5 placeholder/`Alarm` topics and 12 journal quests with no
  script or dialogue reference are unreachable and omitted). `psp_render_audit.py --data out/full` reports
  `NO ISSUES FOUND`. Object/actor streaming (ADR 0001 Option A) now lets `out/full` load the ship interior, ship
  door → `ext_m2_m9`, direct `ext_m2_m10` + neighbour `ext_m2_m9`, and other full-island city cells with 0 missing/0
  deferred textures at 60 fps in PPSSPP; bounded per-cell object/actor definition eviction/pinning is implemented
  (slice 3 above), while broader quest-chain coverage remains open (the reserve is resolved in 64 MB mode; see P2-G).
- **Pre-streaming runtime measurement (2026-12-22, PPSSPP profile build, `MWPSP_DATA_ROOT=host0:/data`, `out/full`,
  historical baseline):** the
  interior start cell `imperial_prison_ship` now loads and renders at **57–60 fps** (`world: 3290 cells, game data in
  11373 ms`, `game: 9972 objects, 632 scripts, 1721 topics, 620 journals ... heap used 11161 KB`, cell entered with
  262 refs / 1196 KB textures / linear free 720 KB, steady `heap free 74–127 KB`). Under that pressure several
  viewmodel/hand-piece compressed reads fail (`zfile: compressed stream out of memory ... spending reserve and
  retrying` / `inflate failed (-4)`) and the assembled viewmodel reports 0 meshes. The ship door `chargen_shipdoor`
  unloads the interior and enters exterior `ext_m2_m9` but the cell fails to load:
  `cellmem: enterCell exterior ext_m2_m9 ... heap used 14482 KB, biggest block 1056 KB`,
  `cellmem stage: after cellLoad free 1172 KB`, then `world: failed to load ext_m2_m9`,
  `world: 17871 KB of heap used, biggest free block 32 KB`, `travel: failed to load Seyda Neen (linear free 32 KB)`,
  `notify: Could not load Seyda Neen (out of memory?). See log.txt.` and `loading: travel finished in 810.0 ms`.
  This quantifies P0-A: object/actor/dialogue/journal tables (~11 MB resident) alone must be streamed/evicted per
  cell before exteriors can load; no release or package behaviour was changed in this measurement. A temporary
  diagnostic build that skipped loading the dialogue/journal sections (saving ~1.2 MB, reverted) allowed the ship door
  to enter `ext_m2_m9` (`travel: Seyda Neen in 989 ms, feet -8482 -73627 230`, 352 batches / 13 actors), but the cell
  got only a **384 KB** texture budget (`200 deferred`, 14 within 400 units) and neighbours still waited for room
  (`world: 17803 KB of heap used, biggest free block 160 KB`); it confirms dialogue/journal alone is insufficient and
  object/actor streaming plus texture budgeting must be part of P0-A. Starting directly in exterior `ext_m2_m9` on
  the unmodified full package also fails to sustain a cell set: `heap used 12563 KB` before entry, cell loads with
  only `191 KB` textures (`216 deferred`, 19 within 400 units), `world: 64 KB of linear memory left`, neighbour
  `ext_m2_m10` cannot load (`world: cannot read ...ext_m2_m10.json`, `world: failed to load ext_m2_m10`), and the
  game holds the player in Seyda Neen; the full package therefore needs real object/actor streaming + texture
  budgeting regardless of start cell.
- **Acceptance:** full-game package loads/travels without OOM; all main quest chapters and representative side quests
  are traversable; object/NPC/dialogue/journal counts reconcile against ESM; audit clean on every cell.

### P0-C Dynamic lights — DONE (PPSSPP)
Implemented on PSP for world/cell geometry: equipped light contribution (per-vertex OpenMW falloff, radius/colour ×0.8)
and Night Eye (`0.7 × min(1, effectTotal(43)/100)`) baked into expanded/cached vertex colours. Carried light relights
only cached batches/vertices inside the current/previous sphere and refreshes on ≥8-unit movement (57–58 fps PPSSPP
with a 128-radius lantern). World library actor meshes also relight dynamically at 15 Hz from their stored GE-layout
base colours (RGB565, ~84 KB for Seyda Neen's 42,078 verts): `Session::updateLights` collects nearby lamps/other torches into `Actor::lampNow`
and the renderer applies day/night actor tint, ambient/Night Eye, `heldLight`, owner lamps and carried light; updates
are skipped when tint/ambient/carried state is unchanged, far actors skip per-vertex carried-light transforms, and
only visible-state changes write back. PPSSPP night lantern: `light: actors relit 343 meshes, 42078 verts`, 464 KB
linear free, 60 fps steady / 57–58 walking, draw actors 0.01 ms after initial relight. Night Eye forced via
`mwpsp-force-nighteye.txt` (real active effect, magnitude 100, midnight Clear): `force-nighteye magnitude 100`,
`light: Night Eye ambient add 0.70`, `light: actors relit 312 meshes, 39174 verts`, 480 KB free, 60 fps
(`/tmp/nighteye.png`). Cached door batches relight in world space through their composed door transform (a coarse
placement sphere test per door first), verified in the Census office walking with the lantern:
`light: relit 1/2/4 cached door batches` near the door, 60 fps. Per-frame expanded piece meshes (race-preview/player
body and `npcDress` dressed actors) and the first-person `ViewModel` now receive `dynamicActorTint` through the
tinted `drawBatch`/`drawOrDefer` path; race preview relit 56 piece meshes (`light: piece meshes tinted 56`) at 60 fps,
first-person night lantern tinted 32 viewmodel meshes (`light: piece meshes tinted 32`, 496 KB linear free with RGB565 actor bases, 60 fps
steady / 57–58 walking), and `npcDress` frees library `baseColors` with its old meshes. The 3DS renderer's per-pixel
first-person torch path relies on a programmable fragment stage (light-ramp texture sampled by view depth); the PSP
Graphics Engine is fixed-function and has no fragment shader or depth-texture sample, so OpenMW's per-vertex falloff
is the final PSP path. This visual compromise is documented and does not hide gameplay-critical objects; Night Eye,
equipped lights, actor lights, doors and viewmodel/piece lighting all use it. Verified by PPSSPP captures and the
`nighteye`/`light` smoke scenarios.
- **Acceptance:** torch/equipped light visibly lights nearby world, actors and doors; Night Eye brightens world and
  actors consistently; PPSSPP capture/logs + profile cost; no release-only hooks.

## P1 — GUI fidelity (remaining original-layout work)

Current native screens exist and are reachable, but several still use port layout/procedural styling. Reference:
[research/M4_UI_GAP.md](research/M4_UI_GAP.md) and [research/M4_UI_REFERENCE.md](research/M4_UI_REFERENCE.md).

| Item | Where | Remaining work |
|---|---|---|
| Inventory | `drawPspInventory` | Original thick frame, five-tab row, gold + encumbrance load header, selected-item WT/VAL, original 8-column icon grid with equipped/magic cell backgrounds (L/R tabs, D-pad grid navigation, selection outline, stack counts) and a compact left-margin equipped-gear strip (up to 8 equipped icons on `menu_icon_equip` backgrounds); a full paperdoll remains a possible styling follow-up; keep filters/actions. |
| Journal | `drawPspJournal` | Original thick frame, Century Gothic body text and Century Gothic Big entry title now used; entry/topic text sits on the original scroll parchment page crop with dark ink and a dark-panel fallback; preserve filters/search/links. (Daedric font is routed for the Credits placeholder heading; no other in-game Daedric font text is identified in the converted UI.) |
| Dialogue | `drawPspDialogue` | Century Gothic history text and big speaker name, bright service-row lead list and divider, and the original parchment history page (central unrolled `scroll.ptx` crop with dark ink, dark-panel fallback) now done; topic/service semantics stay. |
| Map | `drawPspMap`/`drawPspWorldMap` | Original thick frame, `menu_compass_large` player arrow, `menu_map_smark` custom-note marker and Detect Animal/Enchantment/Key markers (`menu_map_dcreature`/`dmagic`/`dkey`, same effect ranges as the 3DS) now used on local/world map and HUD minimap, with art/dot fallbacks; local/world map now has original `compass` chrome and a framed zoom gauge (`ZOOM n.nX` with gold track/thumb) driven by L/R; keep panning/discovery/fog. |
| Book/scroll | `drawPspBook` | Original art, inline pictures, Take(lit)/Close/Prev/Next button art, `_pressed` states on controller press and continuous line scrolling with proportional scrollbar for scrolls now done. |
| Services | barter/container/travel/training/repair/spellmaking/enchanting/recharge/persuasion/spell-buying | Shared transactions/rules stay; original thick frame on all service screens; overflowing lists draw the original vertical scrollbar track/thumb; focused rows use a beveled gold selection (`pspFocusRect`); Persuasion, Spell Shop, Travel, Training, Repair and Recharge headers now have a gold divider rule (`pspDialogRule`). |
| Rest/wait, level-up, arrest, death, end | `drawPspRest` etc. | All use the original thick border frame; level-up rows/OK use original button frames and multiplier markers; shared dialog metrics remain port styling. |
| Options | `drawPspOptions` | Four original-style tabs now exist (`Prefs`, `Audio`, `Video`, `Controls`); numeric options draw sliders and booleans checkboxes; Video has persisted `View Distance` (Auto/Max/Mid/Min → `view=`) and `Menu Transparency` (0–100, default 57 → `menutransparency=`); Controls now rebinds the five gameplay action buttons (`Use / Attack`, `Cast / Sneak`, `Ready`, `Jump`, `POV`) with conflict swapping and persisted `binduse/bindcast/bindready/bindjump/bindpov=` settings (movement/menu buttons remain fixed); keep settings persistence. |
| Message/confirm boxes | `drawPspMessage` | Adaptive 3DS-derived layout done: left-aligned word wrap, bottom full-width original-frame buttons when text fits, right-hand button column + proportional scrollbar for long text; confirm boxes use thick frame; message panels now add HUD_Box's inset top/left highlight and bottom/right shadow inside the original thin frame. |
| Widgets/fonts | UI | Scrollbars, sliders, checkboxes using original `menu_on_dot`/`menu_off_dot` 16×16 art (procedural fallback), spinners, `_pressed`, cursors, map markers; Century Gothic regular and Century Gothic Big load and route (dialogue speaker name, journal entry title), with Magic Cards fallback; original Daedric font loads and routes for the Credits placeholder heading (`book: font daedric 128x128`). |
| Tooltips/quick keys | UI | Four HUD quick-key slots left of the minimap show direction letters and assigned item icons/spell initials (assignment stays SELECT+D-pad); Four HUD quick-key slots show direction letters and assigned item icons/spell initials; holding SELECT opens a framed quick-key overview; Magic shows selected spell effects/summary and a SELECT-held framed EFFECTS panel (all effects with magnitude/duration/area/range); Stats skills pages have Up/Down selection with governing attribute/class rank and a SELECT-held framed skill description overlay; Inventory shows category stats (weapon damage/condition, armor rating/condition, tool quality/uses, apparatus quality) plus equipped-gear strip. |
| Movies/credits | `Session::playMovie` | Explicit unavailable message path remains for Bink movies; Credits now shows a framed original-style panel with Century Gothic Big heading and the explicit unavailable notice (the title-menu video loop and Bink decoding are still not converted for PSP). |

## P2 — memory, streaming, rendering performance and converter

### P2-A Async cell streaming and transition latency — DONE (PPSSPP; L4/L5 hardware timing deferred)
PSP cell loads are synchronous under the loading splash; exterior neighbour streaming now uses a bounded single-job
worker thread when the package is on `ms0:` (real PSP path): `startStreamJob` creates a 64 KB `MWPSP cell stream`
thread, the worker sets `ms0:/` as its thread I/O cwd (new PSP threads otherwise get `SCE_KERNEL_ERROR_NOCWD`) and
runs the existing parse/read path; `finishStreamJob` waits/deletes the one job on the main thread and integrates it.
`host0:` PPSSPP regression builds keep the synchronous path because PPSSPP rejects worker `host0:` cwd changes.
Texture-cache, texture-pack and linear-heap locks were added for worker/main concurrency. PPSSPP test package on
`ms0:/PSP/GAME/MWPSP/data`: `world: streamed ext_m2_m9 in 2593 ms (in the background)`, frames continue, no crash;
door travel to Seyda Neen with the ms0 package measured `loading: travel finished in 1935.9 ms (cell Seyda Neen)`,
60 fps after load, with the neighbour explicitly waiting for room (3184 KB linear free < streamMinFree). Profile
builds log `loading: <start|restart|travel> finished in N ms (cell ...)`; baseline door travel was 1929.4 ms in
PPSSPP. Multi-door verification (`mwpsp-force-door.txt` now accepts one door id per line, activated after each cell
transition) ran Office → Seyda Neen → Fine-Mouth's Shack → Seyda Neen → Office in PPSSPP: each travel logged
`loading: travel finished` (1938.6 ms, 1187.2 ms, 2765.9 ms, 558.8 ms), old cells were unloaded
(`cellmem: unloaded ...`), office re-entered at 268 refs with 60 fps and no crash/allocation failure. Same-cell
async-vs-sync comparison in PPSSPP (start `ext_m2_m10` -> neighbour `ext_m2_m9`, `out/world`, profile builds): the
`host0:` synchronous path now logs `world: streamed ext_m2_m9 in 2591 ms (synchronous), textures 3278 KB, linear free
1840 KB, heap used 16150 KB`; the `ms0:` worker path logs `world: streamed ext_m2_m9 in 2592 ms (in the background),
textures 3278 KB, linear free 1504 KB, heap used 16480 KB`. Read duration is equivalent within emulator noise (the
worker adds a 64 KB stack/overhead, 1 ms difference); PPSSPP timing is not hardware timing. Acceptance is met at L3:
bounded single-job stream queue, A→B→A reclamation verified, transition/stream latency measured before/after; physical
PSP timing and soak remain deferred L4/L5 validation in STATUS/ROADMAP rather than open implementation work.
- **Acceptance:** transition latency measured before/after; no unbounded queue or memory growth; A→B→A reclamation.

### P2-B Object/shared-placement budget — DONE (PPSSPP)
The PSP `refBudget()` compared free heap to an impossible 6 MiB threshold, shrinking the profile budget (5000) to
3/4 of the current object count on every call; an exterior route logged `523 objects ... over the budget of 392`
even though it was well under the profile budget. The shrink now happens only when the object count is already over
budget and the heap is pressured (reserve spent or <128 KB free), so normal keys retain all 523 objects with no
over-budget/eviction log (PPSSPP `ext_m2_m10` → `ext_m2_m9`, 57–60 fps). The policy is now extracted into
`source/platform/psp_object_budget.hpp` (`pspObjectBudget`) and covered by host test
`tools/test/psp_object_budget.cpp` (also run in CI): under/at budget and reserve-held non-pressure keep the profile
budget; over budget with spent reserve or <128 KiB free shrinks to 3/4 of the current count. Full-world persistent
object/placement streaming belongs to P0-A.
- **Acceptance:** no silent object drop; budget/eviction policy explicit and tested.

### P2-C Far texture deferral and terrain texture-layer edges — DONE (PPSSPP)
Nearest-first cell texture budgeting skips far textures when a cell exceeds the 6144 KB residency cap and logs
`cell: ... near texture deferred: name (N units)` / `N deferred textures are within 400 units`; default cells load
0 deferred / 0 missing. Converter terrain chunks now use one global texture order/base texture for the whole terrain
(`Terrain.texture_order`) instead of per-chunk base choices, so adjacent chunks composite identical weights on their
shared edge; synthetic seam test `tools/test/psp_terrain_seam.py` passes and is in CI. The default package was
reconverted with the seam fix (`MW3DS_PROFILE=psp MW3DS_OUT=out/world python3 tools/convert/level.py --max-tex 128
--jobs 8`) and audited in PPSSPP at noon Clear on three representative exterior cells (showing terrain across chunk
boundaries): Ashlands `ext_1_m1` (`/tmp/ext-1-m1-a.png`, turned view `/tmp/ext-1-m1-e1.png`), Ascadian Isles
`ext_m3_m5` (`/tmp/ext-m3-m5-s.png`) and West Gash `ext_m2_m3` (`/tmp/ext-m2-m3-n.png`). No chunk-edge texture
weight/tiling seams were visible; `cell: ext_m2_m3.cel: ... (0 missing, 0 deferred)` and 60 fps were logged, and
`python3 tools/test/psp_render_audit.py --data out/world --screenshot ...` reported `NO ISSUES FOUND` for those
captures. `tex.pak` remained byte-identical (`31e40553...`).
- **Acceptance:** visual audit on representative exterior cells; deferrals logged and bounded.

### P2-D Compressed cell inflate failure — DONE (PPSSPP)
`zfile: inflate failed (-4)` (`Z_MEM_ERROR`) seen on exterior neighbor streaming (`ext_m2_m10`). `ZStream`'s input
buffer is now 4 KB (was 16 KB, saving 12 KB per open compressed file), and both stream and whole-file inflate paths
retry once after spending the memory reserve, logging `spending reserve and retrying`; malformed input still reports
the existing explicit error. PPSSPP `ext_m2_m10` → neighbor `ext_m2_m9` load: both cells loaded with 0 missing/0
deferred, no zfile failure, 57–60 fps after load; reserve-retry path is defensive (not hit in the passing run).

### P2-G Default package heap headroom — RESOLVED (64 MB mode; fallback partial)
The build now requests `MEMSIZE=1` (`PSP_LARGE_MEMORY=1` in `Makefile.psp`), the CFW's largest user partition
(PPSSPP: ~50 MiB heap; PSP-2000/3000 with ARK/CFW extra memory enabled: up to ~48 MiB heap). On `out/full` with the
full-island package:
- two-cell `ext_m2_m10` + `ext_m2_m9`: `0 missing, 0 deferred`, **36,416 KB** linear free after entry;
- all 9 streamed neighbours (3×3): `0 missing, 0 deferred`, **19,824 KB** linear free, 55–56 fps PPSSPP;
- four repeated `save-load=4` reloads: **19,584 / 19,712 / 19,584 KB** linear free, `0 missing, 0 deferred`, no
  allocation failures/OOM.
The provisional 4 MiB reserve is met in this configuration (PPSSPP L3; physical L4/L5 validation remains pending, and
the PSP CFW extra-memory setting must be enabled). Evidence: `full-exterior-save-load and save-quest-state (setup journal/global/equipped item persisted across save-load)`, `full-seyda-neen` and repeated
save-load runs on `out/full`; `full-ship-save-load`/`full-ship-door` (40,864 KB free on the ship); legacy
`out/world` save-load/rest/combat/menu/inventory/dialogue/walkto scenarios pass.
The earlier 24 MB fallback (CFW extra memory off / `MEMSIZE=2` / unsupported PSP-1000) still boots and now leaves
**3,648 KB** linear free after initial entry and **2,928 KB** after reload (previously 736/576 KB), still below 4 MiB;
the boot log warns `64 MB mode not granted ... running in the 24 MB fallback`. Improvements: compact static cell
geometry precache with 5-byte/vertex relight metadata and immediate release of packed source vertices; compact `Atom`
table/64 KiB blocks; compact skeleton keys; quantised actor source/influences; collision reserve and cell-arena
ownership fixes.
- **Acceptance:** 64 MB mode reserve >= 4 MiB with no allocation failures/OOM across save/load, weather, menu/UI and
  repeated A→B→A transitions; fallback remains playable and warns. Physical hardware validation is deferred.

### P2-E PSP renderer/audio architecture follow-ups — DONE (PPSSPP decision; hardware profiling deferred)
No optional renderer/audio lever is justified by the profiles available without physical hardware. Current PPSSPP
profile runs are vblank-limited at 16.6 ms (~57–60 fps) with draw CPU 2.9–4.3 ms and update 0.6–0.8 ms in the Census
office and 2.9 ms draw in an exterior; GE sync is ~0.01 ms. Candidates were reviewed and deliberately not applied:
16-bit indexed draws/vertex-format changes, mipmaps, alpha-batch sorting beyond center sort, actor-mesh draw merging,
cell-geometry LOD, viewmodel/PlayerBody fp-piece pre-expansion, sprite-ring sizing for heavy spell scenes, and sound
cache tuning. Applying them now would trade memory/complexity against a cost not measurable in PPSSPP; revisit each
only with L5 physical-hardware profiles (backlog P2-A/L4-L5). Sprite ring remains at 400 quads/frame.

### P2-I Memory Stick open-file exhaustion, audio and ship-exit fall — DONE (PPSSPP; physical retest pending)
The pre-64 MB EBOOT hardware log (`f0d407…`) showed `viewmodel: no ms0:/PSP/GAME/MWPSP/data/fp/skeletons.skl`, no
music opening and a log ending at the first `sceIoSync` failure. Full-package streaming held five `.mwrs` record-store
descriptors plus texts/scripts/topics/tex.pak/log/loops/music; the PSP allows only ~9–11 simultaneous opens
(`SCE_KERNEL_ERROR_MFILE`), while PPSSPP allows ~60, hiding it in L3. New `source/platform/cardfile.*` is a two-slot
PSP card-handle LRU shared by `RecordStore`, `CardText`, `scriptstore`, `topicstore` and loop streaming (reopens on
eviction, releases the other slot and retries on open failure, retries once after setting a thread device root on
`NOCWD`); cache files close cached handles before rewrite; host0 verification loops keep their game-thread descriptor
because PPSSPP cannot give worker threads a `host0:` cwd; music open retries after dropping cache handles. Also fixed
title-screen music (`pspStartTitleMusic` + `audioUpdate` in the title loop), loop mixing when no music/voice is active,
4096-sample loop refills, transient `pspLogFlush` sync errors no longer disabling the log, and a boot `open-file probe`.
PPSSPP L3: release/profile title boot logs `title music: playing` / `audio: music music_special_morrowind_title.snd`;
`full-ship-door` PASS with `travel: Seyda Neen`, `playerbody: redguard male, 6 meshes`, `profile body: swim 0 ground 1`,
ship loop and music; `full-ship-race` (ship door -> race menu) PASS; `full-ship-save-load`, `full-exterior-save-load`,
`full-seyda-neen` PASS with no `card: open failed`; legacy `out/world` opening/dialogue/book/scroll/menu-save/menu-load
6/6 PASS. Host tests and release hook scan pass. The 2026-12-22 hardware log confirmed `open-file probe ... opened 9 more,
next error 0x80020320`, title/game music, viewmodel and ship-door landing, then crashed approaching the dock guard in the
24 MB fallback (under 1 MiB free): `preloadRacePreview` now builds preview-only (6 meshes, not full 27), and PSP
`openPendingMenu` drops non-current exterior neighbours + idle caches when opening the race menu under 2 MiB free
(PPSSPP 24 MB fallback: 2 cells dropped, heap free 175 KB -> 4,167 KB, race screen renders; 64 MB `full-ship-race` PASS).
Azura-ending/endgame EBOOTs (`065e4c…` / `4331fe…`) are staged in `/tmp/mwpsp-psp-import/` and were installed on the Memory Stick on 2026-12-23 (saves/logs preserved; card unmounted after sync). Physical PSP retest remains pending. On hardware, the
firmware log still shows `64 MB mode not granted` for the 24 MB fallback; enabling the CFW extra-memory setting should
grant `MEMSIZE=1` (64 MB mode) and remove the pressure altogether.

### P2-H Dropped items / projectiles residual — DONE (PPSSPP)
Base dropped-item and arrow/bolt/thrown-item fp-piece drawing is implemented and verified in PPSSPP
(`force-worlditem`). Spell bolts with no model draw a bounded untextured additive glow fallback with a short fading
trail (`projectile: additive glow fallback`); modelled spell bolts (`pfx_*bolt_auto`) animate their pieces (track /
billboard / alpha / UV / flipbook / path frames) and shed their `#pfx` particle sprites along flight (3DS
effectmanager rule; bounded by the shared 400-quad sprite cap); PPSSPP forced run logged `projectile: modelled bolt
fx/age ... (pfx_destructbolt_auto)` alongside the glow fallback, effects ~1.9 ms/frame at 53–56 fps in that 3-projectile
stress shot. Common dropped/ammo item meshes (`iron dagger`, `iron arrow`) are now preloaded once after cell load
(bounded 2 pieces, 64 KB linear; PPSSPP force-worlditem: `preloaded 2 common item pieces`, no first-use piece load,
53–56 fps).

## P3 — verification and release

### P3-A PPSSPP behavioral runner and default-package smoke matrix — DONE (PPSSPP)
- `tools/test/psp_runner.py` launches one EBOOT in a private PPSSPP root with read-only data symlink, hook files,
  AUTOINPUT scripts, regex log expectations, log capture and process-group cleanup; host-tested by
  `psp_runner_test.py` (3 tests, CI).
- AUTOINPUT supports `<ms> [buttons...]`, `nub`, `goto <x> <y>`, `goto npc <id>`, `face <x> <y>`, `talk <id>`,
  `topic <name>`, `journal <quest>`, `choice <value>`, `persuade <kind>`, `setjournal <quest>:<index>`, `equip <id>`, `global <name>`, `tap`; multi-word ids/names are kept, `goto` uses the gameplay layout's L forward button (fixed
  from the old nub-move axis) and logs `autoinput: arrived`.
- `tools/test/psp_smoke.py` has 68 default scenarios plus 389 location-specific ones (457 total; definitions checked by
  `psp_smoke_test.py` in CI, 3 tests):
  - UI/HUD: inventory, stats, journal, options (+ prefs/audio/video/controls), map, map-zoom, detect, dialogue,
    dialogue-topic, magic/skill tooltips, book/scroll, level-up, rest, arrest, death, end, message-long, message-short, hudfx,
    quick-keys, quick-key-assign, quick-key-empty, quick-key-use, menu-pause, race, birth, classcreate, classlist, method, quiz, review, spellmake, enchant;
  - gameplay/world: worlditem (dropped dagger/arrow/bolt), combat-swing, combat-exchange (Seyda Neen mudcrab melee hit/damage both sides), werewolf, nighteye, light, opening-duties,
    theft-crime (guard witness/bounty/crime greeting), persuasion, door-travel, save-load (real save + reload),
    weather-rain, weather-ash, sky-noon, walkto (L-trigger goto steering -> arrival);
  - services: spellmake/enchant screens, location-specific barter (Arrille deal), spell-shop (Masalinie Merian spell purchase + learned spell + cast-without-selection notice),
    training (Caius Cosades), silt-strider travel (Darvame Hleran), repair screen (Meldor), enchanting screen
    (Galbedir), spellmaking screen (Estirdalin);
  - quests/factions: caius-orders (Caius Cosades), join-mages, mages-quest (Ajira duties), mages-mushrooms (Ajira mushroom hand-in -> `MG_BCShrooms` 100 finished), `mages-mushroomsstart` (Ajira mushroom samples quest start -> `MG_BCShrooms` 10), `mages-reports` (Ajira stolen reports hand-in -> `MG_StolenReport` 100 finished + shield potions/spell absorption), `mages-reportsstart` (Ajira stolen reports quest start -> `MG_StolenReport` 10), `mages-sabotagestart` (Ajira fake soul gem quest start -> `MG_Sabotage` 10 + Fake Soul Gem), `mages-warlockstart` (Ajira Warlock's Ring quest start -> `MG_WarlocksRing` 10), `mages-warlock` (Ajira Warlock's Ring hand-in -> `MG_WarlocksRing` 100 finished), `mages-staffstart` (Ajira Staff of Magnus quest start -> `MG_StaffMagnus` 10), `mages-staff` (Ajira Staff of Magnus hand-in -> `MG_StaffMagnus` 100 finished), `mages-flowers` (Ajira flower hand-in -> `MG_Flowers` 100 finished + 6 Cheap Restore Magicka), `mages-flowersstart` (Ajira flower samples quest start -> `MG_Flowers` 10), `mages-huleendone` (Edwinna Elbert Huleen's hut report -> `MG_Apprentice` 100 finished + 2 Scroll of The Fifth Barrier), `mages-huleenscamp` (Edwinna Elbert dead Scamp branch -> `MG_Apprentice` 20), `mages-bowl` (Ajira ceramic bowl hand-in -> `MG_Bowl` 100 finished), `mages-bowlstart` (Ajira ceramic bowl quest start -> `MG_Bowl` 10 + 10 gold), `mages-retbookstart` (Edwinna Elbert Chimarvamidium quest start with MG_Apprentice 100 -> `MG_ReturnBook` 10 + Chimarvamidium), `mages-retbookdone` (Edwinna Elbert Chimarvamidium report with MG_ReturnBook 30 -> `MG_ReturnBook` 100 finished + Almsivi/Divine Intervention amulets), `mages-excavstart` (Edwinna Elbert excavation report quest start rank 4 with MG_Science 100 -> `MG_Excavation` 10), `mages-excavdone` (Edwinna Elbert excavation report hand-in choice 1 -> `MG_Excavation` 100 finished + report removed), `mages-nchustart` (Edwinna Elbert Chronicles of Nchuleft quest start choice 1 -> `MG_NchuleftBook` 10 + 250 gold), `mages-nchudone` (Edwinna Elbert Chronicles of Nchuleft hand-in choice 3 -> `MG_NchuleftBook` 100 finished + book removed), `mages-nchukeep` (Edwinna Elbert Chronicles of Nchuleft choice 4 keep branch -> response and journal remains `MG_NchuleftBook` 10), `mages-stopcompstart` (Ranis Athrys unsanctioned training quest start rank 2 with MG_JoinUs/PayDues 100 -> `MG_StopCompetition` 10), `mages-stopcompdone` (Ranis Athrys unsanctioned training report choice 1 -> `MG_StopCompetition` 100 finished), `mages-stopcompkill` (setup KILL onlyhestandsthere + Ranis report choice 1 -> `MG_StopCompetition` 100 finished + 4 Scroll of Elemental Burst:Fire), join-fighters, fighters-quest (Eydis orders contract), `fighters-ratsstart` (Eydis cave rat quest start -> `FG_RatHunt` 10), `fighters-rats` (Drarayne Thelas cave rat topic -> `FG_RatHunt` 50 + Storage Key), `fighters-debtstart` (Eydis debt money quest start -> `FG_DeseleDebt` 10), `fighters-debt` (Eydis 200-gold debt repayment -> `FG_DeseleDebt` 100 finished + 100 gold share), `fighters-verethi` (setup KILL Dovres Verethi -> Eydis report completes `FG_VerethiGang` 100 + 1000 gold), `fighters-suranstart` (Percius Mercius bandits in Suran quest start with FG_BeneranBounty 100 -> `FG_SuranBandits` 10), `fighters-vasstart` (Percius Mercius Vas quest start -> `FG_Vas` 10), `fighters-beneranstart` (Percius Mercius Nerer Beneran quest start with FG_Vas 100 -> `FG_BeneranBounty` 10), `fighters-verethistart` (Eydis Verethi Gang quest start -> `FG_VerethiGang` 10), `fighters-hunger` (setup KILL Hunger -> Eydis report completes `FG_HungerLoose` 100 + 1000 gold), `fighters-hungerstart` (Eydis Sarano Tomb quest start -> `FG_HungerLoose` 10), `fighters-agentsstart` (Eydis Telvanni agents quest start -> `FG_Telvanni_agents` 1), `fighters-agents` (setup KILL four Telvanni agents -> Eydis report completes `FG_Telvanni_agents` 100 + 400 gold), `fighters-poachersstart` (Eydis egg poachers quest start -> `FG_Egg_Poachers` 1), `fighters-poachers` (setup KILL Sevilo Othan + Daynila Valas -> Eydis report completes `FG_Egg_Poachers` 100 + 100 gold/4 potions), `fighters-durastart` (Eydis Dura gra-Bol quest start -> `FG_OrcBounty` 10), `fighters-dura` (setup KILL Dura gra-Bol -> Eydis report completes `FG_OrcBounty` 100 + 250 gold), `fighters-orcsstart` (Eydis Orcs quest start -> `FG_AlofsFarm` 10), `fighters-orcs` (setup KILL Burub gra-Bamog -> Eydis report completes `FG_AlofsFarm` 100 + 500 gold), `fighters-codebookstart` (Eydis code book quest start -> `FG_Sottilde` 10), `fighters-codebook` (Eydis Sottilde code book hand-in -> `FG_Sottilde` 100 finished + 50 gold),
    join-hlaalu, join-temple, temple-quest, `temple-ihini` (setup KILL Bjadmund -> Endryn Llethan report completes `TT_StAralor` 100 + Ancestral Wisdom Staff); `temple-ihinistart` (Endryn Llethan Ihinipalit quest start rank 5 -> `TT_StAralor` 10 + scrolls), `temple-ihinikill` (setup KILL Bjadmund before quest + Endryn Llethan report -> `TT_StAralor` 100 finished + Ancestral Wisdom Staff), `temple-hassour` (setup KILL Dagoth Fovon -> Tuls Valen report completes `TT_Hassour` 100 + 2 Cure Blight potions/2 scrolls); `temple-hassourstart` (Tuls Valen Hassour quest start -> `TT_Hassour` 10), `temple-galomdeus` (setup KILL Raxle Berne -> Tharer Rotheloth report completes `TT_GalomDeus` 100); `temple-galomkill` (setup KILL Raxle Berne + Tharer Rotheloth report -> `TT_GalomDeus` 100 finished + Warden's Ring/Saint's Shield/Veloth's Judgement), `temple-galomsstart (Tharer Rotheloth Galom Daeus quest start -> `TT_GalomDeus` 10 + Warden's Ring/Veloth's Judgement/Belt of Balyna's Soothing Balm), `temple-ebonystart` (Tholer Saryoni Ebony Mail quest start -> `TT_Assarnibibi` 10), `temple-ebonymail` (Tholer Saryoni Ebony Mail hand-in -> `TT_Assarnibibi` 110 finished + Temple rank 9), `temple-sanctus` (Endryn Llethan Sanctus Shrine report -> `TT_SanctusShrine` 100 finished + 4 books), `temple-sanctusstart` (Endryn Llethan Sanctus Shrine quest start -> `TT_SanctusShrine` 10), `temple-sanctusvow` (Endryn Llethan Sanctus Shrine choice 1 vow of silence -> `TT_SanctusShrine` 20), `temple-disease` (Endryn Llethan Tanusea Veloth report -> `TT_DiseaseCarrier` 100 finished + 2 Cure Blight potions), `temple-diseasestart` (Endryn Llethan leave Vivec City quest start -> `TT_DiseaseCarrier` 10), `temple-diseasekill` (setup KILL Tanusea Veloth + Endryn Llethan report -> `TT_DiseaseCarrier` 110 finished), `temple-kand` (Tharer Rotheloth Mount Kand report -> `TT_MountKand` 110 finished), `temple-lette` (Tharer Rotheloth Lette cure report -> `TT_CuringTouch` 100 finished + BookSkill_Restoration4), `temple-lettestart` (Tharer Rotheloth Lette quest start -> `TT_CuringTouch` 10), `temple-lettekill` (setup KILL Lette + Tharer Rotheloth Lette report -> `TT_CuringTouch` 200 finished), `temple-shoes` (Endryn Llethan Shoes of St. Rilms hand-in -> `TT_RilmsShoes` 100 finished), `temple-shoesstart` (Endryn Llethan Shoes of St. Rilms quest start -> `TT_RilmsShoes` 10 + heroism/health potions), `temple-shoeskeep` (Endryn Llethan Shoes choice 2 keep branch -> journal remains `TT_RilmsShoes` 10), `temple-hairshirt` (Uvoo Llaren Hair Shirt of St. Aralor hand-in -> `TT_HairShirt` 100 finished), `temple-hairshirtstart` (Uvoo Llaren Lost Kogoruhn quest start -> `TT_HairShirt` 10), `temple-cleaver` (Uvoo Llaren Cleaver of St. Felms hand-in -> `TT_FelmsCleaver` 100 finished), `temple-cleaverstart` (Uvoo Llaren Cleaver of St. Felms quest start rank 5 -> `TT_FelmsCleaver` 10), `temple-cleaverkeep` (Uvoo Llaren Cleaver choice 2 keep branch -> journal remains `TT_FelmsCleaver` 10), `temple-crosier` (Uvoo Llaren Crosier of St. Llothis hand-in -> `TT_LlothisCrosier` 100 finished), `temple-crosierstart` (Uvoo Llaren Crosier of St. Llothis quest start -> `TT_LlothisCrosier` 10), `temple-crosierkeep` (Uvoo Llaren Crosier choice 2 refusal -> journal remains `TT_LlothisCrosier` 10), `temple-heathen` (Uvoo Llaren Assantus Hansar report -> `TT_MinistryHeathen` 100 finished + 3 Cure Common potions), `temple-heathenstart` (Uvoo Llaren Assantus Hansar quest start -> `TT_MinistryHeathen` 10), `temple-heathenkill` (setup KILL Assantus Hansar + Uvoo Llaren report -> `TT_MinistryHeathen` 200 finished), `temple-compassion` (Tuls Valen compassion cure hand-in -> `TT_Compassion` 110 finished + BookSkill_Restoration3), `temple-compassionstart` (Tuls Valen compassion quest start -> `TT_Compassion` 10 + Cure Blight potion), `temple-compassionkeep` (Tuls Valen compassion no-potion choice 2 -> `TT_Compassion` 100 finished), `temple-maargan` (Tuls Valen Maar Gan report -> `TT_MaarGan` 100 finished + Death Blow of Abernanit), `temple-maarganstart` (Tuls Valen Maar Gan quest start -> `TT_MaarGan` 10), `temple-fourstart` (Tholer Saryoni Four Corners first corner -> `TT_DagonFel` 10), `temple-gambol` (Tholer Saryoni Gambolpuddy completion response), `temple-fourdone` (all four Four Corners journals done -> Tholer Saryoni completion response), `temple-fourfourth` (Tholer Saryoni Four Corners fourth corner + Gambolpuddy -> `TT_AldDaedroth` 10), `temple-foursecond` (Tholer Saryoni Four Corners second corner -> `TT_AldSotha` 10), `temple-fourcorners` (Tholer Saryoni Four Corners third corner -> `TT_BalUr` 10), `temple-false` (Tuls Valen False Incarnate report -> `TT_FalseIncarnate` 100 finished + 3 Restore Health), `temple-falsestart` (Tuls Valen False Incarnate quest start -> `TT_FalseIncarnate` 10), `temple-falsekill` (setup KILL Elvil Vidron + Tuls Valen False Incarnate report -> `TT_FalseIncarnate` 100 finished), `temple-graces-complete` (all seven pilgrimage journals done -> `TT_SevenGraces` 100 finished), `temple-graces` (Feldrelo Seven Graces topic -> `TT_SevenGraces` 10 + The Pilgrim's Path), join-thieves, thieves-quest, `thieves-diamond` (Habasi diamond hand-in -> `TG_Diamonds` 100 finished + Exclusive Invisibility), `thieves-diamondstart` (Habasi diamond quest start -> `TG_Diamonds` 10), `thieves-vintagestart` (Habasi Vintage Brandy quest start -> `TG_VintageBrandy` 10), `thieves-vintage` (Habasi Vintage Brandy hand-in -> `TG_VintageBrandy` 100 finished + 1000 gold), `thieves-neranostart` (Habasi Nerano Manor quest start -> `TG_ManorKey` 10), `thieves-nerano` (Habasi Nerano Manor key hand-in -> `TG_ManorKey` 100 finished + 500 gold), `thieves-bitterfail` (Stacey Bitter Cup failure choice -> `TG_BitterBribe` 110 finished), `thieves-enemyparley` (Stacey `help us fight` report -> `TG_EnemyParley` 100 finished + 500 gold), `thieves-enemystart` (Stacey `help us fight` quest start -> `TG_EnemyParley` 10), `thieves-balstart` (Stacey Bal Molagmer intro -> `TG_SS_Generosity1` 1 + both Bal Molagmer gloves), `thieves-hlervustart` (Stacey Hlervu Locket quest start with Bal Molagmer gloves -> `TG_SS_Generosity1` 10), `thieves-hlervudone` (Stacey Hlervu Locket report -> `TG_SS_Generosity1` 100 finished), `thieves-hlervukill` (setup KILL Braynas Hlervu + Stacey Hlervu Locket report -> `TG_SS_Generosity1` 110 finished), `thieves-deedstart` (Stacey forged land deed quest start with Bal Molagmer gloves -> `TG_SS_Generosity2` 10), `thieves-deeddone` (Stacey forged land deed report -> `TG_SS_Generosity2` 100 finished), `thieves-slaverstart` (Stacey Brallion ring quest start with Bal Molagmer gloves and TG_SS_Enamor 100 -> `TG_SS_GreedySlaver` 5), `thieves-slaverdone` (Stacey Brallion ring report -> `TG_SS_GreedySlaver` 100 finished), `thieves-nadsstart` (Stacey Nads Tharen quest start -> `TG_BrotherThief` 10), `thieves-nadsdone` (Stacey Nads Tharen key hand-in choice 1 -> `TG_BrotherThief` 100 finished + 500 gold), `thieves-nadskeep` (Stacey Nads Tharen choice 2 keep key -> response and journal remains `TG_BrotherThief` 10), `thieves-plutostart` (Stacey history books quest start -> `TG_SS_Plutocrats` 10), `thieves-plutodone` (Stacey history books report -> `TG_SS_Plutocrats` 100 finished), `thieves-corruptstart` (Stacey corruption quest start with TG_SS_Generosity1 100 -> `TG_SS_Yngling` 10), `thieves-corruptdone` (Stacey Yngling ledger hand-in choice -> `TG_SS_Yngling` 100 finished), `thieves-corruptfail` (Stacey Yngling destroyed-ledger branch -> `TG_SS_Yngling` 110 finished), `thieves-gobletstart` (Stacey Dwemer goblet quest start with TG_SS_Plutocrats 100 -> `TG_SS_ChurchPolice` 10), `thieves-gobletdone` (Stacey Dwemer goblet report -> `TG_SS_ChurchPolice` 100 finished), `thieves-enamorstart` (Stacey Enamor quest start -> `TG_SS_Enamor` 10 + Note to Salyn Sarethi + Enamor), `thieves-enemypercius` (Percius Mercius `help us fight` dialogue chain -> `TG_EnemyParley` 70), `thieves-bitterstart` (Stacey Bitter Cup quest start -> `TG_BitterBribe` 10), `thieves-bitterdone` (Stacey Bitter Cup report -> `TG_BitterBribe` 100 finished + Grandmaster's Pick), `thieves-bitter` (Eydis Bitter Cup hand-in -> `TG_BitterBribe` 50), `thieves-southwall` (Habasi South Wall master report -> `TG_BalmoraDefenses` 100 finished), `thieves-southwallstart` (Habasi `jobs` start with TG_BrotherBragor 100 -> `TG_BalmoraDefenses` 5), `thieves-bragorstart` (Habasi New-Shoes Bragor quest start -> `TG_BrotherBragor` 10), `thieves-bragor` (Habasi New-Shoes Bragor report -> `TG_BrotherBragor` 100 finished + 1000 gold), `thieves-overduestart` (Habasi Dwemer artifacts quest start -> `TG_OverduePayments` 10), `thieves-overdue` (Habasi Dwemer artifact hand-in -> `TG_OverduePayments` 100 finished + tools), morag-join (Ethasi Rilvayn redirect), `morag-writstart` (Eno Hlaalu join -> probationer writ `MT_WritOran` 10 + Honorable Writ), `morag-brotherhood` (Eno Hlaalu Miun-Gei note -> `MT_DB_Contact` 100 finished), `morag-dbstart` (Eno Hlaalu Dark Brotherhood quest start -> `MT_DB_Contact` 10), `morag-assernerairan` (setup KILL Durus Marius with MT_S_Sublime 100 -> Eno Hlaalu completes `MT_DB_Assernerairan` 100 + 2000 gold), `morag-aldsotha` (setup KILL Severa Magia with MT_DB_Assernerairan 100 -> Eno Hlaalu completes `MT_DB_AldSotha` 100 + Black Hands Dagger), `morag-carecalmo` (Eno Hlaalu ultimatum refusal -> `MT_DB_Carecalmo` 100 + 1000 gold), `morag-darys` (Eno Hlaalu Movis Darys report -> `MT_DB_Darys` 100 + 1000 gold), `morag-fleetness` (Eno Hlaalu Sanguine Fleetness belt hand-in -> `MT_S_Fleetness` 100 + belt removed), `morag-webspinner` (Eno Hlaalu final Thread hand-in with global 25 -> `MT_S_Fleetness` 100, threadswebspinner 26 + SkillMephala_SP), `morag-fleetkeep` (Eno Hlaalu Sanguine Fleetness refusal choice 2 -> journal remains `MT_S_Fleetness` 10), `morag-fleetnessstart` (Eno Hlaalu Sanguine Fleetness quest start -> `MT_S_Fleetness` 10), `morag-hornyfist` (Eno Hlaalu Sanguine Horny Fist glove hand-in -> `MT_S_HornyFist` 100 + glove removed), `morag-redwisdom` (Eno Hlaalu Sanguine Red Wisdom ring hand-in -> `MT_S_Red` 100 + ring removed), `morag-sureflight` (Eno Hlaalu Sanguine Sureflight belt hand-in -> `MT_S_Sureflight` 100 + belt removed), `morag-swiftblade` (Eno Hlaalu Sanguine Swiftblade glove hand-in -> `MT_S_Swiftblade` 100 + glove removed), `morag-grandmaster` (Eno Hlaalu retire choice -> `MT_Grandmaster` 110 finished + Morag Tong rank 9), `morag-writ` (setup KILL Feruren Oran -> Eno Hlaalu completes `MT_WritOran` 100). `morag-yasalmibaal` (setup KILL Odaishah Yasalmibaal -> Eno Hlaalu completes `MT_WritYasalmibaal` 100 + 500 gold), `morag-vendu` (setup KILL Ethal Seloth + Idroso Vendu -> Eno Hlaalu completes `MT_WritVendu` 100 + 1000 gold), `morag-galasa` (setup KILL Galasa Uvayn -> Eno Hlaalu completes `MT_WritGalasa` 100 + 1000 gold), `morag-mavon` (setup KILL Mavon Drenim -> Eno Hlaalu completes `MT_WritMavon` 100 + 1000 gold), `morag-bemis` (setup KILL Mathyn Bemis -> Eno Hlaalu completes `MT_WritBemis` 100 + 1000 gold), `morag-brilnosu` (setup KILL Brilnosu Llarys -> Eno Hlaalu completes `MT_WritBrilnosu` 100 + 1000 gold), `morag-ienith` (setup KILL Navil Ienith -> Eno Hlaalu completes `MT_WritNavil` 100 + 2000 gold), `morag-baladas` (setup KILL Baladas Demnevanni with C3_DestroyDagoth 50 -> Eno Hlaalu completes `MT_WritBaladas` 100 + 5000 gold), `morag-therana` (setup KILL Therana with C3_DestroyDagoth 50 -> Eno Hlaalu completes `MT_WritTherana` 100 + 10000 gold), `morag-varro` (setup KILL Larrius Varro with C3_DestroyDagoth 50 -> Eno Hlaalu completes `MT_WritVarro` 100 + 4000 gold), `morag-bero` (setup KILL Dram Bero with C3_DestroyDagoth 50 -> Eno Hlaalu completes `MT_WritBero` 100 + 3000 gold), `morag-saren` (setup KILL Toris Saren -> Eno Hlaalu completes `MT_WritSaren` 110 + 500 gold); `morag-sarenstart` (Eno Hlaalu Toris Saren quest start -> `MT_WritSaren` 10 + Honorable Writ).
- Fresh verification EBOOT run of the full default matrix after key rebinding: **50/50 passed**
  (`psp_smoke.py --data out/world`, 2026-12-22; location scenarios verified individually on their start-cell EBOOTs).
- `psp_render_audit.py --data out/world` → `RENDER AUDIT: NO ISSUES FOUND`; host test suite (Python + C++ guard band,
  object-budget policy, effect render, UV animation, input mapping, save replacement, data-path safety, asset manifest,
  PTX1 pack/import) passes.

### P3-B Full-content quest/faction/escort scenarios — OPEN (full package runnable; coverage expanding)
- The inherited suite has 1,237 cases (`tools/test/cases/`). [research/CASE_COVERAGE.md](research/CASE_COVERAGE.md)
  maps current coverage and gaps: escort/follow chains, engine pathfinding routes, full main-quest/faction chains
  beyond the opening/Caius/Ajira steps, and complete spell-cast/combat-hit exchanges.
- ADR 0001 streaming now loads the full package on PSP/PPSSPP: full-package scenarios `full-balmora`,
  `full-sadrith-mora`, `full-vivec-exterior`, `full-ald-ruhn`, `full-seyda-neen`, `full-ship-door`, `full-ship-race`, `full-ship-save-load`, `full-exterior-save-load` and
  `morag-join-vivec`, `stream-trim` are in the smoke matrix; broader quest/escort/pathfinding coverage remains open.
  New full-package faction scenarios: `redoran-helm` (Neminda Founder's Helm turn-in -> `HR_FoundersHelm` 100 finished), `redoran-helmkeep (Neminda Founder's Helm choice 2 keep branch -> journal remains `HR_FoundersHelm` 10), `redoran-helmstart (Neminda Founder's Helm quest start with HR_Courier/FindDalobar 100 -> `HR_FoundersHelm` 10), `redoran-guard` (Neminda Athyn Sarethi guard report -> `HR_GuardSarethi` 100 finished + 200 gold), `redoran-guardstart` (Neminda Athyn Sarethi guard quest start rank 3 -> `HR_GuardSarethi` 10), `redoran-dalobar` (Neminda Mathis Dalobar report -> `HR_FindDalobar` 100 finished), `redoran-dalobarstart` (Neminda Mathis Dalobar quest start with HR_MudcrabNest/Courier 100 -> `HR_FindDalobar` 10), `redoran-madmilk` (Athyn Sarethi Arethan Mandas cure report -> `HR_MadMilk` 110 finished), `redoran-madmilkstart` (Athyn Sarethi Arethan Mandas quest start -> `HR_MadMilk` 10), `redoran-slander` (Athyn Sarethi duel report -> `HR_HonorChallenge` 100 finished), `redoran-slanderstart` (Athyn Sarethi slander quest start with HR_ClearSarethi 100 -> `HR_HonorChallenge` 10), `redoran-varvur` (Athyn Sarethi Varvur rescue report -> `HR_RescueSarethi` 100 finished + Redoran rank 1), `redoran-varvurstart` (Athyn Sarethi Varvur Sarethi quest start -> `HR_RescueSarethi` 10), `redoran-persius2` (Percius Mercius guard referral -> `HR_Stronghold` 130), `redoran-persius` (Percius Mercius guard recruitment report -> `HR_Stronghold` 150), `redoran-council` (Galsa Gindu councilor stronghold order -> `HR_Stronghold` 210), `redoran-guards` (Galsa Gindu guard recruitment order -> `HR_Stronghold` 110), `redoran-build0` (Galsa Gindu stronghold foreman errand -> `HR_Stronghold` 60), `redoran-build3` (Galsa Gindu stronghold final phase order -> `HR_Stronghold` 270), `redoran-build2` (Galsa Gindu stronghold phase 2 order -> `HR_Stronghold` 170), `redoran-build` (Galsa Gindu stronghold phase 1 order -> `HR_Stronghold` 90), `redoran-stronghold` (Galsa Gindu contract + 5000 gold hand-in -> `HR_Stronghold` 50), `redoran-shurin` (setup KILL Daroder Helni + Enjine -> Athyn Sarethi report completes `HR_Shurinbaal` 100), `redoran-shurinkill` (setup KILL Shurinbaal leaders before quest + Athyn Sarethi report -> `HR_Shurinbaal` 100 finished), `redoran-shurinstart` (Athyn Sarethi Shurinbaal quest start -> `HR_Shurinbaal` 10), `redoran-clear` (Athyn Sarethi Bralen Carvaren report -> `HR_ClearSarethi` 100 finished), `redoran-clearstart` (Athyn Sarethi Bralen Carvaren quest start -> `HR_ClearSarethi` 10), `redoran-quest` (join House Redoran, duties + hostile mudcrabs journal entry), `redoran-courier` (Neminda Cure Disease potion turn-in -> `HR_Courier` 100 finished), `redoran-courierstart` (Neminda Cure Disease potion quest start -> `HR_Courier` 10 + Cure Common Disease potion),
  `join-imperial-legion` (General Darius, chain cuirass), `cult-almshalf` (Iulus Truptor alms donation choice 3 -> IC_8_Nord_alms 50 finished + 2 Fortify Personality), `cult-alms` (Iulus Truptor alms donation choice 4 -> `IC_8_Nord_alms` 60 finished + Shoes of Conviction), `cult-almsfail` (Iulus Truptor alms failure choice 2 -> `IC_8_Nord_alms_not` 1 finished), `cult-scrib` (Synnolian Tunifus scrib jelly hand-in -> `IC4_scrib` 50 finished + potions/alembic), ``cult-marshmerrowstart` (Synnolian Tunifus lay healer greeting choice 1 -> `IC1_Marshmerrow` 1 + Quality Fortify Strength potion), `cult-marshdone` (Synnolian Tunifus 5 marshmerrow hand-in -> `IC1_Marshmerrow` 50 finished + Restore Health potion and Apprentice's Mortar and Pestle, `cult-marshfail` (Synnolian Tunifus marshmerrow failure choice 2 -> `IC1_Marshmerrow_not` 1 finished), 5 marshmerrow removed), `cult-muckstart` (Synnolian Tunifus muck lay healer task greeting -> `IC2_Muck` 1 + 4 Bargain Restore Health + 80 gold), `cult-muckdone` (Synnolian Tunifus 5 muck hand-in -> `IC2_Muck` 50 finished + Cure Common Disease potion, `cult-willowdone` (Synnolian Tunifus 5 willow anther hand-in -> `IC3_willow` 50 finished + Cure Paralyzation potion and The Four Suitors of Benitah, `cult-corkdone` (Synnolian Tunifus 5 corkbulb root hand-in -> `IC5_corkbulb` 50 finished + Cure Common Disease and Restore Health potions, `cult-ratdone` (Synnolian Tunifus 5 rat meat hand-in -> `IC6_rat` 50 finished + Cure Poison potion, `cult-netchdone` (Synnolian Tunifus netch leather hand-in -> `IC7_netch` 50 finished + 5 Quality Magicka Resistance and Belt of Balyna's Soothing Balm, Netch Leather removed), The Wraith's Wedding Dowry and Charwich-Koniinge Volume 1, 5 Rat Meat removed), 5 Corkbulb Root removed), 5 Willow Anther removed), Alchemists Formulary and Apprentice's Retort, 5 muck removed), `cult-argonianstart` (Iulus Truptor Argonian alms quest start with IC_8_Nord_alms 50 -> `IC9_Argonian_alms` 1), `cult-buckalms` (Iulus Truptor Buckmoth alms choice 3 with 100 gold -> 100 gold removed, `cult-buckfail` (Iulus Truptor Buckmoth alms failure choice 2 -> `IC10_Buckmoth_not` 1 finished), `cult-shirtalms` (Iulus Truptor shirt and vest hand-in choice 3 -> `IC11_shirt` 50 finished + Common Shirt removed and A Dance in Fire, `cult-shirtfail` (Iulus Truptor shirt and vest failure choice 2 -> `IC11_shirt_not` 1 finished), `cult-dinneralms` (Iulus Truptor Cyrodilic brandy hand-in choice 3 -> `IC12_dinner` 50 finished + brandy removed and Right/Left Hand of Zenithar), `cult-dinnerfail` (Iulus Truptor Cyrodilic brandy failure choice 2 -> `IC12_dinner_not` 1), `cult-richalms` (Iulus Truptor 500-drake Cunius Pelelius donation choice 3 -> `IC13_rich` 50 finished + 500 gold removed and scrolls added), `cult-richfail` (Iulus Truptor Cunius Pelelius donation failure choice 2 -> `IC13_rich_not` 1 finished), `cult-poniusalms` (Iulus Truptor Canctunian Ponius pledge choice 3 -> `IC14_Ponius` 50 finished + 1000 gold removed and Zenithar Whispers), `cult-poniusfail` (Iulus Truptor Canctunian Ponius pledge failure choice 2 -> `IC14_Ponius_not` 1 finished), Chapter 7 added), Scroll of Fphyggi's Gem-Feeder and Scroll of Didala's Knack added, `IC10_Buckmoth_alms` 50 finished), `join-imperial-cult` (Lalatia Varian, 50-gold pledge +
  journal/For my Gods and Emperor) and `join-telvanni` (Raven Omayn, two-step confirmation). The AUTOINPUT setup hook
  (`mwpsp-force-setup.txt`) adds main-quest scenario coverage: `caius-chain` (report -> Blades join -> 200 gold orders
  -> A1_2_AntabolisInformant stage 1) and `sharn-chain` (errand skull stages 10/15 -> Nerevarine cult notes stage 20),
  with exact quest-stage assertions through the new `journal <quest>` AUTOINPUT step. The Vivec informant branches
  are also covered in the full package: `vivec-addhiranirr` (stages 15 -> 30 -> 45 finished), `vivec-duvianus`
  (stage 12 -> 15 via the first dialogue choice) and `vivec-huleeya` (stages 1 -> 2). `vivec-mehra-milo` exercises
  NPC `AiTravel` pathfinding across the Library of Vivec (`ai: mehra milo package 1 done`), with the player stepping
  aside so the NPC path is not blocked, and asserts stages 10 -> 20 -> 30 -> 50 finished. The Ald-ruhn informant
  Hassour Zainsubani is covered by `zainsubani-form` (stage 20) and `zainsubani-gift` (book hand-in stage 31 ->
  Ashlanders notes stage 50 finished). Also `combat-exchange` covers a real melee exchange (player and mudcrab both deal damage), `combat-ranged` covers bow/arrow projectile combat (fires iron arrow, hit and damage), `alchemy-brew` covers apparatus-driven potion brewing from two shared-effect ingredients (Drain Fatigue Potion, `alchemy-fail` (default Alchemy skill russula+coprinus attempt -> `alchemy: failed (2 shared effects, factor 13)` + potion failed notice), 2 effects); `scroll-cast` covers casting a one-use scroll from the Magic screen (Scroll of Hellfire kills a mudcrab and is consumed); `enchanted-item-cast` covers on-use enchanted item casting from the Magic screen (Feather Belt cast twice); `lockpick-chest` covers lockpicking a level-15 chest with a Master's Lockpick (Security 100, `lockpick-fail` (default Security + ROLL:99 on level-15 chest -> chance 9%, failed + Lock pick failed.), TP/AIM setup -> security done); `probe-trap` covers disarming Caius's trapped chest with a Grandmaster's Probe (Security 100, `probe-fail` (default Security + ROLL:99 on level-75 trap -> chance 23%, failed + Disarm trap failed.), TP/AIM setup -> Trap disarmed); `pickpocket-take` covers sneak pickpocketing Baladas Demnevanni (fixed roll 0, expensive robe taken); `pickpocket-caught` covers the caught path (fixed roll 99, crime +25 seen); `spell-damage` covers a harmful spell cast killing a mudcrab (`magic: cast vampire touch`, `spell-fail` (fire bite cast at default skill -> magic: cast fire bite + You failed casting the spell.), `combat: mudcrab died`), and `dagoth-gares-dialogue` uses the setup `TP`/`ENABLE` directives to cover Dagoth Gares's dialogue (stages 40/48/49). `caius-corprus-orders` and `divayth-fyr-corprus` cover the start of the corprus cure (Caius Tel Fyr stage 5; Divayth Fyr artifact gift and choices, stages 15/20/25); `yagrum-boots` (stage 40), `divayth-fyr-potion` (boots hand-in, choices 1/4/5, stage 50 finished) and `caius-promotion` (`A2_4_MiloCaiusGone` stage 5, Blades rank 4, `A2_4_MiloGone` stage 1) complete the cure arc; `milo-note`, `mehra-escape-scroll` and `holamayan-prophecy` cover the Milo escape/lost-prophecies stages 10/20/50; `nibani-incarnate`, `sulmatuul-third-trial` and `sulmatuul-third-trial-tokens` cover the start of the Incarnate chapter (stages 1/10/15); `cavern-moon-and-star` covers the Cavern of the Incarnate pickup (Moon-and-Star, Nerevarine faction, ghosts shown, stage 50 finished; movie notice non-blocking); `urshilaku-hortator` covers Urshilaku Nerevarine (B1 stages 1/25/50), and `zainab-nerevarine`/`zainab-bride`/`zainab-counsel` cover the Zainab Nerevarine start (B3 stages 1/3/4/5), and `ahemmusa-safe-place` covers the Ahemmusa start (B2 stages 1/5/10); `erabenimsun-wise-woman` (B4 stage 5) and `han-ammu-ashkhan` (B4 token hand-ins -> stage 40, `name you Nerevarine` -> 50) and `erabenimsun-seizing` (B4 stage 55 finished + The Seizing of the Erabenimsun) cover Erabenimsun; `redoran-sarethi`/`redoran-arobar`/`redoran-llethri`/`redoran-morvayn`/`redoran-ramoran`/`redoran-venim`/`redoran-hortator` cover the Redoran Hortator chain through `B5_RedoranHort` stage 70 finished and the Ring of the Hortator; `hlaalu-formulas` covers the Hlaalu house quest formula hand-in (`HH_IndEsp1` 100 finished); `hlaalu-velfred` covers the Crassius Curio Velfred respect turn-in (`HH_NordSmugglers` 100 finished + 1000 gold); `hlaalu-velfredstart` (Crassius Curio Velfred the Outlaw quest start with HH_EbonyDelivery 100 -> `HH_NordSmugglers` 10), `hlaalu-retaliation` covers the Ralen Hlaalo vengeance kill (`HH_Retaliation` 110 finished + 1000 gold); `hlaalu-retalboth` (setup KILL both Nine-Toes and Thanelen Velas + Nileno Dorvayn report -> `HH_Retaliation` 120 finished + 1000 gold), `hlaalu-retalnine` (setup KILL Nine-Toes + Nileno Dorvayn report -> `HH_Retaliation` 100 finished + 1000 gold), `hlaalu-retalstart` (Nileno Dorvayn Ralen Hlaalo quest start -> `HH_Retaliation` 10 + Hlaalo Manor Key), `hlaalu-eggmine` covers the Inanius egg mine queen kill (`HH_EggMine` 100 finished + 500 gold); `hlaalu-eggminekill` (setup KILL kwama queen_hhem before quest + Nileno Dorvayn report -> `HH_EggMine` 100 finished + 500 gold), `hlaalu-eggminestart` (Nileno Dorvayn Inanius egg mine quest start -> `HH_EggMine` 10), `hlaalu-bandits` covers the Dondos Driler final bandit order (`HH_Stronghold` 270); `hlaalu-build0` covers the Dondos Driler stronghold foreman errand (`HH_Stronghold` 60); `hlaalu-build2` covers the Dondos Driler stronghold phase 2 construction order (`HH_Stronghold` 170); `hlaalu-build1` covers the Dondos Driler stronghold phase 1 construction order (`HH_Stronghold` 90); `hlaalu-rent` covers the Odral Helvi rent and taxes turn-in (`HH_RentCollector` 100 finished); `hlaalu-rentrefuse` (Odral Helvi rent and taxes choice 2 refusal with 100 gold held -> journal remains `HH_RentCollector` 10), `hlaalu-rentkill` (setup KILL Manat Varnan-Adda and Llovyn Andus + Odral Helvi report -> `HH_RentCollector` 110 finished, 100 gold removed), `hlaalu-rentstart` (Odral Helvi rent and taxes quest start -> `HH_RentCollector` 10), `hlaalu-camonna` covers the Vedam Dren Camonna Tong support turn-in (`HH_WinCamonna` 100 finished + Hlaalu rank 2); `hlaalu-camonnastart` (Vedam Dren Camonna Tong quest start with HH_WinSaryoni 100 -> `HH_WinCamonna` 10), `hlaalu-bero-support` covers the Dram Bero support turn-in (`HH_BeroSupport` 100 finished); `hlaalu-berostart` (Crassius Curio Dram Bero support quest start with HH_DestroyTelUvirith 100 -> `HH_BeroSupport` 10), `hlaalu-papers` covers the Dondos Driler stronghold papers turn-in (`HH_Stronghold` 50); `hlaalu-strongstart` (Dondos Driler stronghold quest start rank 4 -> `HH_Stronghold` 10), `hlaalu-disguise` covers the Neminda orders turn-in to Nileno (`HH_DisguisedArmor` 100 finished + 500 gold); `hlaalu-disgstart` (Nileno Dorvayn Orphan of Arnesia quest start choice 1 -> `HH_DisguisedArmor` 10/11 + Gah-Julan Bonemold Helm), `hlaalu-replacedocs` covers the Odral Helvi erroneous documents turn-in (`HH_ReplaceDocs` 100 finished + 6 scrolls); `hlaalu-replstart` (Odral Helvi erroneous documents quest start with HH_CaptureSpy 100 -> `HH_ReplaceDocs` 10 + Odral's Land Deed), `hlaalu-literacy` covers the Ilmeni Dren literacy campaign completion (`HH_LiteracyCampaign` 100 finished); `hlaalu-literacystart` (Ilmeni Dren people cannot read quest start -> `HH_LiteracyCampaign` 10), `hlaalu-books` covers the Vala Catraso literacy campaign book hand-in (`HH_LiteracyCampaign` 50); `hlaalu-curio` covers the Crassius Curio ebony shipment turn-in (`HH_EbonyDelivery` 110 finished + rings); `hlaalu-bankfraud` covers the Odral Helvi sealed orders turn-in (`HH_BankFraud` 100 finished); `hlaalu-bankfraudstart` (Odral Helvi sealed orders quest start with HH_BankFraud 5 -> `HH_BankFraud` 10 + Treasury Orders), `hlaalu-ashebony` covers the Edryno Arethi Zainab ebony turn-in (`HH_AshlanderEbony` 100 finished + 1000 gold); `hlaalu-ashebonystart` (Edryno Arethi ebony trade quest start with HH_TheExterminator 100 -> `HH_AshlanderEbony` 10), `hlaalu-escort` covers the Edryno Arethi Tarvyn Faren escort turn-in (`HH_EscortMerchant` 100 finished + 500 gold); `hlaalu-escortstart` (Edryno Arethi Tarvyn Faren quest start with HH_BuriedTreasure 100 -> `HH_EscortMerchant` 10), `hlaalu-wakizashi` covers the Edryno Arethi wakizashi hand-in (`HH_SunkenTreasure` 100 finished + 500 gold); `hlaalu-wakistart` (Edryno Arethi Prelude quest start with HH_AshlanderEbony 100 -> `HH_SunkenTreasure` 10), `hlaalu-bank` covers the Edryno Arethi sealed report turn-in (`HH_BankCourier` 100 finished + 50 gold); `hlaalu-bankstart` (Edryno Arethi sealed report quest start -> `HH_BankCourier` 10 + Treasury Report), `hlaalu-ebony-delivery` covers the Odral Helvi shipment turn-in (`HH_EbonyDelivery` 100 finished + 500 gold); `hlaalu-ebdeliverystart` (Odral Helvi shipment of ebony quest start with HH_RentCollector 100 -> `HH_EbonyDelivery` 10 + 5 Raw Ebony), `hlaalu-ebony` covers ebony trade turn-in (`HH_IndEsp4` 100 finished + 1000 gold); `hlaalu-ebonystart` (Nileno Dorvayn ebony trade quest start with HH_Retaliation/IndEsp3 100 -> `HH_IndEsp4` 10), `hlaalu-hides` covers guar hides turn-in (`HH_IndEsp2` 100 finished + 1000 gold); `hlaalu-hidesstart` (Nileno Dorvayn guar hides quest start with HH_EggMine 100 -> `HH_IndEsp2` 10), `hlaalu-bivale` covers the Bivale Teneran report turn-in (`HH_IndEsp3` 100 finished + 500 gold); `hlaalu-bivalestart` (Nileno Dorvayn Bivale Teneran quest start with HH_IndEsp2 100 -> `HH_IndEsp3` 10 + Orders for Bivale Teneran), `hlaalu-omani`/`hlaalu-ules`/`hlaalu-hortator`/`hlaalu-bero`/`hlaalu-yngling` cover the Hlaalu Hortator chain through `B6_HlaaluHort` 50 finished and the Belt of the Hortator; `telvanni-aryon`/`telvanni-baladas`/`telvanni-dratha`/`telvanni-neloth`/`telvanni-therana` cover the Telvanni Hortator councilors via bribe-persuasion steps (`B7_AryonHort` 55, `B7_BaladasHort` 50, `B7_DrathaHort` 60, `B7_NelothHort` 50, `B7_TheranaHort` 50) and `telvanni-hortator` covers the final Robe of the Hortator (`B7_TelvanniHort` 70 finished); `assembly-danso`/`assembly-saryoni`/`assembly-vivec` cover the final Nerevarine/Hortator assembly through Vivec's Wraithguard and plan (`B8_MeetVivec` 5/30/50/55); `dagoth-ur-final-questions` covers the Facility Cavern dialogue through `C3_DestroyDagoth` stage 5; `heart-equip` covers the Heart Chamber Wraithguard/Sunder/Keening equip setup and wraithguard global; `heart-destroy` covers actual Sunder/Keening hits destroying the Heart (`heartdestroyed = 1`); `endgame-destroy` covers the detector/EndGame effect (`destroyblight = -1`, `C3_DestroyDagoth` 20); `azura-ending` covers the Azura spirit ending sequence to `C3_DestroyDagoth` 50 finished; `post-endgame-nibani` covers post-endgame Nibani Maesa dialogue. Do not weaken assertions when adding cases.

### P3-C CI and reproducible release — PARTIAL
- CI builds strict release/profile PSP EBOOTs and the 3DS target; container images are pinned to index digests
  (`pspdev/pspdev@sha256:197b0f4e...`, `devkitpro/devkitarm@sha256:116afba8...`, resolved 2026-12-22) and GitHub
  Actions (`checkout`/`setup-python`/`upload-artifact`/`download-artifact`/`codeql-action`) are pinned by commit SHA.
  Public CI runs
  the asset-free host tests (Python and C++ including `psp_smoke_test.py`, asset manifest, PTX1 pack/import and
  object-budget policy). No game data is used in public CI.
- A `psp-emulator-smoke` job downloads pinned PPSSPP v2.0.1 AppImage (`sha256:410bb04b598ff084a469d9cd77885c1c03f190510e9b6875e6a4d9fecc534a78`),
  runs headlessly with `SDL_VIDEODRIVER=offscreen` (no Xvfb/apt step) and executes the release EBOOT against an empty
  data root (synthetic renderer fixture). Locally verified with the same AppImage under offscreen (`frames/s 48`,
  `PSP asset manifest absent`); the GitHub Actions job itself is **NOT RUN** yet and is not claimed green. A check of the public GitHub API
  (`/repos/Kenzuka/MWPSP/actions/runs`) on 2026-12-22 returned `total_count: 0` despite the `CI`/`CodeQL` workflow
  files and pushed commits: no workflow run has executed on this fork yet, so enabling/authorizing Actions remains a
  maintainer step before any green CI status can be claimed.
