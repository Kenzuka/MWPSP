# Original GUI audit for PSP (2026-12-13)

Reference: original `Morrowind.bsa`/`Data Files/Fonts` from the configured installation, and OpenMW `4fd7f0144a1dd2cf4ebd905b0d9a77db99af9703` (`apps/openmw/mwgui/`, `files/data/mygui/`, `files/data/fonts/`). Converted assets stay local under `out/region9`; none are committed.

## Converted now

| Asset group | Count / result | Runtime use |
|---|---|---|
| Magic Cards font (`Fonts`) | 311 glyphs, 256×256 A8-in-T8, 66,580 B | Yes: `uiText` while a menu/message is open |
| Century Gothic regular / big, Daedric fonts | 3 fonts, A8-in-T8 (`ui/font_gothic.ptx`, `font_gothic_big.ptx`, `font_daedric.ptx`) | Century Gothic regular on the book/scroll pages; big and Daedric still converted only |
| Window 9-slice pieces | 39 pieces (`menu_thin_border`, `menu_thick_border`, `menu_button_frame`, `menu_head_block`, singles) | `menu_thin_border`/`menu_thick_border` in message/confirm/options/save; `menu_small_energy_bar_*` on HUD bars; other pieces not used |
| Menu buttons | 7 normal + 7 `_over` (the `_pressed` files are in `ui.textures`) | Normal art at title/game menu; `_over` on focus; `_pressed` not used |
| All `textures\menu_*` | 125 files + `compass`, `target`, `cursor_drop*`, `scroll` = 130 PTX1 files | `target`, `menu_bar_red/blue/green`, the bar frames and `compass` in HUD; `menu_morrowind` as title logo; the rest converted only |
| Item icons | 737 icons, 10-12 pages, 1,543 objects indexed | Inventory, container and barter rows draw them; dialogue rewards and character creation still need their widgets |
| `icons\k` attribute/skill/HUD icons | 39 PTX1 files | Yes: HUD health/magicka/fatigue/sneak/hand icons, all 8 attribute and 27 skill icons on the stats screen |
| Title menu art (`textures\menu_morrowind.dds`) | cropped 400×240 PTX1, drawn 480×272 | Yes, title background/logo |
| Book/scroll art (`tx_menubook`, `scroll.dds`, take/close/next/prev buttons) | 14 PTX1 files | Yes: the open-book and rolled-scroll reading screens; the button pictures are still unused |
| Book pictures (`bookart\`) | 35 PTX1 files | **No** |
| Loading splashes (`Splash\*.tga`) | 11 PTX1 files | Yes: queued New/Load/save-reload and door/travel frames (`finishTravel` deferred to the main loop) |
| Level-up art (`textures\levelup\`) | 21 PTX1 files | Yes: the class-list picture and the level-up screen's dimmed background |
| Birthsign constellations | 13 PTX1 files | Yes: the birthsign screen's constellation panel |
| HUD sneak eye | 1 PTX1 file | Yes: the HUD sneak box |
| Enchanted-item caustics | converted with art | **No** (world visual, not GUI) |
| `[Font Color]` colours | 18 entries | Yes, theme colours |

Not converted: Bink movies (intro, menu background loop, credits). They need a Bink decoder or a still-frame extractor. Weather/water art is world VFX, not GUI; PSP water frames are converted separately.

## Still missing in the running GUI

### Title and general chrome
- Title background is the original logo picture, but not the original menu **video** loop; the logo is stretched to 480×272 rather than the video's own framing.
- Credits still shows “movie not converted”.
- `menu_morrowind` full art is available; only the cropped 400×240 version is used.
- Menu transparency (`Morrowind.ini` / Options) is not wired to menu backdrops.
- The original `_pressed` button state is not shown (focus `_over` is).
- Scrollbars, checkboxes/dots, sliders, number inc/dec, divider, size button, map markers and cursors are converted but not used; the PSP uses D-pad focus lists without visible scroll chrome.

### In-game HUD
- Health/magicka/fatigue bars use the original `menu_bar_red/blue/green` textures and the original `menu_small_energy_bar_top/bottom/vert` 9-slice frame, in OpenMW's exact 65×12 composition scaled to 88×16 at x=16 (y=200/220.5/241).
- Crosshair uses the original `target.dds`; falling back to the old cross only if missing.
- The HUD follows `openmw_hud.layout` at the layout's own pixel sizes (design 300×200, bottom-anchored, `kHudScale = 1.0` in `drawPspHud`): three 65×12 energy bars; 36×36 weapon/spell boxes with 36×6 status bars; 36×36 sneak box; 20 px active-effect icons left of the minimap; a 65×65 minimap with the local map, saved 32×32 fog-of-war, door/note markers and a 32 px rotating `compass`; the right-aligned cell name; the enemy health bar above the player's; the centred 230×58 Breath dialogue; the target name below the crosshair; and `target.dds` (27 px) as the crosshair. Raise `kHudScale` to enlarge the HUD proportionally if ever needed.
- The HUD text is drawn at 0.78–0.8 of the Magic Cards size, so the long cell name, transient weapon/spell name and target name fit their areas. The cell name shows the local part of a "Region, Cell" name and moves below the Breath panel while it shows.
- Evidence: `/tmp/mwpsp-hud-65.png` (normal play, current sizes), `/tmp/mwpsp-fog-hud.png` (fog + note marker), `/tmp/mwpsp-hud-normal.png` (previous 88 px HUD), and the logs `hud: minimap 65x65 local map draws 119`, `hud: weapon charge`, `hud: spell ... cost`, `hud: target`, `hud: breath`, `hud: cell`. The `--expect-minimap` audit flag covers the minimap.
- The minimap's interior fog is now one bilinear-sampled 32×32 RGBA4444 texture (`hud: fog 32x32 bilinear`), so the old 32×32 stair-step rectangles are gone; the map screen uses the same texture (`map: fog 32x32 bilinear`).
- Tribunal custom map notes are drawn as the original red square markers on the HUD minimap, the local interior/exterior map and the world map (`hud: note markers N` / `map: note markers N`); see the STATUS handoff. No interaction/tooltip yet.
- Hit indicators (the “Hit Numbers” option), the hurt red edge vignette and the blind black fader are drawn now (`hud: hit indicators`, `hud: hurt flash`; `Session::blindView` moved to shared `mwbase/session.cpp`). Evidence `/tmp/mwpsp-hud-fx.png`.
- Remaining: the effect icons have no hover tooltip; the compass rose is the 32×32 HUD texture (the large `menu_compass_large` remains unused); no werewolf overlay/claw (Bloodmoon art not converted for PSP); outdoor fog of war still uses the per-cell dimming, not a fog texture.

### Windows (all still use the port's layouts, even where the original font is used)
- **Dialogue**: no `MW_Dialog` thick frame/list chrome, no topic list styling, no disposition/portrait-equivalent layout.
- **Inventory**: no original tabs/icon grid/item icons, no equipment-slot icons, no weight/gold layout.
- **Magic**: no spell icon rows, no original spell window/effect list.
- **Stats**: no original attribute/skill icons or header block.
- **Map**: no original map window frame, compass, map markers (`menu_map_*`) or zoom/scroll chrome.
- **Journal**: uses Magic Cards, but the original journal/book font (Century Gothic) and journal background/book skin are not used.
- **Book/scroll**: text only; the converted book/scroll art and page buttons are not drawn.
- **Barter/container/travel/services/training/repair/enchant/spellmaking/alchemy/recharge**: custom lists, no original frames/headers/icons, no scrollbars.
- **Character creation** (race/class/birthsign/review/name): custom panels; birthsign art and attribute/skill icons converted but unused.
- **Rest/wait/level-up**, **arrest**, **death**, **end**: custom panels, not the original dialog/message layout; level-up art unused.
- **Save/load**: custom list; no original save-dialog layout, screenshot, scrollbar or New Save row styling.
- **Options**: custom three-tab list; the original multi-page Options window, checkboxes/sliders/dropdowns and menu-transparency setting are not reproduced.
- **Loading screen**: custom/none; converted splash art unused.
- **Message boxes**: now use `menu_thin_border` + Magic Cards, but the original `HUD_Box` black fill, wrapping metrics and button row are only approximated.
- **Confirmation**: thick frame + Magic Cards, but not the exact original dialog dimensions/wording.

### Fonts
- Magic Cards is used globally in menus; Century Gothic regular/big (journal/book) and Daedric (daedric inscriptions) are converted but not selectable by screen.
- Journal/book font routing is not implemented.

### Item icons
- Converted and now drawn in the inventory, container and barter lists, the HUD weapon/spell/effect slots, from the original icon pages (on-demand three-page cache kept during play). Dialogue rewards and character creation still need their icon widgets.

## Priority to reach 100%

1. HUD: exact original energy-bar layout and minimap; the compact weapon/spell/sneak/effect, bar icons, scrolling compass tape, cell name, charge bars, target health and breath bars now exist.
2. Inventory + dialogue + journal/book + map windows: original frames, headers, tabs, icons, book/scroll art, Century Gothic where the original uses it.
3. Character creation/birthsign/review with birthsign art and `icons\k`.
4. Barter/container/travel/services/rest/level-up/arrest/death/end and save/options dialogs.
5. Menu video/credits (decoder), `_pressed` states, scrollbar/slider/checkbox widgets, menu transparency.
6. Visual verification in PPSSPP, then physical PSP.

The font/frame/HUD/logo changes have **L2 only**; no emulator or hardware run was made for them.

## In-game rendering audit (2026-12-13, L3 clean)

The static GUI audit and the in-game render audit are separate. The in-game audit used PPSSPP screenshots, boot logs and a converted 128-texel package.

**Closed in this pass.**

- **Pale/untextured walls and roofs.** The town cell's 5,895 KB texture set did not fit the old 256-texel/3,584 KB budget: 76 textures were deferred and drawn in vertex colours, which produced pale walls and white/green triangular roof patches. The PSP conversion default is now 128 texels, the per-cell cap 4,096 KB and the streaming reserve 64 KB. The audit cell loads with 0 missing and only far (>400 units) deferrals; the roofs, walls and ground are textured.
- **Large polygons over the town.** The coarse exterior fallback no longer draws terrain for loaded cells or inside the 3×3 streamed area, and neighbour simplified statics are kept out of that area. The detailed cell no longer competes in depth with a coarse duplicate.
- **Missing 3D elements.** The cell reports 336 batches, 85,438 triangles, 2 doors, 3 sky batches and 13 actors. The interior reports its NPC, furniture, candles, tapestries and HUD. The first-person viewmodel is intentionally hidden by the chargen save's sheathed weapon; its 12 meshes and dagger load.

**Remaining, documented rather than claimed fixed.**

- Terrain shadows baked into the LAND vertex colours are very dark and hard-edged in places. This is inherited MW3DS/Morrowind shading, not a missing texture or a hole; it needs a lighting/bake change to soften.
- Textures beyond 400 units can stay deferred and stream in when the player approaches. The 28 deferred in Seyda Neen are all outside that radius.
- The title screen's full logo put the menu over its bright centre; a dark strip behind the menu column now keeps New/Load/Options/Credits/Exit legible (captured in `/tmp/mwpsp-title-final.png`). The strip covers part of the logo by design.
- L4/L5 remain pending: no physical PSP-2000/3000 rendering, GE/VRAM or Memory Stick measurement.

**Check.** `tools/test/psp_render_audit.py` verifies every cell texture and batch index, all UI atlases/fonts/icons, the runtime logs and the screenshots. The final run was `RENDER AUDIT: NO ISSUES FOUND`; evidence is local under `/tmp/mwpsp-psp128`, `/tmp/mwpsp-town-final/`, `/tmp/mwpsp-office-128/` and the `mwpsp-town-final*.png` / `mwpsp-office-128*.png` captures.


## In-game render follow-up (2026-12-14, windowed L3)

- **Shader light parity.** The 3DS side-light and night-lamp terms and the hour's land tint are now baked by `pspRenderCellBatches`/`makeVertex`; the static cache rebuilds when the sun changes. West-facing town facets are unchanged in A/B (they point away from the side sun); the hard facets are the inherited baked face shading, not a PSP path bug.
- **Terrain wedges.** Ray-hit sampling shows the dark triangles are the converted `tx_bc_moss` base texture (wedge texel `(24,52,49)`, bright patch `(49,80,82)`), not a PSP shadow/depth error. The hard edges are the inherited per-chunk texture-layer approximation; softening them needs a converter change.
- **Viewmodel.** The chargen save sheathed the weapon; a verification force-play file sets menus/weapon and the renderer logs 15 mesh draws. The PSP now clears the world depth before the first-person pass and uses a 75° first-person projection; `/tmp/mwpsp-vm-window.png` shows the arm and iron dagger.
- **Inventory and button icons.** `/tmp/mwpsp-inv-evidence.png` shows item icons on the Iron Dagger, Common Pants, Common Shirt and Common Shoes rows, and PSP badges for X/O/square/triangle/L/R/d-pad in place of the button words.
- **Audit.** `tools/test/psp_render_audit.py` gained `--expect-inventory`, `--expect-viewmodel`, `--expect-animation`, `--expect-icons` and `--allow-legacy-texture-cap`; the final run is `RENDER AUDIT: NO ISSUES FOUND`.
- HUD: compact weapon/spell boxes, active-effect row, sneak icon, bar icons, scrolling compass tape, cell name, weapon/spell charge bars, aimed-target health and breath bar are in `drawPspHud`; the verification capture/log exercises all of them (`/tmp/mwpsp-hud16.png`, `hud: weapon charge`, `hud: spell ... cost`, `hud: compass tape`, `hud: target`, `hud: breath`, `hud: cell`).
- Title: each menu button has a translucent plate; the logo stays visible and New is legible (`/tmp/mwpsp-title-final5.png`). New still overlaps the logo's title line, on its plate.
- Remaining: the inventory header font's baked shadow; the terrain layer edges; far texture deferral; physical L4/L5.

## UI fitting and original art follow-up (2026-12-14, windowed L3)

- **HUD text fits its areas.** `pspThemeTextScaled`/`uiTextScaled` render the Magic Cards font at 0.78–0.8 for the HUD's cell name, transient weapon/spell name and target name. The cell name is right-aligned at x=456 and shows the local part of a "Region, Cell" name; it moves below the Breath dialogue while that panel is up, so it is neither covered by the panel nor over the crosshair. Evidence: `/tmp/mwpsp-hud18.png`.
- **Audio.** Music playback now works: the reader thread cannot open paths (PSP `NOCWD`), so the game thread opens tracks and hands over the descriptor; logs `audio: music … Hz`. See STATUS.
- **HUD composition.** Stacked 88×16 bars at x=16; weapon/spell boxes at 110/165 with status bars; sneak box at 219; effect icons left of the minimap; an 88×88 minimap at (376,169) with the local map, saved interior fog and hollow-square door markers; the rotating `compass` at its bottom-left; the enemy health bar above the player's; the centred Breath dialogue; and `target.dds` as the crosshair. The minimap's GU viewport bug (the world went black because the 2048-centred viewport/offset were not restored) is fixed in `pspRenderLocalMapRect`.
- **Stats icons.** The stats screen draws the original `icons\k` attribute pictures (8) and skill pictures (27) beside the rows; they load on demand and are freed with the HUD textures. Evidence: `/tmp/mwpsp-stats5.png` and `stats: attribute and skill icons from icons/k`.
- **Birthsign art.** The birthsign screen draws the selected constellation from `art/birthsign`, word-wraps its description and lists the sign's gift names. The list, art and hint badges are inside one 432-wide window. Evidence: `/tmp/mwpsp-birth5.png` and `chargen: birthsign art Fay 256x128`.
- **Class art.** The class list draws the class's `textures/levelup` picture and its description in the same two-column window. Evidence: `/tmp/mwpsp-class2.png` and `chargen: class art warrior 256x128`.
- **Magic icons.** The magic screen draws the first-effect icon of each spell and the item icon of each enchanted item, and its panel is tall enough for the bottom hint row. Evidence: `/tmp/mwpsp-magic2.png`.
- **D-pad badges.** `LEFT`/`RIGHT`/`UP`/`DOWN` hint tokens now draw arrow triangles inside the badge instead of blank grey squares; the inventory filter reads `FILTER: All ◄ / ►`. The inventory footer stays inside the panel. The magic and options panels were made tall enough for their bottom hint rows. Evidence: `/tmp/mwpsp-inv4.png`, `/tmp/mwpsp-magic2.png`, `/tmp/mwpsp-options1.png`.
- **Verification.** `host0:/mwpsp-force-screen.txt` (AUTOINPUT only) opens `stats`, `birth`, `class list`, `magic`, `map`, `journal`, `inventory` or `options` for capture; it is excluded from release builds. The audit gained `--expect-minimap` and `--expect-chargen`. Final combined run: **RENDER AUDIT: NO ISSUES FOUND**.
- **Open.** Original dialogue/journal/inventory/service chrome; the big Century Gothic and Daedric font routing; terrain texture-layer edges; far texture deferral; physical PSP L4/L5.

## Smooth fog and Tribunal map notes (2026-12-14, windowed L3)

- **Interior fog.** The HUD minimap and map screen draw the saved 32×32 `World::mapFog` grid as one 32×32 RGBA4444 texture sampled with `GU_LINEAR` (2 KiB static buffer, rebuilt only when the grid changes), replacing the per-square rectangles whose 32×32 stair steps were visible. Logs `hud: fog 32x32 bilinear` and `map: fog 32x32 bilinear`.
- **Map notes.** `World::mapNotes` draw as the original small red square markers (dark rim + red fill): current-cell notes on the HUD minimap and local interior map, empty-cell notes on the local exterior/world map and (within the 1024-unit minimap extent) the HUD. Logs `hud: note markers N` / `map: note markers N`. The verification-only `host0:/mwpsp-force-mapnote.txt` (AUTOINPUT builds) adds one note at the settled player position and logs `map: note marker "…" at …`.
- **Map first open.** The map view was uninitialised until Square was pressed; it now centres on the interior bounds (or the player outdoors) on first open.
- **Evidence.** `/tmp/mwpsp-fog-hud.png`, `/tmp/mwpsp-fog-map.png`, `/tmp/mwpsp-markers-ext-hud.png`, `/tmp/mwpsp-markers-ext-map.png`; `--expect-fog --expect-markers`; final strict run **RENDER AUDIT: NO ISSUES FOUND**. Outdoor scope: no interior fog texture outdoors (per-cell dimming stays), and the outdoor logs carry a pre-existing zlib `Z_MEM_ERROR` on a streamed neighbour cell (reproduced with no note hook).

## Reading screen, level-up and class editor (2026-12-14, windowed L3)

- **Reading screen.** `drawPspBook` now draws the converted open-book art (`art/book/book.ptx`, 256×174 picture in a 256×256 indexed8 PTX) for books and the rolled-parchment art (`scroll.ptx`, 256×186) for scrolls. Book text is paginated 32 chars × 18 lines per page and shown two pages per spread; scroll text is 40 × 15 lines on the parchment. Page turns use Left/Right or L/R; Cross takes a world book; Circle closes. The bottom strip holds the page number and the turn/take/close hints.
- **Century Gothic.** The book/scroll page text uses the original Century Gothic regular font (`ui/font_gothic.ptx`) loaded on demand; the title, HUD and menus stay on Magic Cards. `ui.fonts` is now parsed into `UiThemeDef::fonts`, and `pspThemeTextFont` renders any font atlas with its own glyph map.
- **Memory.** The reading pictures were 512×256 RGB565 (256 KB each, too large beside the office's resident textures). The PSP art conversion now resizes them to 256 wide and encodes them as indexed8 (66 KB each); the font is another 66 KB. The book run logs `book: art book 256x174 (ptx 256x256)` and `book: font gothic 256x256` and completes in PPSSPP.
- **Level-up.** The attribute picker draws the class's `textures/levelup` picture dimmed behind it; the attributes are scaled to 0.68 in two columns, and the title/hints are literal (no button-token substitution in the title).
- **Class editor.** `drawPspClassCreate` shows the original `icons\k` attribute icon on the favoured-attribute fields and the matching skill icon on all 10 major/minor fields and on every picker row. Fields and choices are scaled so the columns no longer collide.
- **2D screen state.** The level-up screen initially drew only stray triangles over the world: the 2D pass inherited a sub-viewport/scissor from the HUD minimap. `pspBegin2d()` now restores the full scissor, 2048-centred viewport and init offset before every full-screen screen; the level-up, stats, book, options and HUD captures use it.
- **Verification.** `host0:/mwpsp-force-screen.txt` now also opens `book`, `scroll`, `levelup`, `class create` and `options`. `tools/test/psp_render_audit.py` gained `--expect-book`. Evidence: `/tmp/mwpsp-book5.png`, `/tmp/mwpsp-scroll3.png`, `/tmp/mwpsp-levelup8.png`, `/tmp/mwpsp-classcreate1.png`, `/tmp/mwpsp-options4.png`; final audit **RENDER AUDIT: NO ISSUES FOUND**.

## Loading splash (2026-12-14, windowed L3)

- **Path.** Title New/Load, game-menu Load/New and death/save reloads queue a `PspPendingLoad`. The update no longer performs the load itself. The main loop checks `pspCellRuntimeLoadingPending()` after update, draws `pspCellRuntimeDrawLoadingSplash()` into the regular frame (freeing the title/menu/HUD/class/reading art first), swaps it in, and then calls `pspCellRuntimeBeginLoad()`. The synchronous `pspStartGame`/`restartSessionFromSave` runs while the splash is displayed; the texture is freed before the cell read.
- **Art.** The 11 original loading pictures are tried by name (`splash_bonelord`, `splash_clannfear`, ...); a new conversion is 256-wide indexed8 in a 256×256 page (66 KB) instead of 512×256 RGB565 (256 KB). Old packages still load their 512×256 picture and draw the 400×240 crop.
- **Evidence.** `/tmp/mwpsp-splash1.png` shows the Bone Lord splash during a New Game load; `/tmp/mwpsp-splash-after.png` shows the same run after the office loaded. Logs: `menu: title action 1`, `loading: splash splash_bonelord 256x256`, `menu: started seyda_neen__census_and_excise_office`. Audit: `--expect-splash`, final **RENDER AUDIT: NO ISSUES FOUND**.
- **Limit.** Door transitions load inside `Session::update`, so they do not pass through the queue and show no splash yet.

## Door-transition splash (2026-12-14, windowed L3)

- **Path.** `useDoor`/travel already set `travelCell`; the PSP update now queues `PSP_LOAD_TRAVEL` instead of calling `finishTravel()` in the same update. The main loop draws the splash and calls `pspCellRuntimeBeginLoad()`, which runs `finishTravel()` while the picture is displayed.
- **Evidence (default 128 package).** `/tmp/mwpsp-psp128` was regenerated with `--towns 'Seyda Neen' --interiors office --margin 0 --max-tex 128` (57 cells, 523 MiB). `chargen door exit` logged `door: chargen door exit -> Seyda Neen`, `loading: splash splash_bonelord 256x256`, and `travel: Seyda Neen in 5355 ms`; the exterior reported `texture budget 3712 KB of 4096 KB` with **no near-texture deferrals**. Screens: `/tmp/mwpsp-door128-splash.png`, `/tmp/mwpsp-door128-after.png`.
- **Legacy 256.** The older 256-texel package still defers 19–20 near textures on this transition; `--allow-legacy-near-deferral` exists for that package only. The final strict audit uses the 128 package without any legacy allowances.
- **Audit.** `--expect-door` requires the office→Seyda Neen door and completed travel; final combined run **RENDER AUDIT: NO ISSUES FOUND**.
