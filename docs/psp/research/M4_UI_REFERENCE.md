# M4-UI reference: original main and in-game menus

Local reference checkout: OpenMW `4fd7f0144a1dd2cf4ebd905b0d9a77db99af9703` at `/tmp/openmw-ref` (not vendored).

## Source evidence

- `apps/openmw/mwgui/mainmenu.cpp` — one menu widget used both at the title screen and in game.
  - Main menu (`State_NoGame`): `newgame`, `loadgame` when saves exist, `options`, `credits`, `exitgame`; version text bottom-right; buttons bottom-aligned with 24 px padding.
  - In game (`State_Running`): `return`, `newgame`, `savegame` when saving is allowed, `loadgame` when saves exist, `options`, `exitgame`; buttons centered vertically.
  - New Game and Exit ask for confirmation while a game is running.
- `files/data/mygui/openmw_mainmenu.layout` — full-screen `MainMenu` layer; version text bottom-right.
- `files/data/mygui/openmw_button.skin.xml` — `MW_Button` is a 9-slice frame from `menu_button_frame_*` with a 24 px text row; menu buttons themselves are `textures/menu_<id>.dds` (128×64, 16 px transparent trim top/bottom).
- `files/data/mygui/openmw_messagebox.layout` — `HUD_Box` panel, `MW_TextEditClient` text, centered, bottom padding 48.
- `files/data/mygui/openmw_interactive_messagebox.layout` / `..._notransp.layout` — modal button layout.

## Local game data (not committed)

The user's own Morrowind installation has the original button images in `Morrowind.bsa`:

| File | Visible label |
|---|---|
| `textures/menu_newgame.dds` | New |
| `textures/menu_loadgame.dds` | Load |
| `textures/menu_options.dds` | Options |
| `textures/menu_credits.dds` | Credits |
| `textures/menu_exitgame.dds` | Exit |
| `textures/menu_return.dds` | Return |
| `textures/menu_savegame.dds` | Save |

Each is 128×64 RGBA, with the label in the original gold serif face on the brown parchment button. The `_over` and `_pressed` variants exist and are used for focus/press.

The original PC manual's menu page confirms the labels and order: main menu NEW, LOAD, OPTIONS, CREDITS, EXIT; in game QUIT (returns to the start screen), RETURN and SAVE are added. OpenMW's order is used above because it is the executable reference.

## PSP implementation decisions for this slice

- Title screen: original buttons bottom-centred (24 px at 640×480 scaled to the 480×272 screen), version line bottom-right; no menu video yet (PSP movie path is unavailable), so a dark background is used and tracked as a limitation.
- In game: original six entries, vertically centred over the paused scene; Save hidden until character generation is done; Load hidden when no saves exist (OpenMW's visibility rules), otherwise shown disabled.
- The original button art is converted from the user's installation to a PTX1 atlas at runtime package build time. No original art is committed.
- The original Magic Cards font and 9-slice window atlas are already extracted by `tools/convert/uiassets.py` for 3DS; wiring them into the PSP menu text and message boxes is the next M4-UI slice.

## Implemented 2026-12-13 (L3)

`MWPSP_BOOT_MENU=1` boots to the title menu; `0` keeps direct start-cell verification builds. The converter emits a 256×256 PTX1 RGBA4444 atlas at `ui/menu.ptx` from the seven normal button images (131,092 bytes), and `UiThemeDef`/`gameLoadUiTheme` carry `ui.menu`. Title: New, Load, Options, Credits, Exit; in game: Return, New, Save, Load, Options, Quit. Save and Load are dimmed when unavailable (the original always shows the slots). The title is bottom-centred, the game menu is centred, New/Quit confirm, and Quit returns to the title. The original 16 px bottom padding is trimmed (96×36 at the PSP's 0.75 scale); focus is a gold outline because only the normal art is packed. Screenshots at `/tmp/mwpsp-menu5.png` and `/tmp/mwpsp-game-menu2.png`; logs in `/tmp/mwpsp-ui-menu/`. Title Load from a save, the in-game Save/Load/Quit flow and direct start with `MWPSP_BOOT_MENU=0` were verified. Remaining: background video/credits, `_over` art, original font/frames, message boxes and other windows.

## Full theme conversion 2026-12-13 (L2 only)

The PSP converter now emits the complete original theme: `ui/font.ptx` (Magic Cards, 256×256, 311 glyphs, A8-in-T8, 66,580 bytes), `ui/atlas.ptx` (39 frame pieces, RGBA4444, 131,092 bytes), `ui/icons_*.ptx` (737 icons in 12 pages), `ui/menu.ptx` (7 buttons) and 18 `[Font Color]` colours. The local package carries the full `ui` section in `game.json` and `game_ui.json`; 1,543 objects have icon indices and the six school icons are set.

`pspThemeText` draws UTF-8 Magic Cards text from the glyph metrics; `uiText` uses it whenever the theme is open. `pspFrame` draws the original `menu_thin_border` / `menu_thick_border` 9-slices. `pspUiThemeTick` keeps the font/atlas only while a menu or message is up. Message boxes, confirmations, Options and the save/load list use the frame+font; the title text uses Magic Cards. Other screens use the original font but still need their per-window frame/header/icon layouts. No PPSSPP run was made for this change; L2 only, visual verification NOT RUN.




## Audit follow-up 2026-12-13

`M4_UI_GAP.md` lists the remaining GUI differences. The conversion now includes the Century Gothic regular/big and Daedric fonts, every `textures\menu_*` file, `compass`, `target`, cursors, scroll, all `icons\k` attribute/skill/HUD icons, the title logo, book/scroll art, loading splashes, level-up art and birthsign constellations. Runtime additions: original title logo background, `_over` button focus art, original HUD health/magicka/fatigue bar textures and `target.dds` crosshair. Still not used: item/skill icons in windows, book/loading/level-up/birthsign art, scrollbars/checkboxes/sliders, HUD weapon/spell/sneak/effect/minimap boxes, Century Gothic/Daedric routing, menu video/credits. L2 only; no emulator run.
