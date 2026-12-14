# Contributing

Bug reports, fixes and feature work for the PSP port are welcome. This file says what a good change needs; the
project contract itself is [`AGENTS.md`](AGENTS.md).

## Before you start

- Read [`AGENTS.md`](AGENTS.md), [`docs/psp/STATUS.md`](docs/psp/STATUS.md) and
  [`docs/psp/BACKLOG.md`](docs/psp/BACKLOG.md). The backlog is the ordered work list; pick one item or open an issue
  for the gap you found.
- The port must stay **1-1 with Morrowind/OpenMW behaviour and assets**. Do not invent gameplay, HUD or menu features;
  use MW3DS and OpenMW as the references.
- Keep the inherited **3DS build** working where practical: it is the regression reference.

## Filing an issue

Include what helps reproduce it:

- What you did, what you expected, and what happened instead.
- Where in the game (cell name, quest, NPC/object), the build (commit hash, exact `make` command) and the package
  (conversion command and `max_texture_edge`).
- Whether it was PPSSPP (version, windowed) or a real PSP (model, firmware, loader, clock).
- The boot log `ms0:/PSP/GAME/MWPSP/logs/boot.log` (PPSSPP: the run's `logs/boot.log`) and a screenshot if it is visual.
- For a test failure: the check name and its result.

## Sending a change

- One issue per branch, small and reversible. Branch names like `psp/004-gu-init`.
- Build with `make -f Makefile.psp PSP=1` before sending; keep warnings at zero (`-Wall -Wextra -Werror`).
- Add or update tests with the change. The render audit is `python3 tools/test/psp_render_audit.py`; host checks live
  in `tools/test/` (for example `psp_texture_profile.py`, `psp_asset_manifest.py`).
- Update the durable docs the change touches: `docs/psp/STATUS.md` (short handoff) and `docs/psp/BUILD.md` (commands),
  plus `docs/psp/BACKLOG.md` when an item is finished or a new gap is found.
- State verification honestly: `PASS` / `FAIL` / `NOT RUN` / `BLOCKED`, with the exact commands. An emulator result is
  **not** a hardware result; say so if you have no PSP.

## Please do not

- Attach or link Morrowind game files, converted packages, saves, or screenshots showing large amounts of game
  content. This repository distributes none of it.
- Commit converted data (`data/`, `out/`, packages), `.env`, logs or build artefacts.
- Post your `.env` or paths that identify you.
- Weaken or delete a test, a memory check or a validation to make a build pass.
