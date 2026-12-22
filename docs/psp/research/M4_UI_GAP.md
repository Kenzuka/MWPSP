# Original GUI audit for PSP — remaining gaps

Reference: original `Morrowind.bsa`/`Data Files/Fonts` from the configured installation, and OpenMW commit
`4fd7f0144a1dd2cf4ebd905b0d9a77db99af9703` (`apps/openmw/mwgui/`, `files/data/mygui/`, `files/data/fonts/`).
See [M4_UI_REFERENCE.md](M4_UI_REFERENCE.md) for layout/source paths. Converted assets are local only.

This file lists what is **still** missing/different after the PSP GUI work; implemented behaviour and evidence are
recorded in [../STATUS.md](../STATUS.md) and git history.

## Converted assets and current use

| Asset group | Converted | Runtime use |
|---|---|---|
| Magic Cards font | 311 glyphs, A8-in-T8 | Menus/messages globally. |
| Century Gothic regular/big, Daedric | 3 A8-in-T8 fonts | Century Gothic on dialogue/journal/book/scroll text; big on dialogue speaker/journal title/credits heading; Daedric on Credits heading (with Gothic Big fallback); all three freed with reading art. |
| Window 9-slice pieces | 39 | Thin/thick borders in message/confirm/options/save/services; HUD bars. |
| Menu buttons | 7 normal + 7 `_over` + `_pressed` | Title/game menu normal/`_over`; book/scroll button `_pressed` states; remaining screens use framed rows. |
| `menu_*`, compass, target, cursors, scroll | 130 textures | HUD bars/crosshair/compass/sneak, map chrome/markers, parchment crops, checkbox dots, title logo, frames, sliders. |
| Item icons | 737 icons in ~12 pages | Inventory/container/barter/equipment/quick slots via 48-slot 32×32 tile cache. |
| Attribute/skill/HUD icons | 39 | HUD health/magicka/fatigue/sneak, stats attributes/skills. |
| Title/logo art | `menu_morrowind` crop/full | Title screen; title/menu video loop not converted. |
| Book/scroll art | 14 PTX1 pieces | Reading screens, buttons, inline pictures (`[[img:...]]`, four-slot cache), scroll parchment crops. |
| Splashes (`Splash/`) | 11 | New/Load/door/travel loading frames. |
| Level-up art | 21 | Class selection/level-up backgrounds. |
| Birthsign constellations | 13 | Birthsign screen. |
| Weather/world VFX/water/caustics | converted in `art/`/`tex/` | Dynamic sky, rain/ash/thunder precipitation, caustics, carried/actor lights used; other weather particles (snow/blizzard) verified with synthetic/conversion art. |
| Bink movies (intro/menu/credits) | not converted | Credits shows framed unavailable notice; title-menu video loop remains unavailable. |

## Remaining differences / follow-ups

- **Inventory**: thick frame, five-tab row, gold/encumbrance header, selected-item stats, 8-column icon grid and equipped
  strip are present; a full equipment paperdoll layout/icon styling remains a possible follow-up.
- **Journal**: thick frame, Century Gothic body/big title, scroll parchment page, filters/search/links and topic index
  work; original book-skin detail and Daedric routing beyond the Credits heading remain.
- **Dialogue**: framed layout, parchment history page, disposition bar, service rows/divider and Gothic fonts work;
  shared dialog metrics remain port styling.
- **Map**: local/world map geometry, discovery/fog, notes, Detect markers, player arrow, compass chrome and zoom gauge
  are present; remaining differences are minor chrome/styling.
- **Book/scroll**: pages, inline pictures, button art (`_pressed`), continuous scroll + scrollbar work.
- **Services** (barter/container/travel/training/repair/spellmaking/enchanting/recharge/persuasion/spell-buying):
  original thick frame, focus bevel, overflow scrollbars and header rules are used; shared row fonts/metrics remain
  port styling.
- **Character creation**: name/race/stats/class/class-create/birthsign/review flow works; year/month/day selector and
  some original styling remain incomplete.
- **Rest/wait, level-up, arrest, death, end**: thick border and level-up button/multiplier art used; shared dialog
  metrics remain port styling.
- **Save/load**: framed dialog, time/level/location rows, scrollbar and screenshot/label details remain port styling
  (save/reload functionality verified by smoke scenario).
- **Options**: four original-style tabs (`Prefs`/`Audio`/`Video`/`Controls`), sliders, checkbox dots, persisted view
  distance/transparency, and persisted action-button rebinding for Use/Attack, Cast/Sneak, Ready, Jump and POV are
  present; movement/menu buttons stay fixed and multi-page original layout remains port styling.
- **Message/confirm boxes**: adaptive 3DS-derived layout with inset HUD_Box detail and scrolling button column used;
  minor metrics remain port styling.
- **Widgets/fonts**: scrollbars, sliders, dots, spinners, `_pressed`, cursors, markers, tooltips and quick-key
  overview implemented; no known blocking gap beyond styling.
- **Movies/credits**: Bink decoder/frame conversion still not implemented (intro/title loop unavailable; Credits
  placeholder framed).

## Remaining priority

1. P0-A full-world loading/streaming and full quest validation (see `../BACKLOG.md` and
   [P0A_STREAMING_PROPOSAL.md](P0A_STREAMING_PROPOSAL.md)).
2. Paperdoll/journal Daedric/dialog-metric/character-creation styling follow-ups if required after hardware review.
3. Bink movie support is a separate decoder/conversion project; do not claim movie support without it.
4. PPSSPP verification for every visual change; hardware L4/L5 when available.
