# Original GUI audit for PSP — open gaps

Reference: original `Morrowind.bsa`/`Data Files/Fonts` from the configured installation, and OpenMW commit
`4fd7f0144a1dd2cf4ebd905b0d9a77db99af9703` (`apps/openmw/mwgui/`, `files/data/mygui/`, `files/data/fonts/`).
See [M4_UI_REFERENCE.md](M4_UI_REFERENCE.md) for layout/source paths. Converted assets are local only.

## Converted assets and runtime use

| Asset group | Converted | Runtime use |
|---|---|---|
| Magic Cards font | 311 glyphs, A8-in-T8 | Menus/messages globally. |
| Century Gothic regular/big, Daedric | 3 A8-in-T8 fonts | Century Gothic regular on dialogue/journal/book/scroll pages; big/Daedric routing still incomplete. |
| Window 9-slice pieces | 39 | Thin/thick borders in message/confirm/options/save; small energy-bar frame on HUD. |
| Menu buttons | 7 normal + 7 `_over` + `_pressed` | Title/game menu normal/`_over`; `_pressed` still unused. |
| `menu_*`, compass, target, cursors, scroll | 130 textures | HUD bars/crosshair/compass/sneak; title logo; others converted only. |
| Item icons | 737 icons in ~12 pages | Inventory/container/barter/equipment/quick slots via 48-slot 32×32 tile cache. |
| Attribute/skill/HUD icons | 39 | HUD health/magicka/fatigue/sneak, stats screen attributes/skills. |
| Title/logo art | `menu_morrowind` crop/full | Title screen; full art/menu transparency/menu video incomplete. |
| Book/scroll art | 14 PTX1 pieces | Book/scroll reading screens; Take/Close/Prev/Next button art drawn (idle + lit Take). |
| Book pictures (`bookart/`) | 35 | Rendered inline on book/scroll pages (`[[img:...]]`, four-slot cache). |
| Splashes (`Splash/`) | 11 | New/Load/door/travel loading frames. |
| Level-up art | 21 | Class selection/level-up backgrounds. |
| Birthsign constellations | 13 | Birthsign screen. |
| Sneak eye | 1 | HUD sneak box. |
| Weather/world VFX/water/caustics | converted in `art/`/`tex/` | Water/weather/fog partially used; precipitation/dynamic sky/dynamic lights/caustics still open (see BACKLOG). |
| Bink movies (intro/menu/credits) | not converted | Credits show unavailable; movies open in backlog. |

## Still missing in the running GUI

### HUD
Current HUD follows `openmw_hud.layout` at exact pixel sizes (`kHudScale = 1.0`: 65×12 energy bars, 36×36
weapon/spell/sneak boxes, 20 px effect icons, 65×65 minimap, 27 px Crosshair `target`, 230×58 Breath box, 32 px
compass), with smooth 32×32 bilinear interior fog and red Tribunal map-note markers. Hit indicators, hurt vignette
and blind fader are drawn.

Open:
- Four HUD quick-key slots left of the minimap show direction letters and assigned item icons/spell initials.
- No effect hover tooltip (large `menu_compass_large` is now used as the map player arrow).
- Werewolf first-person fur overlay, claw hand icon and wider werewolf FOV are wired from converted Bloodmoon HUD art
  with explicit unavailable-art fallback.
- Outdoor map fog uses per-cell dimming (matches reference: 32×32 fog grid is interior-only). No fog texture outdoors.
- Some HUD labels scale to ~0.78–0.8 Magic Cards to fit long cell/target/weapon names; verify against original text.

### Windows and screens still using port layouts
- **Dialogue**: framed window, page + scrollbar, disposition bar, topic list, Goodbye, Century Gothic history text,
  bright service rows leading the topic list and a services/topics divider exist; parchment page art remains incomplete.
- **Inventory**: functional actions/filters/icons, original thick border frame, five-tab row, right-aligned
  weight/load + gold header, selected-item WT/VAL line and original 8-column icon grid (equipped/magic cell
  backgrounds, selection outline, stack counts; L/R tabs, D-pad grid navigation) exist; equipment-doll layout and icon
  styling remain incomplete.
- **Magic/Stats**: functional lists/selection and original icons exist; original window frames/headers/row layout
  not complete.
- **Map**: local/world map renders geometry, discovery, fog and note markers with the original thick frame and
  original `menu_compass_large` player arrow; converted `menu_map_*` marker icons and scroll/zoom chrome remain
  incomplete.
- **Journal**: entries, filters, search, links, topic index, original thick frame and Century Gothic body text exist;
  original book skin/Daedric routing where appropriate incomplete.
- **Book/scroll**: pages, inline pictures, original Take/Close/Prev/Next button art and `_pressed` button states on
  controller press work; scrolls now scroll continuously line-by-line with a proportional scrollbar.
- **Services** (barter, container, travel, training, repair, spellmaking, enchanting, recharge, persuasion,
  spell-buying): shared transactions and keyboard/D-pad operation exist; all use the original thick frame; barter,
  container, travel, spell shop, repair, alchemy, recharge and journal lists use the original vertical scrollbar art
  when overflowing; headers/row styling remains port layout.
- **Character creation** (name/race/stats/class/class-create/birthsign/review): complete flow works; year/month/day
  selector and name-date original styling still incomplete where present; birthsign art/attribute-skill icons used.
- **Rest/wait, level-up, arrest, death, end**: functional shared rules; all use the original thick frame (arrest copy
  fits without false button-badge substitution); level-up attribute rows/OK use original `menu_button_frame` art and
  `x` multiplier markers; shared dialog metrics remain incomplete.
- **Save/load**: save/load works; original save-dialog frame, save time/level/location rows, scrollbar and screenshot
  preview (if reference uses one) incomplete (P0-F).
- **Options**: current controls/display/audio/gameplay pages persist and numeric rows draw sliders while boolean rows
  draw checkboxes; original multi-page layout/key rebinding/menu transparency remain incomplete.
- **Message/confirm boxes**: adaptive 3DS-derived layout now renders left-aligned word-wrapped text, bottom stacked
  buttons when text fits or a right-column button stack with proportional scrollbar when it does not; button strips use
  the original `menu_button_frame`; confirm dialogs use the thick frame. Remaining differences are minor `HUD_Box`
  fill styling.
- **Widgets/fonts**: scrollbars, checkboxes/dots, sliders, number spinners, divider, size button, `_pressed` state,
  cursors, map markers, Century Gothic big/Daedric routing, tooltips/quick-keys menu incomplete.
- **Movies/credits**: decoder/frame conversion not implemented; title/menu video loop and credits unavailable.

## Priority to reach GUI completion

1. Inventory, dialogue, journal/book, map windows: original frames, headers, tabs, icons, book/scroll art, Century
   Gothic/Daedric routing.
2. Services/travel/rest/level-up/arrest/death/end and save/options windows with original chrome/widgets.
3. Character creation remaining widgets/year-month-day styling, tooltips/quick-keys menu.
4. Menu video/credits decoding, `_pressed` states, menu transparency, title framing.
5. PPSSPP visual verification for each screen, then hardware L4/L5 when available.
