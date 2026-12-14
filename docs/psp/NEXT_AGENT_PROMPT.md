# MWPSP handoff for the next agent

Copy the prompt below into a new agent thread in this repository.

---

Continue MWPSP, the native PSP port of MW3DS. Read `AGENTS.md`, `docs/psp/STATUS.md`, `docs/psp/ROADMAP.md`, `docs/psp/research/M4_UI_GAP.md`, and the relevant parts of `docs/psp/BUILD.md` before editing. Check `git status --short --branch` and the actual diff. The last work was on `psp/render-texture-correctness`, based on `929d050`. The worktree can contain uncommitted porting changes and maintainer edits. Preserve them. Codex owns the plan, integration and independent verification. Delegate implementation to OpenCode Go with `opencode-go/deepseek-v4.1-flash` as directed by `AGENTS.md`. Keep converted game data, saves and runtime captures local.

The complete original GUI asset set is now converted for PSP and wired at the framework level, but it has **L2 only**: no PPSSPP or hardware run was made for the font/frame/HUD/logo change, by the maintainer's instruction. Converted: four fonts (Magic Cards, Century Gothic regular/big, Daedric), 39 frame pieces, 737 item icons, 39 attribute/skill/HUD icons, 130 menu/HUD textures, all 7 menu buttons with `_over`/`_pressed` files, title logo, book/scroll art, 11 loading splashes, 21 level-up pictures, 35 book pictures, 13 birthsign constellations. Runtime now uses Magic Cards globally in menus, 9-slice frames in message/confirm/Options/save, the original title logo, original `_over` button art, and original HUD bar/crosshair textures. `research/M4_UI_GAP.md` is the authoritative list of what is still missing.

Take the next M4-UI slice from that gap list:

1. **HUD.** Reproduce the original HUD layout adapted to 480×272: energy-bar 9-slice frames (`menu_small_energy_bar_top/bottom/vert`), equipped weapon and selected spell boxes (`HUD_Box` + `menu_icon_*` + item/spell icons + charge bars), sneak box (`icons\k\stealth_sneak`), spell-effect box, compass/minimap box (`compass.dds`, `menu_compass_large`), cell-name display, enemy-health bar and drowning bar. Keep the existing health/magicka/fatigue logic.
2. **Inventory / dialogue / journal / book / map.** Use the original frame/header pieces, tabs, item icons, book/scroll art and Century Gothic where OpenMW uses `Journalbook DefaultFont`; Daedric where the text is daedric. Draw item icons from `ui.icons` and attribute/skill icons from `ui.key_icons`.
3. **Character creation** (race/class/birthsign/review/name), then barter/container/travel/services/rest/level-up/arrest/death/end and the save/options dialogs. Replace the remaining port layouts; do not re-invent structure where OpenMW defines it.
4. **Widgets/chrome.** Use the converted scrollbars, dots/checkboxes, sliders, number inc/dec, dividers, size button, map markers and cursors where the original shows them. Wire the menu-transparency setting to menu backdrops. Use `_pressed` art for button presses.
5. **Movies.** The Bink intro, menu background loop and credits are still not converted; if a lawful decoder/still extractor is available, add them; otherwise keep the explicit unavailability and the original logo picture.

Constraints:

- `MWPSP_BOOT_MENU=1` is the product default; direct-start verification builds use `MWPSP_BOOT_MENU=0`.
- Fresh conversion: `MW3DS_PROFILE=psp MW3DS_OUT=<out> python3 tools/convert/level.py ...`; UI files are under `<out>/ui/`, GUI art under `<out>/art/`, metadata in `game.json`/`game_ui.json`. Never commit converted assets.
- Use a fresh `BUILD` directory for distinct flags. Strict target: `make -f Makefile.psp PSP=1`. PPSSPP diagnostics: `MWPSP_PROFILE=1 MWPSP_AUTOINPUT=1`, `MWPSP_LOG_KB=512` for long runs, and a watcher that closes PPSSPP after `bootstrap clean exit`.
- Preserve the title/game menu structure exactly (original order, bottom-centred title, centred game menu, dimmed unavailable entries, confirmations, Quit-to-title).
- When the maintainer authorizes a run, verify each restyled window, the HUD, font routing, icons, save/load/quit and the title menu in PPSSPP (L3), then physical PSP L4/L5. Until then mark visual verification **NOT RUN**.
- Record exact commands, build identity, memory and per-screen evidence in `STATUS.md`; update `M4_UI_GAP.md` and this prompt.

Acceptance for the next slice: the HUD and at least inventory/dialogue/journal/book/map use the original frames/headers/icons/fonts, no gameplay regression, strict PSP build passes, and the gap list shrinks with evidence.
