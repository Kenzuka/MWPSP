# Inherited case coverage and PPSSPP scenario mapping

Source: `tools/test/cases/` (1,237 `*.txt` cases in the current checkout). The inherited cases are driven by the
3DS/native `testdrive` runner, whose script commands include `TP`, `A`, `B`, `DOOR`, `TOPIC`, `MSG`, `CON`, `WALKTO`
and assertions such as `EXPECT:`. They are the behavioral specification reference; the PSP verification layer must
cover the same semantics without weakening assertions.

## PSP verification layer today

- `tools/test/psp_runner.py`: private-root PPSSPP launcher with hook files, AUTOINPUT scripts, regex log expectations,
  log capture and process-group cleanup. Host-tested by `psp_runner_test.py`.
- `tools/test/psp_smoke.py`: 68 default scenarios for the Census-office verification EBOOT plus 78 location-specific
  scenarios (146 total), covering:
  - screens/HUD: inventory, stats, journal, options (+ prefs/audio/video/controls + key rebinding, rebound use and reset),
    map, map-zoom, detect, detect-hud, dialogue, dialogue-topic, magic/skill tooltips, book/scroll, level-up, rest,
    rest-wait / rest-wait-hours (one/two-hour wait advances world time), rest-cancel (Circle returns to play), arrest, death, end, message-long, message-short, hudfx, quick-keys,
    quick-key-assign, quick-key-empty, quick-key-use (equip via quick key), menu-pause, menu-save / menu-load (pause-menu save confirm and Load round-trip);
  - character creation: race, birth, classcreate, classlist, method, quiz, review;
  - services: persuasion (Admire roll), persuasion-intimidate (Intimidate roll), persuasion-bribe (Bribe roll), persuasion-taunt (Taunt roll), spellmake, enchant, options tabs (+ key-binding change), location-specific
    barter (Arrille deal) and barter-sell, spell-shop (Masalinie Merian spell purchase), spell-cast (buy a spell, select it on the Magic screen, cast it via Circle), training (Caius training),
    silt-strider (Darvame Hleran travel), repair (Meldor), enchanting (Galbedir), spellmaking (Estirdalin);
  - gameplay/world: worlditem (dropped dagger/arrow/bolt), combat-swing, combat-hit (swing at guard, crime report), combat-exchange (Seyda Neen mudcrab melee exchange: player hit/damage and creature hit/damage), werewolf, nighteye, light, opening-duties,
    theft-crime (guard witness/bounty/crime greeting), door-travel, save-load (real save + reload), weather-rain,
    sky-noon;
  - location-specific quest/faction dialogue: caius-orders, join-mages, mages-quest, join-fighters, fighters-quest,
    join-hlaalu, hlaalu-quest (Nileno alchemical formulas quest), hlaalu-advancement (rank requirements dialogue), redoran-quest (join House Redoran + hostile mudcrabs journal), join-imperial-legion (General Darius), join-imperial-cult (Lalatia Varian), join-telvanni (Raven Omayn), morag-join-vivec (Eno Hlaalu full-package join), full-balmora, full-sadrith-mora, full-vivec-exterior, full-ald-ruhn, full-seyda-neen, full-ship-door (full-package ship → Seyda Neen door), full-ship-race (ship door then race menu), stream-trim (bounded record-cache eviction after ship travel), full-ship-save-load (full-package ship save/load), full-exterior-save-load (full-package Seyda Neen two-cell exterior save/load), join-temple, temple-quest, join-thieves, thieves-quest, morag-join, caius-chain, sharn-chain, vivec-addhiranirr, vivec-duvianus, vivec-huleeya, vivec-mehra-milo, zainsubani-form, zainsubani-gift, caius-to-urshilaku, zabamund-tribute, sulmatuul-rite, sulmatuul-join, nibani-prophecies, caius-sixthhouse, raesa-pullia, dagoth-gares-dialogue, caius-corprus-orders, divayth-fyr-corprus, yagrum-boots, divayth-fyr-potion, caius-promotion, milo-note, mehra-escape-scroll, holamayan-prophecy, nibani-incarnate, sulmatuul-third-trial, sulmatuul-third-trial-tokens, cavern-moon-and-star, urshilaku-hortator, zainab-nerevarine, zainab-bride, zainab-counsel, ahemmusa-safe-place;
  - movement/path: walkto (L-trigger autoinput `goto` steering to a world coordinate -> `autoinput: arrived`);
  - weather/sky: weather-rain, weather-ash, weather-thunder, sky-noon, sky-midnight, sky-cloudy.
- AUTOINPUT gained scripted `talk <id>`, `topic <name>`, `journal <quest>` (logs `autoinput: journal <quest> = <stage>` for exact quest-stage assertions), `choice <value>` (picks a dialogue choice by script value, logging `autoinput: choice value <n> (<text>)`) and multi-word ids for `talk`/`topic`/`goto npc`/`face npc`.
- AUTOINPUT verification setup hook `host0:/mwpsp-force-setup.txt` applies the testdrive setup subset (`GIVE`, `JOURNAL`, `JOIN`, `LEVEL`, `GLOBAL`, `TP:<x>:<y>:<z>[:yaw]`, `ENABLE:<id>`) once the starting cell loads; compiled out of release builds.
- Main-quest scenarios now cover the full Caius Cosades chapter transition (`caius-chain`: report to Caius -> Blades join -> 200 gold orders -> A1_2_AntabolisInformant stage 1), Sharn Gra-Muzgob's errand (`sharn-chain`: skull hand-in stages 10/15 -> Nerevarine cult notes stage 20), the Vivec informant branches: `vivec-addhiranirr` (stages 15 -> 30 -> 45 finished), `vivec-duvianus` (stage 12 -> 15 via the first dialogue choice), `vivec-huleeya` (stages 1 -> 2) and `vivec-mehra-milo` (AI travel across the Library of Vivec to `GetPos Y > 1730`, stages 10 -> 20 -> 30 -> 50 finished; player steps aside so the NPC path is not blocked), plus the Ald-ruhn informant Hassour Zainsubani (`zainsubani-form` stage 20; `zainsubani-gift` book hand-in stage 31 -> Ashlanders notes stage 50 finished). Chapter 2 -> 3 transition and Urshilaku Camp are covered: `caius-to-urshilaku` (three-value choice chain, Blades rank 2, decoded package + 200 gold, `A2_1_MeetSulMatuul` stage 1), `zabamund-tribute` (200-gold tribute choice value 4, stage 35), `sulmatuul-rite` (harrowing offer, stage 40) and `sulmatuul-join` (Bonebiter Bow turn-in, Ashlanders joined, stage 45). Nibani Maesa's prophecy topics are covered by `nibani-prophecies` (stages 51/52/56/60 finished, Seven Visions + The Stranger added), and Chapter 3 begins with `caius-sixthhouse` (choice values 1/3, 400 gold, `A2_2_6thHouse` stages 5 and 7) and `raesa-pullia` (stage 10). Dagoth Gares's dialogue in Ilunibi is covered by `dagoth-gares-dialogue` (TP + ENABLE setup, topics Dagoth Ur/Sixth House/Sixth House servants/our enemy/Ilunibi shrine/Lord's friendship, choice 1, stages 40/48/49). The corprus cure arc begins with `caius-corprus-orders` (Caius Tel Fyr topic, stage 5) and `divayth-fyr-corprus` (Dwemer Coherer gift, choice 1; corprus disease topic; choices 1/3; stages 15/20/25). The cure completes with `yagrum-boots` (Yagrum Bagarn Dwemer boots topic, Boots of Flying added, stage 40), `divayth-fyr-potion` (boots hand-in, choices 1/4/5, disease immunities, stage 50 finished) and `caius-promotion` (750 gold + Caius items, `A2_4_MiloCaiusGone` stage 5, Blades rank 4, `A2_4_MiloGone` stage 1). The Milo escape arc is covered by `milo-note` (book activation -> stage 10), `mehra-escape-scroll` (scroll handover/removal -> stage 20) and `holamayan-prophecy` (Gilvas Barelo lost-prophecies choice -> stage 50 finished plus The Lost Prophecy, The Seven Curses and Kagrenac's Tools). The Incarnate chapter starts with `nibani-incarnate` (Nibani Maesa lost-prophecies topic -> `A2_6_Incarnate` stage 1), `sulmatuul-third-trial` (Sul-Matuul Third Trial choices 1/2 -> stage 10) and `sulmatuul-third-trial-tokens` (three Kogoruhn tokens, choices 1/2, Ashlanders rank 0, Malipu-Ataman's Belt -> stage 15). The Cavern of the Incarnate pickup is covered by `cavern-moon-and-star` (TP into the cavern, Moon-and-Star activated: pickup, Nerevarine faction joined, ghost NPCs shown, `A2_6_Incarnate` stage 50 finished; the PSP movie-unavailable notice is non-blocking). Tribal unification starts with `urshilaku-hortator` (Sul-Matuul counsel, five prophecy topics, `B1_UnifyUrshilaku` stages 1/25/50 finished, Teeth of the Urshilaku) and the Zainab chapter with `zainab-nerevarine` (Kaushad `Nerevarine` -> `B3_ZainabBride` stage 1) and `zainab-bride` (exquisite shoes -> stage 4; choices 2/5 -> stage 5) and `zainab-counsel` (Wise Woman Counsel -> stage 3). The Ahemmusa chapter starts with `ahemmusa-safe-place` (Sinnammu Mirpal safe place/make it safe/accompany you topics -> `B2_AhemmusaSafe` stages 1/5/10).

## Inherited suite composition (filename prefixes)

`bug-*` 388, `spec-*` 169, `srun-*` 64, `issue-*` 63, `shrine-*` 63, `qrun-*` 57, `trib-*` 46, `uber-*` 38,
`feat-*` 36, `openmw-*` 33, `bm-*` 31, `hw-*` 29, `xrun-*` 16, `mq-*` 15, `e-*` 13, `perf-*` 12, `ui-*` 12,
`save-*` 8, `aim-*` 7, `snd-*` 7, plus `side/` and other categories.

## Gaps and adapter direction

- Not yet translated: escort/follow chains, broader engine pathfinding/escort routes (Mehra Milo's Library of Vivec AiTravel is now covered), main-quest chapters beyond Nibani Maesa/Raesa Pullia and faction quest chains beyond the opening/Vivec informant branches, complete ranged/spell combat exchanges (melee player/creature exchange is now covered by `combat-exchange`),
  and save/load through the in-game menu (the `save-load` scenario exercises the real save writer and reload path through a verification hook).
  Current combat coverage proves attack input/empty swing; crime/theft proves witness/report behavior; Mages Guild
  proves join + duties dialogue; services cover persuasion, barter, spell buying, training and silt-strider travel.
- The PSP layer should grow by translating case *semantics* into AUTOINPUT steps (`goto npc`, `face npc`, `talk`,
  `topic`, held buttons, `tap`) and verification hooks (`mwpsp-force-*`) only where the UI needs a deterministic
  entry point, keeping the same outcomes (journal/bounty/disposition/inventory/log) rather than copying the 3DS
  transport.
- New scenarios must be deterministic on the local converted package and must never require copyrighted data in
  public CI; location scenarios are excluded from the default matrix and run with `--only` on an EBOOT built for
  their start cell.
