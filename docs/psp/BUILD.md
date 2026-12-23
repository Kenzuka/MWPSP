# PSP build, conversion and verification

Repo root: `/home/kenzuka/Desktop/Projects/MWPSP`. PSP toolchain: `/opt/pspdev/bin` (PSPSDK headers/libs under
`/opt/pspdev/psp/sdk`). Host Python needs `numpy`, `pillow`, `miniaudio`, `audioop-lts` (see `requirements.txt`).
Never commit converted game data, saves, logs, screenshots or `.env`.

## Convert local game data

Set `MW3DS_MORROWIND_DIR` to the directory containing `Morrowind.ini` and `Data Files/` (or put it in ignored `.env`).
The converter only reads the user's installation and writes into a separate output tree.

```sh
# Default documented level (opening + Seyda Neen/Balmora/Arkngthand, 167 cells currently):
MW3DS_PROFILE=psp MW3DS_OUT=out/world python3 tools/convert/level.py --max-tex 128 --jobs 8
# Optional ADR 0001 streamed record stores (PSP full-package runtime reads objects/actors/items/enchantments/leveled):
MW3DS_RECORD_STORE=1 MW3DS_PROFILE=psp MW3DS_OUT=out/world python3 tools/convert/level.py --max-tex 128 --jobs 8

# Smaller opening-only package:
MW3DS_PROFILE=psp MW3DS_OUT=out/opening python3 tools/convert/level.py --towns 'Seyda Neen' --interiors office --margin 0 --max-tex 128

# Full island conversion (with MW3DS_RECORD_STORE=1 emits the streamed record stores):
MW3DS_PROFILE=psp MW3DS_OUT=out/full --world --max-tex 128 --jobs 8
```

PSP profile defaults to 128-texel 8-bit palettized PTX1 format 3 and writes an `MWPSP` `manifest.json`. Level
conversion also writes `tex.pak` automatically. For an older package, `python3 tools/convert/pack_textures.py <data>`
builds it and `python3 tools/convert/palettize.py <data>` re-encodes 16-bit PSP textures in place. `MW3DS_PROFILE=3ds`
(or unset) keeps the inherited T3X/3DS profile; do not mix 3DS and PSP data.

Output package layout: `manifest.json`, `game.json`, `cells/<hex>/<stem>.cel`, `tex/<shard>/*.ptx` (and/or
`tex.pak`), `ui/`, `art/`, `music/`, `snd/`, `distant.bin`, `map*.ptx`. The runtime uses `tex.pak` when present and
falls back to sharded PTX1 files. `tex.pak` must match its package's texture set.

Verify a converted package's data (no game data is needed by the audit itself):

```sh
python3 tools/test/psp_render_audit.py --data out/world
python3 tools/test/psp_asset_manifest.py          # converter/format synthetic checks
python3 tools/test/psp_texture_profile.py
python3 tools/test/psp_map_profile.py
```

Add `--log <boot.log> --screenshot <png>` and `--expect-*` flags to audit a PPSSPP run; current default package audit
command is simply `--data out/world`.

## Build EBOOTs

```sh
export PATH=/opt/pspdev/bin:$PATH

# Strict release EBOOT (default PSP_LARGE_MEMORY=1 -> PARAM.SFO MEMSIZE=1, CFW's largest 64 MB user partition):
make -j8 -f Makefile.psp PSP=1
# -> build/psp/EBOOT.PBP (ELF/map retained in build/psp/)
# For the 24 MB fallback / non-expanded comparison build: add PSP_LARGE_MEMORY=2 (MEMSIZE=2) or 0.

# Strict profile/diagnostic EBOOT (profile logs + 512 KiB log cap):
make -j8 -f Makefile.psp PSP=1 BUILD=build/psp-profile \
  TARGET=build/psp-profile/mwpsp-bootstrap MWPSP_PROFILE=1 MWPSP_LOG_KB=512
# -> build/psp-profile/EBOOT.PBP
```

The EBOOT title is `MWPSP` with `DISC_ID=MWPSP0001`, and packs committed XMB menu art from `tools/build/psp/`:
`ICON0.PNG` (144x80 still icon), `ICON1.PMF` (144x80 animated icon / quick video, PSMF version 0014) and
`PIC1.PNG` (480x272 selection background). Verify the assets and the built PBP with:

```sh
python3 tools/test/psp_art_test.py --check-eboot build/psp/EBOOT.PBP
python3 tools/build/make_psp_art.py   # only after changing the art; needs ffmpeg with libx264
```

Release build defaults: data root `ms0:/PSP/GAME/MWPSP/data`, start cell `imperial_prison_ship`, boot to title menu,
256 KiB log cap, `MEMSIZE=1` (64 MB mode). On a PSP-2000/3000, enable the custom firmware's extra-memory / 64 MB
setting: ARK reads `MEMSIZE` from the EBOOT and grants the largest user partition when extra memory is on; if it is
off the EBOOT still boots but logs `memory: 64 MB mode not granted ... running in the 24 MB fallback` (the fallback
has less headroom and is below the 4 MiB reserve). PPSSPP honours `MEMSIZE=1` when its model is not PSP-1000.
`MW3DS_PROFILE` and Make flags are build-time settings; `MWPSP_DATA_ROOT`, `MWPSP_START_CELL`,
`MWPSP_BOOT_MENU`, etc. are for verification builds only. The inherited root `Makefile` remains the 3DS target and
needs `DEVKITARM`; `Makefile.psp` never links 3DS libraries.

Verification-only build flags (compiled out of normal release builds): `MWPSP_AUTOINPUT=1`, `MWPSP_CAPTURE_FRAME=1`,
`MWPSP_CHARGEN_DONE=1`, `MWPSP_SKIP_CHARGEN=1`, `MWPSP_START_CELL=...`, `MWPSP_DATA_ROOT=host0:/data`. Before staging
a release EBOOT check there are zero hook strings:

```sh
strings build/psp/EBOOT.PBP | grep -E "mwpsp-force-|mwpsp-input|autoinput|mwpsp-view|mwpsp-teleport|water-debug|depth-test|capture-seq"
# expected: no output
```

### Verification build and PPSSPP run

```sh
make -j8 -f Makefile.psp PSP=1 BUILD=build/psp-test \
  TARGET=build/psp-test/mwpsp-bootstrap \
  MWPSP_DATA_ROOT=host0:/data MWPSP_START_CELL=ext_m2_m9 MWPSP_BOOT_MENU=0 \
  MWPSP_CHARGEN_DONE=1 MWPSP_AUTOINPUT=1 MWPSP_PROFILE=1 MWPSP_LOG_KB=512
```

Use PPSSPP directly (Flatpak sandboxing hides `/tmp`; invoke the binary from the installed Flatpak):

```sh
root=/tmp/mwpsp-run
mkdir -p "$root/config/ppsspp/PSP/SYSTEM" "$root/share"
ln -sfn "$PWD/out/world" "$root/data"
cp build/psp-test/EBOOT.PBP "$root/EBOOT.PBP"
printf '[CPU]\nCPUSpeed = 333\n[Graphics]\nSoftwareRenderer = False\nFullScreen = False\nFullScreenMulti = False\n' \
  > "$root/config/ppsspp/PSP/SYSTEM/ppsspp.ini"
SDL_VIDEODRIVER=wayland XDG_CONFIG_HOME="$root/config" XDG_DATA_HOME="$root/share" \
  /var/lib/flatpak/app/org.ppsspp.PPSSPP/x86_64/stable/active/files/bin/PPSSPPSDL \
  --graphics=opengl --root="$root" --log="$root/emu.log" --loglevel=1 --no-save-config "$root/EBOOT.PBP"
```

Boot log: `$root/config/ppsspp/PSP/GAME/MWPSP/logs/boot.log` (previous run is `boot.previous.log`). Run one instance
at a time; close with `pkill -x PPSSPPSDL` when done. Keep PPSSPP windowed when the user is playing.

`tools/test/psp_runner.py` wraps that private-root launch and expectation check (no game data is copied; `--data` is
symlinked read-only). It writes `--hook NAME=VALUE` files (`screen=map`, `mapnote=Test note`, `detect=all`, ...), can
pass an AUTOINPUT script with `--input`, waits until every `--expect` regex appears in `boot.log`, then stops PPSSPP:

```sh
python3 tools/test/psp_runner.py --eboot build/psp-test/EBOOT.PBP --data out/world \
  --hook 'screen=map' --hook 'mapnote=Test note' \
  --expect 'map: original note marker' --expect 'frames/s' --log-out /tmp/boot.log
```

`--config-dir` copies an existing `ppsspp.ini`; without it the runner writes a minimal windowed `CPUSpeed=333`
configuration. `--emulator`/`$PPSSPP_BIN` overrides the Flatpak PPSSPP binary; `--root`/`--keep` preserve the run root.

`tools/test/psp_smoke.py` runs a small screen/hook matrix (`inventory`, `stats`, `journal`, `options`, `map`,
`map-zoom`, `detect`, `detect-hud`, `dialogue`, `dialogue-topic`, `worlditem`, `opening-duties`, `theft-crime`, `persuasion`, `persuasion-intimidate`, `persuasion-bribe`, `persuasion-taunt`,
`nighteye`, `light`, `werewolf`, `combat-swing`, `combat-hit`, `combat-exchange`, `combat-ranged`, `spell-damage`, `spell-fail`, `alchemy-brew`, `alchemy-fail`, `scroll-cast`, `enchanted-item-cast`, `lockpick-chest`, `lockpick-fail`, `probe-trap`, `probe-fail`, `pickpocket-take`, `pickpocket-caught`, `message-long`, `message-short`, `hudfx`, `quick-keys`, `quick-key-assign`, `quick-key-empty`, `quick-key-use`, `menu-pause`, `menu-inventory`, `menu-magic`, `menu-rest`, `menu-options`, `menu-map`, `menu-stats`, `menu-save`, `menu-load`, `race`, `birth`, `classlist`, `method`,
`quiz`, `review`, `classcreate`, `spellmake`, `enchant`, `door-travel`, `barter`, `barter-sell`, `weather-rain`, `weather-ash`, `weather-thunder`, `sky-noon`, `sky-midnight`, `sky-cloudy`, `caius-orders`,
`caius-chain`, `sharn-chain`, `vivec-addhiranirr`, `vivec-duvianus`, `vivec-huleeya`, `vivec-mehra-milo`, `zainsubani-form`, `zainsubani-gift`, `caius-to-urshilaku`, `zabamund-tribute`, `sulmatuul-rite`, `sulmatuul-join`, `nibani-prophecies`, `caius-sixthhouse`, `raesa-pullia`, `dagoth-gares-dialogue`, `caius-corprus-orders`, `divayth-fyr-corprus`, `yagrum-boots`, `divayth-fyr-potion`, `caius-promotion`, `milo-note`, `mehra-escape-scroll`, `holamayan-prophecy`, `nibani-incarnate`, `sulmatuul-third-trial`, `sulmatuul-third-trial-tokens`, `cavern-moon-and-star`, `urshilaku-hortator`, `zainab-nerevarine`, `zainab-bride`, `zainab-counsel`, `ahemmusa-safe-place`, `erabenimsun-wise-woman`, `han-ammu-ashkhan`, `erabenimsun-seizing`, `redoran-sarethi`, `redoran-arobar`, `redoran-llethri`, `redoran-morvayn`, `redoran-ramoran`, `redoran-venim`, `redoran-hortator`, `hlaalu-omani`, `hlaalu-ules`, `hlaalu-hortator`, `hlaalu-bero`, `hlaalu-bero-support`, `hlaalu-berostart`, `hlaalu-papers`, `hlaalu-strongstart`, `hlaalu-camonna`, `hlaalu-camonnastart`, `hlaalu-rent`, `hlaalu-rentrefuse`, `hlaalu-rentkill`, `hlaalu-rentstart`, `hlaalu-build1`, `hlaalu-build2`, `hlaalu-build0`, `hlaalu-bandits`, `hlaalu-eggmine`, `hlaalu-eggminekill`, `hlaalu-eggminestart`, `hlaalu-retaliation`, `hlaalu-retalboth`, `hlaalu-retalnine`, `hlaalu-retalstart`, `hlaalu-yngling`, `telvanni-aryon`, `telvanni-baladas`, `telvanni-dratha`, `telvanni-neloth`, `telvanni-therana`, `telvanni-hortator`, `assembly-danso`, `assembly-saryoni`, `assembly-vivec`, `dagoth-ur-final-questions`, `heart-equip`, `heart-destroy`, `endgame-destroy`, `azura-ending`, `post-endgame-nibani`, `join-mages`, `join-fighters`, `fighters-quest`, `fighters-rats`, `fighters-ratsstart`, `fighters-debt`, `fighters-debtstart`, `fighters-codebook`, `fighters-codebookstart`, `fighters-orcs`, `fighters-orcsstart`, `fighters-dura`, `fighters-durastart`, `fighters-poachers`, `fighters-poachersstart`, `fighters-agents`, `fighters-agentsstart`, `fighters-hunger`, `fighters-hungerstart`, `fighters-verethi`, `fighters-tonguestart`, `fighters-magistratestart`, `fighters-tonguedone`, `fighters-tenimstart`, `fighters-dissaplastart`, `fighters-dissapladone`, `fighters-engaerstart`, `fighters-engaerdone`, `fighters-tenimdone`, `fighters-suranstart`, `fighters-vasstart`, `fighters-beneranstart`, `fighters-verethistart`, `join-hlaalu`, `hlaalu-quest`, `hlaalu-bivale`, `hlaalu-bivalestart`, `hlaalu-hides`, `hlaalu-hidesstart`, `hlaalu-ebony`, `hlaalu-ebonystart`, `hlaalu-ebony-delivery`, `hlaalu-ebdeliverystart`, `hlaalu-bank`, `hlaalu-bankstart`, `hlaalu-wakizashi`, `hlaalu-wakistart`, `hlaalu-escort`, `hlaalu-escortstart`, `hlaalu-ashebony`, `hlaalu-ashebonystart`, `hlaalu-bankfraud`, `hlaalu-bankfraudstart`, `hlaalu-curio`, `hlaalu-books`, `hlaalu-literacy`, `hlaalu-literacystart`, `hlaalu-replacedocs`, `hlaalu-replstart`, `hlaalu-disguise`, `hlaalu-disgstart`, `hlaalu-velfred`, `hlaalu-velfredstart`, `hlaalu-formulas`, `hlaalu-advancement`, `redoran-quest`, `redoran-helm`, `redoran-helmkeep`, `redoran-helmstart`, `redoran-guard`, `redoran-guardstart`, `redoran-dalobar`, `redoran-dalobarstart`, `redoran-madmilk`, `redoran-madmilkstart`, `redoran-slander`, `redoran-slanderstart`, `redoran-shurin`, `redoran-shurinkill`, `redoran-shurinstart`, `redoran-stronghold`, `redoran-build`, `redoran-build2`, `redoran-build3`, `redoran-build0`, `redoran-guards`, `redoran-council`, `redoran-persius`, `redoran-persius2`, `redoran-varvur`, `redoran-varvurstart`, `redoran-clear`, `redoran-clearstart`, `redoran-courier`, `redoran-courierstart`, `join-imperial-legion`, `join-imperial-cult`, `cult-scrib`, `cult-scribfail`, `cult-marshmerrowstart`, `cult-marshdone`, `cult-marshfail`, `cult-muckstart`, `cult-muckdone`, `cult-muckfail`, `cult-willowdone`, `cult-willowfail`, `cult-corkdone`, `cult-corkfail`, `cult-ratdone`, `cult-ratfail`, `cult-netchdone`, `cult-netchfail`, `cult-argonianstart`, `cult-buckalms`, `cult-buckfail`, `cult-shirtalms`, `cult-shirtfail`, `cult-dinneralms`, `cult-dinnerfail`, `cult-richalms`, `cult-richfail`, `cult-poniusalms`, `cult-poniusfail`, `cult-alms`, `cult-almshalf`, `cult-almsfail`, `join-telvanni`, `join-temple`, `temple-quest`, `temple-graces`, `temple-graces-complete`, `temple-false`, `temple-falsekill`, `temple-falsestart`, `temple-fourcorners`, `temple-foursecond`, `temple-fourfourth`, `temple-fourdone`, `temple-gambol`, `temple-fourstart`, `temple-maargan`, `temple-maarganstart`, `temple-compassion`, `temple-compassionstart`, `temple-compassionkeep`, `temple-heathen`, `temple-heathenstart`, `temple-heathenkill`, `temple-crosier`, `temple-crosierstart`, `temple-crosierkeep`, `temple-cleaver`, `temple-cleaverstart`, `temple-cleaverkeep`, `temple-hairshirt`, `temple-hairshirtstart`, `temple-shoes`, `temple-shoesstart`, `temple-shoeskeep`, `temple-lette`, `temple-lettekill`, `temple-lettestart`, `temple-kand`, `temple-disease`, `temple-diseasestart`, `temple-diseasekill`, `temple-sanctus`, `temple-sanctusstart`, `temple-sanctusvow`, `temple-ebonymail`, `temple-ebonystart`, `temple-galomdeus`, `temple-galomkill`, `temple-galomsstart`, `temple-hassour`, `temple-hassourstart`, `temple-ihini`, `temple-ihinistart`, `temple-ihinikill`, `morag-writ`, `morag-saren` and `morag-sarenstart` need `vivec__arena_hidden_area` (setup KILL/TP); `thieves-enemypercius` needs `ald_ruhn__guild_of_fighters`; `cult-almsfail` needs `ebonheart__imperial_chapels`; `join-thieves`, `thieves-quest`, `thieves-diamond`, `thieves-diamondstart`, `thieves-vintage`, `thieves-vintagestart`, `thieves-nerano`, `thieves-neranostart`, `thieves-overdue`, `thieves-overduestart`, `thieves-bragor`, `thieves-bragorstart`, `thieves-southwall`, `thieves-southwallstart`, `thieves-bitter`, `thieves-bitterdone`, `thieves-bitterstart`, `thieves-bitterfail`, `thieves-nadskeep`, `thieves-nadsdone`, `thieves-nadsstart`, `thieves-gobletdone`, `thieves-gobletstart`, `thieves-corruptfail`, `thieves-enamorstart`, `thieves-corruptdone`, `thieves-corruptstart`, `thieves-plutodone`, `thieves-plutostart`, `thieves-slaverdone`, `thieves-slaverstart`, `thieves-deeddone`, `thieves-deedstart`, `thieves-hlervukill`, `thieves-hlervudone`, `thieves-hlervustart`, `thieves-balstart`, `thieves-enemyparley`, `thieves-enemystart`, `thieves-enemypercius`, `morag-dbstart`, `morag-join`, `morag-writ`, `morag-writstart`, `morag-saren`, `morag-sarenstart`, `morag-yasalmibaal`, `morag-vendu`, `morag-galasa`, `morag-mavon`, `morag-bemis`, `morag-brilnosu`, `morag-brotherhood`, `morag-assernerairan`, `morag-aldsotha`, `morag-carecalmo`, `morag-darys`, `morag-fleetness`, `morag-fleetkeep`, `morag-fleetnessstart`, `morag-hornyfist`, `morag-redwisdom`, `morag-sureflight`, `morag-webspinner`, `morag-swiftblade`, `morag-grandmaster`, `morag-ienith`, `morag-baladas`, `morag-therana`, `morag-varro`, `morag-bero`, `morag-join-vivec` (full package), `full-balmora`, `full-sadrith-mora`, `full-vivec-exterior`, `full-ald-ruhn`, `full-seyda-neen`, `full-ship-door`, `full-ship-race`, `full-ship-save-load`, `save-quest-state`, `full-exterior-save-load`, `stream-trim` (full package), `walkto`, `repair-service`, `enchant-service`, `spellmake-service`, `mages-mushrooms`, `mages-mushroomsstart`, `mages-reports`, `mages-reportsstart`, `mages-bowl`, `mages-bowlstart`, `mages-retbookstart`, `mages-retbookdone`, `mages-excavdone`, `mages-nchustart`, `mages-nchudone`, `mages-nchukeep`, `mages-excavstart`, `mages-flowers`, `mages-flowersstart`, `mages-staff`, `mages-staffstart`, `mages-warlock`, `mages-warlockstart`, `mages-sabotagestart`, `mages-quest`, `mages-stopcompstart`, `mages-stopcompdone`, `mages-stopcompkill`, `mages-huleendone`, `mages-huleenscamp`, `spell-shop`, `spell-cast`, `silt-strider`, `training`, `magic-tooltip`, `skill-tooltip`, `options-prefs`, `options-audio`, `options-video`, `options-controls`, `options-binding`, `options-binding-use`, `options-reset`, `book`, `scroll`, `levelup`, `rest`, `rest-wait`, `rest-wait-hours`, `rest-cancel`,
`arrest`, `death`, `end`) against one AUTOINPUT
verification EBOOT and a local package, using
`psp_runner.py` under the hood and printing per-scenario PASS/FAIL plus `--keep-log DIR` boot logs. Start the matrix
EBOOT in `seyda_neen__census_and_excise_office` (`opening-duties` needs Sellus Gravius, `theft-crime` the owned
limeware platter and guard, and `persuasion` the guard in the Census office; `morag-writstart` needs `vivec__arena_hidden_area`; `dialogue-topic` uses the cell's first
live actor). Location-specific scenarios are excluded from the default run: `--only barter` needs an EBOOT built with
`MWPSP_START_CELL=seyda_neen__arrille_s_tradehouse` (Arrille service deal); `redoran-quest` needs
`ald_ruhn__redoran_council_entrance`, `join-imperial-legion` `gnisis__madach_tradehouse`, `join-imperial-cult`
`ebonheart__imperial_chapels` (`join-imperial-cult`, `cult-scrib`, `cult-alms` and `cult-almshalf`), `join-telvanni` `sadrith_mora__telvanni_council_house` (all require `out/full`), and
`weather-rain`/`weather-ash`/`weather-thunder`/`sky-noon`/`sky-midnight`/`sky-cloudy` need an
exterior-cell start (e.g. `MWPSP_START_CELL=ext_m2_m3`); `redoran-madmilk`, `redoran-slander`, `redoran-varvur`, `redoran-clear` and `redoran-shurin` need `MWPSP_START_CELL=ald_ruhn__sarethi_manor`; `redoran-stronghold`, `redoran-build`, `redoran-build2`, `redoran-build3`, `redoran-build0`, `redoran-guards` and `redoran-council` need `MWPSP_START_CELL=ald_ruhn__galsa_gindu_s_house`; `redoran-persius` and `redoran-persius2` need `MWPSP_START_CELL=ald_ruhn__guild_of_fighters`; `silt-strider` needs `MWPSP_START_CELL=ext_m2_m9`; `alchemy-brew` needs `MWPSP_START_CELL=balmora__guild_of_mages` (plus force `screen=inventory`); `scroll-cast` needs `MWPSP_START_CELL=ext_m2_m10` (plus force `screen=magic`); `enchanted-item-cast` needs `MWPSP_START_CELL=balmora__guild_of_mages` (plus force `screen=magic`); `lockpick-chest` needs `MWPSP_START_CELL=balmora__guild_of_mages` (setup TP/AIM); `probe-trap` needs `MWPSP_START_CELL=balmora__caius_cosades__house` (setup TP/AIM); `pickpocket-take` needs `MWPSP_START_CELL=gnisis__arvs_drelen` (setup TP/ROLL); `pickpocket-caught` uses the same cell (setup TP/ROLL 99); `spell-damage` needs `MWPSP_START_CELL=ext_m2_m10`; `combat-ranged` needs `MWPSP_START_CELL=ext_m2_m10`; `combat-exchange` needs `MWPSP_START_CELL=ext_m2_m10`; `caius-orders` and `training` need
`MWPSP_START_CELL=balmora__caius_cosades__house`; `hlaalu-bivale`, `hlaalu-hides`, `hlaalu-ebony`, `hlaalu-disguise`, `hlaalu-papers`, `hlaalu-build1`, `hlaalu-build2`, `hlaalu-build0`, `hlaalu-bandits`, `hlaalu-eggmine` and `hlaalu-retaliation` need `MWPSP_START_CELL=balmora__hlaalu_council_manor`; `hlaalu-bero-support` needs `MWPSP_START_CELL=vivec__curio_manor`; `hlaalu-camonna` needs `MWPSP_START_CELL=ebonheart__grand_council_chambers`; `hlaalu-ebony-delivery`, `hlaalu-bankfraud`, `hlaalu-replacedocs` and `hlaalu-rent` need `MWPSP_START_CELL=caldera__governor_s_hall`; `hlaalu-curio` and `hlaalu-velfred` need `MWPSP_START_CELL=vivec__curio_manor`; `hlaalu-books` needs `MWPSP_START_CELL=ald_ruhn__guild_of_mages`; `hlaalu-literacy` needs `MWPSP_START_CELL=vivec__st__delyn_canal_south_one`; `hlaalu-bank`, `hlaalu-wakizashi`, `hlaalu-escort` and `hlaalu-ashebony` need `MWPSP_START_CELL=vivec__hlaalu_edryno_arethi_s_house`; `mages-mushrooms`, `mages-reports`, `mages-bowl`, `mages-flowers`, `mages-staff`, `mages-staffstart`, `mages-warlock`, `mages-warlockstart` and `mages-sabotagestart` need `MWPSP_START_CELL=balmora__guild_of_mages`; `temple-graces` and `temple-graces-complete` need `MWPSP_START_CELL=balmora__temple`; `temple-false`, `temple-maargan`, `temple-compassion` and `temple-hassour` need `MWPSP_START_CELL=ald_ruhn__temple`; `temple-heathen`, `temple-crosier`, `temple-cleaver` and `temple-hairshirt` need `MWPSP_START_CELL=ghostgate__temple`; `temple-shoes`, `temple-disease`, `temple-sanctus`, `temple-ebonymail`, `temple-ihini`, `temple-fourcorners`, `temple-foursecond`, `temple-fourfourth`, `temple-fourdone` and `temple-fourstart` need `MWPSP_START_CELL=vivec__high_fane`; `temple-gambol` needs `vivec__high_fane`; `temple-ebonystart` needs `vivec__high_fane`; `temple-lette`, `temple-kand` and `temple-galomdeus` need `MWPSP_START_CELL=molag_mar__temple`; `fighters-debt`, `fighters-debtstart`, `fighters-codebook`, `fighters-codebookstart`, `fighters-orcs`, `fighters-orcsstart`, `fighters-dura`, `fighters-durastart`, `fighters-poachers`, `fighters-poachersstart`, `fighters-agents`, `fighters-agentsstart`, `fighters-hunger`, `fighters-verethi`, `fighters-ratsstart` and `thieves-bitter` need `MWPSP_START_CELL=balmora__guild_of_fighters`; `thieves-bitterdone`, `thieves-bitterstart` and `thieves-bitterfail` need `vivec__simine_fralinie__bookseller`; `redoran-helm`, `redoran-guard` and `redoran-dalobar` need `MWPSP_START_CELL=ald_ruhn__redoran_council_entrance`; `redoran-courier` needs `MWPSP_START_CELL=ald_ruhn__redoran_council_entrance`; `fighters-rats` needs `balmora__drarayne_thelas__house`; `thieves-diamond`, `thieves-vintage`, `thieves-vintagestart`, `thieves-nerano`, `thieves-neranostart`, `thieves-overdue`, `thieves-overduestart`, `thieves-bragor`, `thieves-bragorstart` and `thieves-southwall` need `MWPSP_START_CELL=balmora__south_wall_cornerclub`; `join-mages`, `sharn-chain` and `mages-quest` need
`MWPSP_START_CELL=balmora__guild_of_mages`; `caius-chain` uses `balmora__caius_cosades__house`; `vivec-addhiranirr` needs
`vivec__st__olms_underworks`, `vivec-duvianus` `vivec__st__olms_waistworks`, `vivec-huleeya` `vivec__black_shalk_cornerclub`,
`vivec-mehra-milo` `vivec__library_of_vivec`, `zainsubani-form`/`zainsubani-gift` `ald_ruhn__ald_skar_inn`,
`caius-to-urshilaku` `balmora__caius_cosades__house`, `zabamund-tribute` `urshilaku_camp__zabamund_s_yurt`,
`sulmatuul-rite`/`sulmatuul-join` `urshilaku_camp__ashkhan_s_yurt`, `nibani-prophecies`
`urshilaku_camp__wise_woman_s_yurt`, `caius-sixthhouse` `balmora__caius_cosades__house`, `raesa-pullia`
`buckmoth_legion_fort__interior`, `dagoth-gares-dialogue` `ilunibi__soul_s_rattle`, `caius-corprus-orders` `balmora__caius_cosades__house`,
`divayth-fyr-corprus`/`divayth-fyr-potion` `tower_of_tel_fyr__hall_of_fyr`, `yagrum-boots` `corprusarium_bowels`,
`caius-promotion` `balmora__caius_cosades__house`, `milo-note` `vivec__milo_s_quarters`, `mehra-escape-scroll`
`ministry_of_truth__holding_cells`, `holamayan-prophecy` `holamayan_monastery`, `nibani-incarnate`
`urshilaku_camp__wise_woman_s_yurt`, `sulmatuul-third-trial`/`sulmatuul-third-trial-tokens`
`urshilaku_camp__ashkhan_s_yurt`, `cavern-moon-and-star` `cavern_of_the_incarnate`, `urshilaku-hortator` `urshilaku_camp__ashkhan_s_yurt`,
`zainab-nerevarine`/`zainab-bride` `zainab_camp__ashkhan_s_yurt`, `zainab-counsel` `zainab_camp__wise_woman_s_yurt`,
`ahemmusa-safe-place` `ahemmusa_camp__wise_woman_s_yurt`, `erabenimsun-wise-woman` `erabenimsun_camp__wise_woman_s_yurt`,
`han-ammu-ashkhan` `erabenimsun_camp__han_ammu_s_yurt`, `erabenimsun-seizing` `erabenimsun_camp__wise_woman_s_yurt`, `redoran-sarethi`/`redoran-hortator` `ald_ruhn__sarethi_manor`,
`redoran-arobar` `ald_ruhn__arobar_manor_bedrooms`, `redoran-llethri` `ald_ruhn__llethri_private_quarters`, `redoran-morvayn` `ald_ruhn__morvayn_quarters`,
`redoran-ramoran` `ald_ruhn__ramoran_private_quarters`, `redoran-venim` `ald_ruhn__venim_manor_private_quarters`,
`hlaalu-omani` `omani_manor`, `hlaalu-ules` `ules_manor`, `hlaalu-hortator` `vivec__curio_manor`, `hlaalu-bero` `vivec__st__olms_haunted_manor`,
`hlaalu-yngling` `vivec__st__olms_yngling_manor`,
`telvanni-aryon` `tel_vos__aryon_s_chambers`, `telvanni-baladas` `gnisis__arvs_drelen`, `telvanni-dratha` `tel_mora__upper_tower`,
`telvanni-neloth` `sadrith_mora__tel_naga_upper_tower`, `telvanni-therana` `tel_branora__upper_tower__therana_s_chamber`,
`telvanni-hortator` `tel_vos__aryon_s_chambers`, `assembly-danso` `ext_4_m13`, `assembly-saryoni` `vivec__high_fane`,
`assembly-vivec` `vivec__palace_of_vivec`, `dagoth-ur-final-questions` `dagoth_ur__facility_cavern`, `heart-equip` `akulakhan_s_chamber`, `heart-destroy` `akulakhan_s_chamber`, `endgame-destroy` `akulakhan_s_chamber`, `azura-ending` `dagoth_ur__facility_cavern`, `post-endgame-nibani`
`urshilaku_camp__wise_woman_s_yurt` (all require `out/full`):

```sh
python3 tools/test/psp_smoke.py --eboot build/psp-test/EBOOT.PBP --data out/world --only map,detect,inventory
```

Scripted input (`host0:/mwpsp-input.txt`, AUTOINPUT builds only): one step per line `<ms> [buttons...]`, plus
`nub <x> <y>`, `goto <x> <y>`, `goto npc <id>`, `face <x> <y>`, `talk <id>`, `topic <name>`, `journal <quest>`, `choice <value>`, `persuade <kind>`, `setjournal <quest>:<index>`, `equip <id>`, `global <name>`, `tap`. Buttons: `up down
left right cross circle square triangle start select l r`. A step with no buttons releases the previous press. `talk`
`talk`, `topic`, `goto npc` and `face npc` take the rest of the line as the id/name (spaces kept, e.g. `talk chargen
captain`, `face npc chargen door guard` / `topic duties`), and `topic` logs the response, history length, journal size
and gold after choosing it. Example:

```text
1000
goto -11056 -72286
30000
```

PSP cell streaming note: packages under `ms0:` use the bounded background cell worker; `host0:` test packages keep the
synchronous neighbour path because PPSSPP cannot give a worker thread a `host0:` I/O cwd (`SCE_KERNEL_ERROR_NOCWD`).
To exercise background streaming in PPSSPP, build with `MWPSP_DATA_ROOT=ms0:/PSP/GAME/MWPSP/data` and place/link the
converted package at `$root/config/ppsspp/PSP/GAME/MWPSP/data`.

Optional AUTOINPUT hooks (never release): `mwpsp-force-setup.txt` (testdrive setup subset `GIVE:<id>[:count]`, `JOURNAL:<quest>:<index>`, `JOIN:<faction>[:rank]`, `LEVEL:<n>`, `GLOBAL:<name>:<value>`, `TP:<x>:<y>:<z>[:yaw]`, `ENABLE:<id>`, `DISABLE:<id>`, `KILL:<refid>` (mark an actor dead), `GOD`, `SPELL:<id>` (learn + select if none), `SKILL:<name>:<value>` (e.g. `SKILL:alchemy:100`, persists across recompute), `AIM:<refid>` (point view at a ref box center), `ROLL:<n>` (fix the persuasion/security/pickpocket die roll), applied once the starting cell loads; lines beginning `#` ignored), `mwpsp-force-screen.txt` (`race`, `stats`, `birth`, `classcreate`,
`classlist`, `method`, `quiz`, `magic`, `map`, `dialog`, `journal`, `inventory`, `options`, `levelup`, `review`, `book`,
`scroll`, `enchant`, `spellmake`), `mwpsp-force-door.txt` (one door id per line; activates each in order after the
previous cell transition), `mwpsp-force-mapnote.txt`, `mwpsp-force-hudfx.txt`,
`mwpsp-force-play.txt`, `mwpsp-force-skipchargen.txt`, `mwpsp-force-light.txt` (equips a light item id, default
`light_com_lantern_01_128`), `mwpsp-force-worlditem.txt` (drops an iron dagger and launches an iron arrow ahead),
`mwpsp-force-save-load.txt` (writes one real save and reloads it), `mwpsp-force-trim.txt` (`<objects> <actors>` budgets;
AUTOINPUT only, runs `World::trimStreamedDefinitions` once the player is outdoors, for bounded streamed record-cache
verification), `mwpsp-force-weather.txt` (`Clear`, `Cloudy`, `Foggy`,
`Overcast`, `Rain`, `Thunderstorm`/`thunder`, `Ashstorm`/`ash`, `Blight`, `Snow`, `Blizzard`, or REGN index `0..9`;
AUTOINPUT only, forces the weather each frame for precipitation/sky captures), `mwpsp-force-hour.txt` (game hour
`0..24`, AUTOINPUT only; forces day/night for dynamic-sky captures). Audit weather runs with `--expect-weather`
(requires `weather: precipitation ...` and a loaded weather particle texture line); audit sky runs with `--expect-sky`
(requires a loaded `sky: texture tx_... loaded` line). Rain/Ashstorm and noon/midnight/Cloudy sky runs were verified
with those flags and `RENDER AUDIT: NO ISSUES FOUND`.

## Host tests

Run the relevant checks after changes; commands assume repo root. `PASS`/`NO ISSUES FOUND`/exit 0 is required.

```sh
python3 tools/test/psp_texture_profile.py
python3 tools/test/psp_asset_manifest.py
python3 tools/test/psp_map_profile.py
python3 tools/test/psp_weather_art.py
python3 -m unittest psp_render_audit_test psp_weather_art   # run in tools/test
g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/psp_guard_band.cpp -o /tmp/psp-guard && /tmp/psp-guard
g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/psp_object_budget.cpp -o /tmp/psp-object-budget && /tmp/psp-object-budget
g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/psp_effect_render.cpp -o /tmp/psp-effect && /tmp/psp-effect
g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/psp_uv_animation.cpp -o /tmp/psp-uv && /tmp/psp-uv
g++ -std=c++11 -Wall -Wextra -Werror -Itools/test/psp_input_stub -Isource \
  tools/test/psp_input_game.cpp source/psp/input_game.cpp -o /tmp/psp-input && /tmp/psp-input
g++ -std=c++11 -Wall -Wextra -Werror -DPSP -D__PSP__ -Itools/test/psp_texture/stub -Isource \
  tools/test/psp_texture_pack.cpp source/platform/psp_texture.cpp -o /tmp/psp-texpack && /tmp/psp-texpack
g++ -std=c++11 -Wall -Wextra -Werror -DPSP -D__PSP__ -Itools/test/psp_texture/stub -Isource \
  tools/test/psp_texture_import.cpp source/platform/psp_texture.cpp -o /tmp/psp-teximport && /tmp/psp-teximport
gcc -Isource -c source/extern/cjson/cJSON.c -o /tmp/mwpsp-cjson.o
g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/psp_asset_manifest.cpp \
  source/platform/asset_manifest.cpp /tmp/mwpsp-cjson.o -o /tmp/mwpsp-asset-manifest
/tmp/mwpsp-asset-manifest out/world
g++ -std=c++11 -Wall -Wextra -Werror -DPSP -I source tools/test/psp_save_replace.cpp \
  source/mwstate/savemeta.cpp -o /tmp/mwpsp-save-replace && /tmp/mwpsp-save-replace
g++ -std=c++11 -Wall -Wextra -Werror -I source tools/test/data_path_safety.cpp -lz \
  -o /tmp/mwpsp-data-path-safety && /tmp/mwpsp-data-path-safety
g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/psp_record_store.cpp \
  source/platform/record_store.cpp -lz -o /tmp/mwpsp-record-store && /tmp/mwpsp-record-store
# optional cross-language check (Python writer -> C++ reader):
python3 -c 'import sys; sys.path.insert(0,"tools/convert"); import recordstore; recordstore.write_record_store("/tmp/mwpsp-cross.mwrs", {"Iron_Dagger":{"id":"Iron_Dagger","name":"Iron Dagger"}})'
/tmp/mwpsp-record-store /tmp/mwpsp-cross.mwrs iron_dagger | grep -q 'Iron Dagger'
g++ -std=c++11 -Wall -Wextra -Werror -Isource tools/test/psp_record_cache.cpp \
  source/platform/record_cache.cpp source/platform/record_store.cpp -lz \
  -o /tmp/mwpsp-record-cache && /tmp/mwpsp-record-cache
```

Legacy checks (`tools/test/psp_collision_grid.cpp`, `psp_cell_load.cpp`, `psp_world_time.cpp`, `psp_cell_collision.py`,
`psp_collision_grid.py`, `psp_cell_profile.py`, `psp_cell_load.py`) cover shared collision/cell parsing; inspect their
file headers for exact invocation. `psp_render_audit.py` flags are listed by `--help`.

## Install on PSP and Memory Stick

Copy to `ms0:/PSP/GAME/MWPSP/`:

1. `EBOOT.PBP` (release; optionally `EBOOT-profile.PBP` for diagnostics).
2. Package contents under `data/` (`manifest.json` at `data/manifest.json`, plus `cells/`, `tex/` or `tex.pak`, `ui/`,
   `art/`, `music/`, `snd/`). Keep `data/tex.pak` beside `manifest.json` when using the packed build.
3. Preserve existing `saves/` and `logs/`; logs are `ms0:/PSP/GAME/MWPSP/logs/boot.log` and `boot.previous.log`.

Current local package is `out/world/` (616 MiB); the Memory Stick (when mounted at
`/run/media/kenzuka/disk/PSP/GAME/MWPSP/`) carries the full `out/full/` package (24,231 files, ~1.42 GiB payload) and
the EBOOTs installed on 2026-12-23 (`MEMSIZE=1`, release `065e4c…` / profile `4331fe…`; saves/logs preserved); the same EBOOTs and full `tex.pak` are also staged in `/tmp/mwpsp-psp-import/`.
The same EBOOTs and full `tex.pak` are staged in `/tmp/mwpsp-psp-import/`; the card is unmounted between runs.
The physical Memory Stick mounts at `/run/media/kenzuka/disk/`. Hardware diagnostics from a run include
`open-file probe ms0:.../manifest.json: opened N more, next error ...` (actual limit), `title music: playing`, and
`card: open failed ...` (should be absent).

- `thieves-southwallstart` needs `MWPSP_START_CELL=balmora__south_wall_cornerclub`.

- `mages-mushroomsstart` needs `MWPSP_START_CELL=balmora__guild_of_mages`.
