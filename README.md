# MWPSP — Morrowind on the PSP

MWPSP is an unofficial, native **Sony PlayStation Portable** port of
[MW3DS](https://github.com/3ds-conspiracy/mw3ds), a from-scratch engine for *The Elder Scrolls III: Morrowind*. It runs
the base game on a real **PSP-2000 / PSP-3000** and in [PPSSPP](https://www.ppsspp.org/), using your own legally
obtained copy of Morrowind.

> [!IMPORTANT]
> **For testing and research only. You need your own copy of Morrowind.**
> This repository contains no Morrowind content. The converter reads your installation on your machine; the converted
> data and any build made from it contain copyrighted material. Keep them to yourself: never commit, upload or share
> them, and do not attach them to issues. MWPSP is an unofficial fan project, not affiliated with or endorsed by
> Bethesda Softworks or ZeniMax Media.

## Status

The opening is playable on PPSSPP (L2 build, L3 runtime): the title and game menus, character creation, the census
office and Seyda Neen, HUD and minimap, dialogue, inventory, journal, map, books, services, saves/loads and audio all
run. Physical PSP validation (L4/L5: real GE/VRAM/Memory Stick timing, suspend/resume, a 30-minute soak) is **not
done** because no PSP hardware was available in the test environment.

- Measured state, evidence and known limitations: [`docs/psp/STATUS.md`](docs/psp/STATUS.md)
- Prioritised work list: [`docs/psp/BACKLOG.md`](docs/psp/BACKLOG.md)
- Exact build/verification commands: [`docs/psp/BUILD.md`](docs/psp/BUILD.md)
- How to contribute, report bugs or send PSP hardware results: [`CONTRIBUTING.md`](CONTRIBUTING.md)
- Credits, upstream provenance and third-party licences: [`CREDITS.md`](CREDITS.md)
- Project rules for contributors and agents: [`AGENTS.md`](AGENTS.md)

## What you need

- Windows, Linux or macOS with **Python 3.10+**.
- **PSPDEV / PSPSDK** with `psp-config` in `PATH` (<https://github.com/pspdev/pspdev>). The Docker image works too; see
  [`docs/psp/BUILD.md`](docs/psp/BUILD.md) for the verified toolchain versions.
- **Morrowind** (base game). Tribunal/Bloodmoon can be converted with `--tribunal` / `--bloodmoon`, but the base game
  is what the port is validated against.
- Optional: **PPSSPP** 1.20+ to run without hardware; a **PSP-2000/3000 on custom firmware 6.60** for real testing.

## Quick start

### 1. Get the code

```sh
git clone https://github.com/Kenzuka/MWPSP.git
cd MWPSP
```

### 2. Point the converter at your game

```sh
cp .env.example .env
```

Set `MW3DS_MORROWIND_DIR` in `.env` to the folder holding `Morrowind.ini` and `Data Files`. `.env` is git-ignored.
Install the host Python requirements:

```sh
python3 -m pip install -r requirements.txt
```

### 3. Convert the game data (PSP profile)

The PSP profile writes MWC1 cells and PTX1 textures and defaults to a 128-texel texture edge, which is what fits in
the PSP's memory beside a cell's geometry and actors. Converted data is written outside the repository or to an
ignored folder (`out/`), never committed.

A quick package for testing (Seyda Neen and the Census and Excise Office, 57 cells including the chargen ship):

```sh
MW3DS_PROFILE=psp MW3DS_OUT=out/psp-test \
  python3 tools/convert/level.py --towns 'Seyda Neen' --interiors office --margin 0 --max-tex 128
```

A larger level area (the default level: Seyda Neen and Balmora and the land between them):

```sh
MW3DS_PROFILE=psp MW3DS_OUT=out/psp-data python3 tools/convert/level.py
```

The default level contains 167 cells (63 interiors including the Census and Excise Office, the Balmora houses and
Arkngthand, plus the land corridor to Balmora), 3,545 objects, 274 NPCs/creatures and all 632 scripts / 581 dialogue
topics (7,544 responses) / 307 journal entries; it covers the opening and the first main-quest orders. The full
island (`--world`, 2,538 cells, 11,927 objects) is much larger than the current PSP heap can hold and is not a
working-profile target yet. The converter always includes the character-creation ship and the census office. Use
`--max-tex 128` (the default);
raising it costs memory and the cell's textures may then be deferred. PSP world textures are written as 8-bit paletted
PTX1 (the GE's T8 + CLUT), half the bytes of the 16-bit formats, so a town cell's full texture set fits; a package
converted before that change can be re-encoded in place with `python3 tools/convert/palettize.py <data folder>`. The
3DS profile is unchanged: without `MW3DS_PROFILE=psp` the same converter writes the inherited 3DS data.

### 4. Build the EBOOT

```sh
make -f Makefile.psp PSP=1
```

Outputs:

| File | What it is |
|---|---|
| `build/psp/EBOOT.PBP` | the PSP application (from the stripped ELF) |
| `build/psp/mwpsp-bootstrap.elf` / `.map` | unstripped ELF and link map for analysis |

The default build starts the **Imperial Prison Ship** (new game) and expects the data at
`ms0:/PSP/GAME/MWPSP/data`. Useful overrides:

```sh
# run from a PPSSPP host0: folder instead of the memory stick
make -f Makefile.psp PSP=1 MWPSP_DATA_ROOT=host0:/data

# start directly in a cell (verification builds; see docs/psp/BUILD.md)
make -f Makefile.psp PSP=1 MWPSP_START_CELL=seyda_neen__census_and_excise_office MWPSP_CHARGEN_DONE=1

# diagnostic build: per-second timing profile and a 512 KiB log
make -f Makefile.psp PSP=1 MWPSP_PROFILE=1 MWPSP_LOG_KB=512
```

Verification-only flags (`MWPSP_AUTOINPUT`, `MWPSP_CHARGEN_DONE`, `MWPSP_CAPTURE_FRAME`, `MWPSP_PROFILE`) and the
`host0:/mwpsp-force-*.txt` hooks are compiled out of a normal build. Do not ship a build made with them.

### 5. Install on a PSP

1. Copy `build/psp/EBOOT.PBP` to `ms0:/PSP/GAME/MWPSP/EBOOT.PBP`.
2. Copy the converted package so the manifest sits at `ms0:/PSP/GAME/MWPSP/data/manifest.json` (the folder holds
   `game.json`, `cells/`, `tex/` (or optional `tex.pak`), `ui/`, `art/`, `music/`, `snd/`). PSP conversion emits
   `tex.pak`; copy it beside the manifest for much faster cell loads (the runtime falls back to `tex/` if absent).
3. Launch MWPSP from the Game menu. The boot log is `ms0:/PSP/GAME/MWPSP/logs/boot.log`.

### 6. Run in PPSSPP

PPSSPP exposes a memory stick, so the default build works if the package is at
`<PPSSPP>/memstick/PSP/GAME/MWPSP/data`. For iteration, build with `MWPSP_DATA_ROOT=host0:/data`, put `EBOOT.PBP`
and a `data` folder (or link) beside each other, and boot the EBOOT. Windowed mode is enough; camera paths, window
activation and capture commands used for the verified runs are in [`docs/psp/BUILD.md`](docs/psp/BUILD.md).

## Controls (provisional)

| Input | Action |
|---|---|
| Analog nub | Look / turn the camera |
| L (hold) | Walk forward |
| R (hold) | Walk backward |
| D-pad (in play) | Quick keys: Up / Right / Down / Left = slots 1–4 |
| Cross tap (< 0.25 s) | Activate / use: talk, open, take |
| Cross hold (≥ 0.25 s) | Attack with the ready weapon (release to strike) |
| Circle tap | Cast the selected spell |
| Circle hold (0.5 s) | Toggle sneak |
| Square | Ready / put away the weapon |
| Triangle | Jump |
| Select | First / third person; hold to turn the camera around the player |
| START | Game menu |
| Select + D-pad | Assign / change a quick key in Inventory or Magic |
| Select + Triangle | Recharge an item from a soul gem in Inventory |
| In menus | D-pad focus, Cross select, Circle back, L/R page |

The PSP has only the L and R shoulder buttons (no separate L2/R2). The D-pad no longer moves or looks; it fires the
four quick keys during play and keeps normal focus/navigation in menus.

The bindings are documented as provisional and checked against the original/OpenMW behaviour before being finalised;
see `docs/psp/BUILD.md` for the evidence runs.

## Testing and verification

A converted package, the boot logs and screenshots are checked by a data-driven audit that needs no game content of
its own:

```sh
python3 tools/test/psp_render_audit.py --data out/psp-test \
  --log <run>/logs/boot.log --screenshot <capture>.png
```

It verifies every cell texture and batch index, every UI atlas/font/icon file, the runtime's missing-texture/out-of-
memory lines and the screenshots. The evidence runs for the current state (including `--expect-*` flags for each
feature) are listed in [`docs/psp/BUILD.md`](docs/psp/BUILD.md). Physical-hardware results are kept separately and are
currently **NOT RUN**.

## Contributing

Issues, hardware reports (especially from a real PSP-2000/3000) and pull requests are welcome. The full guide is in
[`CONTRIBUTING.md`](CONTRIBUTING.md); the project contract is [`AGENTS.md`](AGENTS.md).

- [`CONTRIBUTING.md`](CONTRIBUTING.md): how to build, what checks exist, how to report a bug or a PSP run, and what a
  pull request needs (one small branch per issue, a test with code changes, docs updated, honest `PASS` / `FAIL` /
  `NOT RUN` / `BLOCKED` states).
- [`docs/psp/BACKLOG.md`](docs/psp/BACKLOG.md): the ordered open work list — full-world content/quests, weather
  precipitation, dynamic sky/lights, caustics, werewolf view, remaining GUI fidelity, streaming and verification.
  Physical PSP testing (L4/L5 in [`docs/psp/ROADMAP.md`](docs/psp/ROADMAP.md)) is deferred until hardware is available.
- Keep the inherited **3DS build** working where practical; it is the regression reference.
- Never commit or upload Morrowind files, converted packages, saves, screenshots containing large amounts of game
  content, or your `.env`.

CI (`.github/workflows/ci.yml`) needs no game data: it compiles the tools, runs the host tests, builds the PSP EBOOT
in the PSPDEV container and builds the inherited 3DS engine. A green CI run means it compiles — gameplay verification
still needs a Morrowind install and, for hardware claims, a real PSP.

## The 3DS engine

This repository is a fork of MW3DS and keeps the inherited 3DS target: `make` (the root Makefile) builds the 3DS
engine, and the 3DS conversion is the default profile. The original 3DS instructions (converter, CIA, Old 3DS profile,
testing) are preserved in [`docs/3ds/README-3DS.md`](docs/3ds/README-3DS.md); upstream is
<https://github.com/3ds-conspiracy/mw3ds>. PSP work must not break it.

## Layout

| Folder | What is in it |
|---|---|
| `source/psp/`, `source/platform/` | PSP runtime, renderer, input, audio, saves, logging |
| `source/mwbase/`, `source/mwworld/`, `source/mwscript/`, `source/mwmechanics/`, `source/mwgui/` | shared gameplay and UI (3DS and PSP) |
| `tools/convert/` | Python asset pipeline; `level.py` orchestrates a conversion |
| `tools/test/` | test runners and the PSP render audit |
| `docs/psp/` | PSP architecture, status, backlog, memory, build and research notes |
| `mods/` | inherited optimization-mod submodules (3DS builds) |
| `spec/` | Morrowind formulas as documented by OpenMW |

## Resources, credits and license

- **[MW3DS](https://github.com/3ds-conspiracy/mw3ds)** (GNU GPL v3.0 or later) is the upstream project this repository
  is forked from: the engine, converter and `spec/` notes, with its Git history kept. Fork baseline:
  `73354ee2882c9d628471d826a953aec022e958d1` (tag `mw3ds-baseline-73354ee`).
- **[OpenMW](https://openmw.org/)** (GNU GPL v3.0 or later) is the reference implementation of Morrowind's mechanics,
  formats and UI layout; `spec/` documents formulas and behaviour as documented by OpenMW.
- **[PSPDEV / PSPSDK](https://github.com/pspdev/pspdev)** is the PSP toolchain and SDK; the inherited 3DS build uses
  **devkitPro** (libctru, Citro2D, Citro3D, tex3ds). **PPSSPP** is used for emulator testing.
- Full attributions, third-party notices and provenance are in [`CREDITS.md`](CREDITS.md). The code is licensed under
  the GNU General Public License v3.0 or later ([`LICENSE`](LICENSE)); `source/extern/cjson/` is cJSON (MIT), and the
  Cinzel font used for the inherited 3DS banner is under the SIL Open Font License 1.1
  (`tools/build/art/OFL.txt`).

The license covers this repository's code and documentation only. It grants no rights to Morrowind or any other
Bethesda content, and no Morrowind game assets are included in this repository.
