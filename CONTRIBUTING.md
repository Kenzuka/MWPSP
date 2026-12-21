# Contributing

Bug reports, hardware results, fixes and porting work for the PSP version of MW3DS are welcome. This file says how
to build, test and send a change; the project contract itself is [`AGENTS.md`](AGENTS.md).

## Ways to help

- **Bug reports** on PPSSPP or a real PSP-2000/3000: see *Filing an issue* below.
- **Hardware results**: real PSP testing is the biggest gap right now (L4/L5 in [`docs/psp/ROADMAP.md`](docs/psp/ROADMAP.md)).
  A boot log from a PSP-3000 is valuable even when everything seems fine.
- **Code and docs**: the ordered work list is [`docs/psp/BACKLOG.md`](docs/psp/BACKLOG.md) (correctness items first,
  then GUI fidelity, memory/streaming/converter, verification). Current top tasks include weather precipitation,
  dynamic sky/lights, enchantment caustics, werewolf view, full-world streaming/quests and original GUI window chrome;
  remaining windows/art are listed in [`docs/psp/research/M4_UI_GAP.md`](docs/psp/research/M4_UI_GAP.md).
- **Converter tests and synthetic fixtures**: anything that can be checked without shipping game content.

## Before you start

- Read [`AGENTS.md`](AGENTS.md), [`docs/psp/STATUS.md`](docs/psp/STATUS.md) and
  [`docs/psp/BACKLOG.md`](docs/psp/BACKLOG.md). Pick one item or open an issue for the gap you found.
- The port must stay **1-1 with Morrowind/OpenMW behaviour and assets**. Do not invent gameplay, HUD or menu features;
  MW3DS and OpenMW are the references.
- Keep the inherited **3DS build** working where practical: it is the regression reference, and its instructions are
  in [`docs/3ds/README-3DS.md`](docs/3ds/README-3DS.md).

## Get set up and build

```sh
git clone https://github.com/Kenzuka/MWPSP.git
cd MWPSP
python3 -m pip install -r requirements.txt    # converter/host test dependencies
make -f Makefile.psp PSP=1                    # PSP EBOOT: build/psp/EBOOT.PBP (needs PSPDEV/PSPSDK)
```

No Morrowind data is needed to compile the engine or run the host checks. To convert data locally, copy
`.env.example` to `.env` (git-ignored), set `MW3DS_MORROWIND_DIR` to your own legally obtained Morrowind install, and
follow the conversion commands in [`README.md`](README.md) and [`docs/psp/BUILD.md`](docs/psp/BUILD.md).

Useful checks (all need no game data):

```sh
python3 tools/test/psp_texture_profile.py     # PTX1 encoders (raw, indexed, alpha)
python3 tools/test/psp_asset_manifest.py      # manifest parser
python3 -m compileall -q tools                # every converter/test script loads
```

The PSP build is strict (`-Wall -Wextra -Werror`); keep warnings at zero. Five verification levels are used
throughout the docs: **L1** host tests, **L2** cross-compile/link and EBOOT package, **L3** PPSSPP execution, **L4**
physical PSP execution, **L5** physical PSP measurements/soak. CI runs the host checks and the PSP + 3DS builds only;
real gameplay tests need a Morrowind install and are run by the maintainer (or by you locally).

## Filing an issue

Include what helps reproduce it:

- What you did, what you expected, and what happened instead.
- Where in the game (cell name, quest, NPC/object), the build (commit hash, exact `make` command) and the package
  (conversion command and `max_texture_edge`).
- Whether it was PPSSPP (version, windowed) or a real PSP (model, firmware, loader, clock).
- The boot log `ms0:/PSP/GAME/MWPSP/logs/boot.log` (PPSSPP: the run's `logs/boot.log`) and a screenshot if it is visual.
- For a test failure: the check name and its result.

For a hardware report, a build with `MWPSP_PROFILE=1 MWPSP_LOG_KB=512` gives per-second frame/draw/audio lines and a
larger log; strip any personal information before posting.

## Sending a change

- One issue per branch, small and reversible. Branch names like `psp/004-gu-init`; open a pull request against `main`.
- Build with `make -f Makefile.psp PSP=1` before sending; keep warnings at zero.
- Add or update tests with the change: a case in `tools/test/cases/` or a host test in `tools/test/` (e.g.
  `psp_texture_profile.py`, `psp_asset_manifest.py`). PR CI requires a test change when `source/` or `tools/convert/`
  changes and verifies that existing `EXPECT:` lines are not weakened. Keep a change small (CI's limit is 10 files /
  600 added lines outside test cases); the maintainer can add the `size-approved` label for an agreed larger change.
- Update the durable docs the change touches: `docs/psp/STATUS.md` (short handoff) and `docs/psp/BUILD.md` (commands),
  plus `docs/psp/BACKLOG.md` when an item is finished or a new gap is found.
- State verification honestly: `PASS` / `FAIL` / `NOT RUN` / `BLOCKED`, with the exact commands. An emulator result is
  **not** a hardware result; say so if you have no PSP.
- Contributions are accepted under the repository's licence, GNU GPL v3.0 or later (see [`LICENSE`](LICENSE) and
  [`CREDITS.md`](CREDITS.md)). By sending a change you confirm it is your own work or that its licence is compatible
  and its provenance is recorded.

## Please do not

- Attach or link Morrowind game files, converted packages, saves, or screenshots showing large amounts of game
  content. This repository distributes none of it.
- Commit converted data (`data/`, `out/`, packages), `.env`, logs or build artefacts.
- Post your `.env`, secrets, or paths that identify you.
- Weaken or delete a test, a memory check or a validation to make a build pass.
