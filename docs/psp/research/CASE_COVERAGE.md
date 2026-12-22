# Inherited case coverage and PPSSPP scenario mapping

Source: `tools/test/cases/` (1,237 `*.txt` cases in the current checkout). The inherited cases are driven by the
3DS/native `testdrive` runner, whose script commands include `TP`, `A`, `B`, `DOOR`, `TOPIC`, `MSG`, `CON`, `WALKTO`
and assertions such as `EXPECT:`. They are the behavioral specification reference; the PSP verification layer must
cover the same semantics without weakening assertions.

## PSP verification layer today

- `tools/test/psp_runner.py`: private-root PPSSPP launcher with hook files, AUTOINPUT scripts, regex log expectations,
  log capture and process-group cleanup. Host-tested by `psp_runner_test.py`.
- `tools/test/psp_smoke.py`: 38 default scenarios for the Census-office verification EBOOT plus 6 location-specific
  scenarios (44 total), covering:
  - screens/HUD: inventory, stats, journal, options, map, map-zoom, detect, dialogue, dialogue-topic, magic/skill
    tooltips, book/scroll, level-up, rest, arrest, death, end, message-long, hudfx;
  - character creation: race, birth, classlist, method, quiz, review;
  - services: persuasion (Admire roll), spellmake, enchant, location-specific barter (Arrille deal);
  - gameplay/world: worlditem (dropped dagger/arrow/bolt), combat-swing, werewolf, nighteye, light, opening-duties,
    theft-crime, theft witness guard greeting, door-travel, weather-rain, sky-noon;
  - location-specific quest/faction dialogue: caius-orders, join-mages, mages-quest.
- AUTOINPUT gained scripted `talk <id>`, `topic <name>` and multi-word ids for `talk`/`topic`/`goto npc`/`face npc`.

## Inherited suite composition (filename prefixes)

`bug-*` 388, `spec-*` 169, `srun-*` 64, `issue-*` 63, `shrine-*` 63, `qrun-*` 57, `trib-*` 46, `uber-*` 38,
`feat-*` 36, `openmw-*` 33, `bm-*` 31, `hw-*` 29, `xrun-*` 16, `mq-*` 15, `e-*` 13, `perf-*` 12, `ui-*` 12,
`save-*` 8, `aim-*` 7, `snd-*` 7, plus `side/` and other categories.

## Gaps and adapter direction

- Not yet translated: escort/follow chains, engine pathfinding routes, full main-quest chapters through Balmora/
  Caius orders, broad faction quest chains, spell-casting/combat-hit exchanges, and save/load round-trips through
  the in-game menu. Current combat coverage proves attack input/empty swing; crime/theft proves witness/report
  behavior; Mages Guild proves join + duties dialogue.
- The PSP layer should grow by translating case *semantics* into AUTOINPUT steps (`goto npc`, `face npc`, `talk`,
  `topic`, held buttons, `tap`) and verification hooks (`mwpsp-force-*`) only where the UI needs a deterministic
  entry point, keeping the same outcomes (journal/bounty/disposition/inventory/log) rather than copying the 3DS
  transport.
- New scenarios must be deterministic on the local converted package and must never require copyrighted data in
  public CI; location scenarios are excluded from the default matrix and run with `--only` on an EBOOT built for
  their start cell.
