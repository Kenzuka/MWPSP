"""Asset-free PSP smoke scenario matrix for a verification EBOOT and a local converted package.

Builds no game data: pass --eboot (an AUTOINPUT verification build) and --data (a local converted package, read-only via
psp_runner). Each scenario opens a screen/hook and checks the boot.log markers; no copyrighted files are copied or
committed. Example:

  python3 tools/test/psp_smoke.py --eboot build/psp-test/EBOOT.PBP --data out/world --only map,detect,inventory

Add --keep-log DIR to retain each boot.log for inspection.
"""
import argparse
from pathlib import Path
import sys

import psp_runner

ROOT = Path(__file__).resolve().parents[2]

# name, hooks (name=value), input text, log expectations
SCENARIOS = {
    "inventory": (
        [("screen", "inventory")],
        None,
        [r"force-screen inventory", r"frames/s \d+;"],
    ),
    "stats": (
        [("screen", "stats")],
        None,
        [r"force-screen stats", r"frames/s \d+;"],
    ),
    "journal": (
        [("screen", "journal")],
        None,
        [r"force-screen journal", r"frames/s \d+;"],
    ),
    "options": (
        [("screen", "options")],
        None,
        [r"force-screen options", r"frames/s \d+;"],
    ),
    "map": (
        [("screen", "map"), ("mapnote", "Smoke note")],
        None,
        [r"force-screen map", r"map: original note marker", r"map: note markers \d+"],
    ),
    "map-zoom": (
        [("screen", "map")],
        "1200\n80 r\n600\n",
        [r"force-screen map", r"map: compass chrome", r"frames/s \d+;"],
    ),
    "detect": (
        [("screen", "map"), ("detect", "all 100")],
        None,
        [r"force-screen map", r"psp runtime: force-detect creature",
         r"map: detected markers \d+"],
    ),
    "detect-hud": (
        [("detect", "all 100")],
        None,
        [r"psp runtime: force-detect creature", r"psp runtime: force-detect magic",
         r"psp runtime: force-detect key",
         r"map: detected markers \d+ \(hud minimap:", r"frames/s \d+;"],
    ),
    "dialogue": (
        [("screen", "dialog")],
        None,
        [r"force-screen dialog", r"frames/s \d+;"],
    ),
    "dialogue-topic": (
        [("screen", "dialog")],
        "600\n80 down\n200\n80 cross\n800\n80 cross\n30000\n",
        [r"force-dialogue", r"(?s)dialogue: \[.*dialogue: \[", r"dialog: parchment history page",
         r"frames/s \d+;"],
    ),
    "worlditem": (
        [("worlditem", "")],
        None,
        [r"psp runtime: force-worlditem", r"viewmodel: preloaded 2 common item pieces",
         r"projectile: (additive glow fallback|modelled bolt)", r"frames/s \d+;"],
    ),
    "opening-duties": (
        [],
        "600\ntalk chargen captain\n800\ntopic duties\n30000\n",
        [r"autoinput: talk to chargen captain", r"dialogue: \[duties\]",
         r"autoinput: topic duties -> response \(history \d+, journal [1-9]\d*, gold [1-9]\d*\)",
         r"frames/s \d+;"],
    ),
    "theft-crime": (
        [],
        "600\ntalk misc_lw_platter\n800\ntalk chargen door guard\n2000\n30000\n",
        [r"pickup: misc_lw_platter x1 ref \d+ owned 1",
         r"theft: misc_lw_platter x1 from misc_lw_platter, seen by chargen door guard",
         r"notify: Crime reported\. Your bounty is 650 gold\.",
         r"crime: \+650, bounty 650",
         r"dialogue: \[\] You violated the law",
         r"frames/s \d+;"],
    ),
    "persuasion": (
        [],
        "600\nface npc chargen door guard\n1500\ntalk chargen door guard\n800\n80 cross\n800\n80 cross\n2000\n30000\n",
        [r"autoinput: facing \d+ \d+", r"autoinput: talk to chargen door guard",
         r"persuade: 0 on chargen door guard, roll \d+, (success|fail), disposition \d+ -> \d+",
         r"dialogue: \[Admire (Fail|Success)\]", r"frames/s \d+;"],
    ),
    "persuasion-intimidate": (
        [],
        "600\nface npc chargen door guard\n1500\ntalk chargen door guard\n800\n80 cross\n800\n80 down\n150\n80 cross\n2000\n30000\n",
        [r"autoinput: facing \d+ \d+", r"autoinput: talk to chargen door guard",
         r"persuade: 1 on chargen door guard, roll \d+, (success|fail), disposition \d+ -> \d+",
         r"dialogue: \[Intimidate (Fail|Success)\]", r"frames/s \d+;"],
    ),
    "persuasion-bribe": (
        [],
        "600\nface npc chargen door guard\n1500\ntalk chargen door guard\n800\n80 cross\n800\n80 down\n100\n80 down\n100\n80 down\n150\n80 cross\n2000\n30000\n",
        [r"autoinput: facing \d+ \d+", r"autoinput: talk to chargen door guard",
         r"persuade: 3 on chargen door guard, roll \d+, (success|fail), disposition \d+ -> \d+",
         r"dialogue: \[Bribe (Fail|Success)\]", r"frames/s \d+;"],
    ),
    "persuasion-taunt": (
        [],
        "600\nface npc chargen door guard\n1500\ntalk chargen door guard\n800\n80 cross\n800\n80 down\n100\n80 down\n150\n80 cross\n2000\n30000\n",
        [r"autoinput: facing \d+ \d+", r"autoinput: talk to chargen door guard",
         r"persuade: 2 on chargen door guard, roll \d+, (success|fail), disposition \d+ -> \d+",
         r"dialogue: \[Taunt (Fail|Success)\]", r"frames/s \d+;"],
    ),
    "nighteye": (
        [("nighteye", "100")],
        None,
        [r"force-nighteye magnitude 100", r"light: Night Eye ambient add 0\.70",
         r"light: actors relit \d+ meshes", r"frames/s \d+;"],
    ),
    "light": (
        [("light", "")],
        None,
        [r"force-light light_com_lantern_01_128 \(radius 128",
         r"light: carried radius 128", r"light: actors relit \d+ meshes", r"frames/s \d+;"],
    ),
    "werewolf": (
        [("werewolf", "1")],
        None,
        [r"force-werewolf on", r"werewolf: the player becomes a werewolf",
         r"werewolf: the change seen and reported", r"frames/s \d+;"],
    ),
    "combat-swing": (
        [],
        "600\n1000 cross\n500\n1000 cross\n500\n30000\n",
        [r"combat: swing hits nothing", r"frames/s \d+;"],
    ),
    "combat-hit": (
        [],
        "600\ngoto npc chargen door guard\n1000\nface npc chargen door guard\n200\n80 circle\n400\n1000 cross\n500\n1000 cross\n1500\n30000\n",
        [r"autoinput: facing 74 191", r"combat: swing at chargen door guard, chance \d+%, (hit|miss)",
         r"notify: Crime reported\. Your bounty is 40 gold\.", r"frames/s \d+;"],
    ),
    "combat-exchange": (
        [("setup", "GIVE:iron_longsword\n")],
        "600\ngoto npc mudcrab\n600\nface npc mudcrab\n200\n1000 cross\n500\n1000 cross\n500\n1000 cross\n500\n1000 cross\n500\n1000 cross\n500\n1000 cross\n500\n1000 cross\n500\n10000\n",
        [r"psp runtime: setup gave iron longsword x1 \(equipped\)",
         r"autoinput: facing", r"combat: swing at mudcrab, chance \d+%, (hit|glance|crit)",
         r"combat: player hits mudcrab for [0-9.]+",
         r"combat: mudcrab hits the player for [0-9.]+", r"frames/s \d+;"],
    ),
    "message-long": (
        [("message", "")],
        None,
        [r"force-message long", r"frames/s \d+;"],
    ),
    "message-short": (
        [("message", "short")],
        None,
        [r"force-message short", r"frames/s \d+;"],
    ),
    "hudfx": (
        [("hudfx", "")],
        None,
        [r"force-hudfx: hit indicator and hurt flash on", r"frames/s \d+;"],
    ),
    "quick-keys": (
        [],
        "1400\n1500 select\n1500\n30000\n",
        [r"hud: quick key overview shown", r"frames/s \d+;"],
    ),
    "quick-key-assign": (
        [("screen", "inventory")],
        "1400\n80 select right\n1000\n80 circle\n1000\n30000\n",
        [r"notify: Quick key RIGHT: Iron Dagger", r"hud: quick key slots 1 assigned \(U R D L\)",
         r"frames/s \d+;"],
    ),
    "quick-key-empty": (
        [],
        "600\n80 right\n800\n30000\n",
        [r"notify: Quick key Right is empty\.", r"frames/s \d+;"],
    ),
    "quick-key-use": (
        [("screen", "inventory")],
        "1400\n80 select right\n1000\n80 circle\n1000\n80 right\n1000\n30000\n",
        [r"notify: Quick key RIGHT: Iron Dagger", r"notify: Iron Dagger equipped\.",
         r"frames/s \d+;"],
    ),
    "menu-pause": (
        [],
        "1000\n80 start\n1200\n30000\n",
        [r"menu: game menu opened", r"frames/s \d+;"],
    ),
    "menu-inventory": (
        [],
        "1400\n80 start\n400\n80 cross\n600\n80 circle\n600\n80 circle\n1000\n30000\n",
        [r"menu: opened screen 4 from the game menu", r"profile state: .* screen 4",
         r"profile state: .* screen 0", r"frames/s \d+;"],
    ),
    "menu-magic": (
        [],
        "1400\n80 start\n400\n80 down\n100\n80 cross\n600\n80 circle\n600\n80 circle\n1000\n30000\n",
        [r"menu: opened screen 20 from the game menu",
         r"profile state: .* screen 0", r"frames/s \d+;"],
    ),
    "menu-rest": (
        [],
        "1400\n80 start\n400\n80 down\n100\n80 down\n100\n80 down\n100\n80 down\n100\n80 down\n100\n80 cross\n600\n80 circle\n600\n30000\n",
        [r"profile state: .* screen 14", r"profile state: .* screen 0", r"frames/s \d+;"],
    ),
    "menu-options": (
        [],
        "1400\n80 start\n400\n80 right\n100\n80 down\n100\n80 down\n100\n80 down\n100\n80 cross\n600\n80 circle\n600\n80 circle\n1000\n30000\n",
        [r"menu: game action 4 \(enabled\)", r"profile state: .* screen 33",
         r"profile state: .* screen 0", r"frames/s \d+;"],
    ),
    "menu-map": (
        [],
        "1400\n80 start\n400\n80 down\n100\n80 down\n100\n80 down\n100\n80 cross\n600\n80 circle\n600\n80 circle\n1000\n30000\n",
        [r"menu: game action 10 \(enabled\)", r"menu: opened screen 19 from the game menu",
         r"profile state: .* screen 19", r"profile state: .* screen 0", r"frames/s \d+;"],
    ),
    "menu-stats": (
        [],
        "1400\n80 start\n400\n80 down\n100\n80 down\n100\n80 down\n100\n80 down\n100\n80 cross\n600\n80 circle\n600\n80 circle\n1000\n30000\n",
        [r"menu: opened screen 6 from the game menu", r"profile state: .* screen 6",
         r"profile state: .* screen 0", r"frames/s \d+;"],
    ),
    "menu-save": (
        [],
        "1400\n80 start\n400\n80 right\n100\n80 down\n100\n80 cross\n400\n80 right\n100\n80 cross\n1500\n30000\n",
        [r"menu: game action 2 \(enabled\)", r"menu: saved .*save_001\.json", r"frames/s \d+;"],
    ),
    "menu-load": (
        [],
        "1400\n80 start\n400\n80 right\n100\n80 down\n100\n80 cross\n400\n80 right\n100\n80 cross\n1200\n80 down\n150\n80 cross\n700\n80 cross\n2200\n30000\n",
        [r"menu: saved .*save_001\.json", r"menu: game action 3 \(enabled\)", r"save: loaded .*save_001\.json, Seyda Neen, Census and Excise Office", r"loading: start finished", r"frames/s \d+;"],
    ),
    "race": (
        [("screen", "race")],
        None,
        [r"force-screen race", r"frames/s \d+;"],
    ),
    "birth": (
        [("screen", "birth")],
        None,
        [r"force-screen birth", r"frames/s \d+;"],
    ),
    "classcreate": (
        [("screen", "classcreate")],
        None,
        [r"force-screen classcreate", r"frames/s \d+;"],
    ),
    "classlist": (
        [("screen", "classlist")],
        None,
        [r"force-screen classlist", r"frames/s \d+;"],
    ),
    "method": (
        [("screen", "method")],
        None,
        [r"force-screen method", r"frames/s \d+;"],
    ),
    "quiz": (
        [("screen", "quiz")],
        None,
        [r"force-screen quiz", r"frames/s \d+;"],
    ),
    "review": (
        [("screen", "review")],
        None,
        [r"force-screen review", r"frames/s \d+;"],
    ),
    "spellmake": (
        [("screen", "spellmake")],
        None,
        [r"force-screen spellmake", r"frames/s \d+;"],
    ),
    "enchant": (
        [("screen", "enchant")],
        None,
        [r"force-screen enchant", r"frames/s \d+;"],
    ),
    "door-travel": (
        [("door", "chargen door exit")],
        None,
        [r"force-door: activating chargen door exit",
         r"world: entered Seyda Neen", r"frames/s \d+;"],
    ),
    "save-load": (
        [("save-load", "")],
        None,
        [r"force-save-load armed", r"menu: saved .*save_\d+\.json",
         r"save: loaded .*save_\d+\.json, Seyda Neen, Census and Excise Office",
         r"frames/s \d+;"],
    ),
    "barter": (
        [],
        "600\ntalk arrille\n800\n80 down\n200\n80 cross\n1200\n80 cross\n600\n80 triangle\n1200\n30000\n",
        [r"autoinput: talk to arrille",
         r"barter: deal of \d+ lines, the player (pays|gets) \d+",
         r"frames/s \d+;"],
    ),
    "barter-sell": (
        [],
        "600\ntalk arrille\n800\n80 down\n150\n80 cross\n1000\n80 l\n500\n80 cross\n500\n80 triangle\n1200\n30000\n",
        [r"autoinput: talk to arrille", r"barter: deal of 1 lines, the player gets 1 \(balance 1\)",
         r"frames/s \d+;"],
    ),
    "full-balmora": (
        [],
        None,
        [r"world: outside in Balmora", r"cell: ext_m2_m2\.cel: .*\(0 missing, 0 deferred\)", r"frames/s \d+;"],
    ),
    "full-sadrith-mora": (
        [],
        None,
        [r"world: outside in Sadrith Mora", r"cell: ext_17_4\.cel: .*\(0 missing, 0 deferred\)", r"frames/s \d+;"],
    ),
    "full-vivec-exterior": (
        [],
        None,
        [r"world: outside in Vivec, Foreign Quarter", r"cell: ext_3_m10\.cel: .*\(0 missing, 0 deferred\)", r"frames/s \d+;"],
    ),
    "full-ald-ruhn": (
        [],
        None,
        [r"world: outside in Ald-ruhn", r"cell: ext_m2_6\.cel: .*\(0 missing, 0 deferred\)", r"frames/s \d+;"],
    ),
    "full-exterior-save-load": (
        [("save-load", "")],
        None,
        [r"force-save-load armed", r"save: loaded .*Seyda Neen",
         r"world: outside in Seyda Neen \(2 cells loaded\)", r"frames/s \d+;",
         # The loading splash itself reports frames/s before the first post-load update.
         r"world: game data kept[\s\S]*?cell: ext_m2_m10\.cel: .*\(0 missing, 0 deferred\)"
         r"[\s\S]*?cell: ext_m2_m9\.cel: .*\(0 missing, 0 deferred\)"
         r"[\s\S]*?world: outside in Seyda Neen \(2 cells loaded\)[\s\S]*?save: loaded .*Seyda Neen"
         r"[\s\S]*?cellmem: Seyda Neen entered, \d+ KB linear free[\s\S]*?frames/s \d+;"],
    ),
    "full-ship-save-load": (
        [("save-load", "")],
        None,
        [r"force-save-load armed", r"save: loaded .*Imperial Prison Ship",
         r"world: entered Imperial Prison Ship", r"audio: music music_",
         r"audio: streaming loop sound_fx_envrn_", r"frames/s \d+;"],
    ),
    "full-ship-door": (
        [("door", "chargen_shipdoor")],
        None,
        [r"world: entered Imperial Prison Ship", r"world: outside in Seyda Neen",
         r"cell: ext_m2_m9\.cel: .*\(0 missing, 0 deferred\)",
         r"audio: music music_", r"audio: streaming loop sound_fx_envrn_",
         r"travel: Seyda Neen", r"playerbody: redguard male, 6 meshes",
         r"profile body: swim 0 ground 1", r"frames/s \d+;"],
    ),
    "full-ship-race": (
        [("door", "chargen_shipdoor"), ("screen", "race-after-travel")],
        None,
        [r"world: entered Imperial Prison Ship", r"world: outside in Seyda Neen",
         r"menu: open pending 1", r"playerbody: redguard male, 6 meshes",
         r"profile state: .* screen 7 ", r"frames/s \d+;"],
    ),
    "stream-trim": (
        [("door", "chargen_shipdoor"), ("trim", "0 0")],
        None,
        [r"world: entered Imperial Prison Ship", r"world: outside in Seyda Neen",
         r"psp runtime: force-trim budgets 0 objects, 0 actors", r"stream: evicted [1-9]\d* objects",
         r"cell: ext_m2_m9\.cel: .*\(0 missing, 0 deferred\)", r"frames/s \d+;"],
    ),
    "full-seyda-neen": (
        [],
        None,
        [r"world: outside in Seyda Neen \(2 cells loaded\)", r"cell: ext_m2_m9\.cel: .*\(0 missing, 0 deferred\)", r"frames/s \d+;"],
    ),
    "weather-rain": (
        [("weather", "Rain")],
        None,
        [r"force-weather rain -> 4", r"weather: precipitation Rain", r"frames/s \d+;"],
    ),
    "weather-ash": (
        [("weather", "Ashstorm")],
        None,
        [r"force-weather ashstorm -> 6", r"weather: precipitation Ashstorm", r"frames/s \d+;"],
    ),
    "weather-thunder": (
        [("weather", "Thunderstorm")],
        None,
        [r"force-weather thunderstorm -> 5", r"sky: texture tx_sky_thunder\.ptx loaded",
         r"weather: precipitation Thunderstorm", r"frames/s \d+;"],
    ),
    "walkto": (
        [],
        "600\ngoto -11800 -20207\n4000\n30000\n",
        [r"autoinput: goto -11800 -20207", r"autoinput: arrived -\d+ -\d+ \(was \d+ units away\)",
         r"frames/s \d+;"],
    ),
    "sky-noon": (
        [("hour", "12"), ("weather", "Clear")],
        None,
        [r"force-hour 12\.00", r"force-weather clear -> 0",
         r"sky: texture tx_sky_clear\.ptx loaded", r"frames/s \d+;"],
    ),
    "sky-midnight": (
        [("hour", "0"), ("weather", "Clear")],
        None,
        [r"force-hour 0\.00", r"sky: texture tx_stars\.ptx loaded",
         r"sky: texture tx_sky_clear\.ptx loaded", r"frames/s \d+;"],
    ),
    "sky-cloudy": (
        [("hour", "12"), ("weather", "Cloudy")],
        None,
        [r"force-weather cloudy -> 1", r"sky: texture tx_sky_cloudy\.ptx loaded",
         r"frames/s \d+;"],
    ),
    "caius-orders": (
        [],
        "600\ntalk caius cosades\n1000\ntopic orders\n1000\n30000\n",
        [r"autoinput: talk to caius cosades", r"dialogue: \[Orders\]",
         r"autoinput: topic orders -> response \(history \d+, journal \d+, gold \d+\)",
         r"frames/s \d+;"],
    ),
    "caius-chain": (
        [("setup", "JOURNAL:A1_1_FindSpymaster:10\nGIVE:bk_a1_1_caiuspackage\n")],
        "600\ntalk caius cosades\n800\ntopic report to caius cosades\n800\n80 cross\n800\n80 cross\n1000\njournal A1_1_FindSpymaster\n800\ntopic orders\n1000\njournal A1_1_FindSpymaster\n600\njournal A1_2_AntabolisInformant\n800\ntopic orders\n1000\n80 cross\n1200\njournal A1_2_AntabolisInformant\n30000\n",
        [r"psp runtime: setup journal A1_1_FindSpymaster = 10",
         r"psp runtime: setup gave bk_a1_1_caiuspackage x1",
         r"autoinput: talk to caius cosades", r"dialogue: \[Report to Caius Cosades\]",
         r"faction: joined blades", r"autoinput: journal A1_1_FindSpymaster = 14",
         r"autoinput: topic orders -> response \(history \d+, journal \d+, gold 300\)",
         r"autoinput: journal A1_1_FindSpymaster = 18 \(finished\)",
         r"dialogue: \[Orders\] Ready for orders\? Good\. Go talk to Hasphat Antabolis",
         r"autoinput: journal A1_2_AntabolisInformant = 1", r"frames/s \d+;"],
    ),
    "sharn-chain": (
        [("setup", "LEVEL:5\nJOURNAL:A1_1_FindSpymaster:22\nJOURNAL:A1_2_AntabolisInformant:20\nJOIN:blades:0\nGIVE:iron_longsword\nGIVE:Gold_001:3000\nJOURNAL:A1_4_MuzgobInformant:1\nGIVE:misc_skull_llevule\n")],
        "600\ntalk sharn gra-muzgob\n800\ntopic errand\n1000\njournal A1_4_MuzgobInformant\n800\ntopic errand\n1200\njournal A1_4_MuzgobInformant\n800\ntopic Nerevarine cult\n1200\njournal A1_4_MuzgobInformant\n30000\n",
        [r"psp runtime: setup level 5", r"psp runtime: setup journal A1_4_MuzgobInformant = 1",
         r"psp runtime: setup joined blades at rank 0", r"psp runtime: setup gave misc_Skull_Llevule x1",
         r"autoinput: talk to sharn gra-muzgob", r"dialogue: \[Errand\]",
         r"notify: Skull of Llevule Andrano has been removed from your inventory\.",
         r"autoinput: journal A1_4_MuzgobInformant = 10",
         r"autoinput: journal A1_4_MuzgobInformant = 15",
         r"dialogue: \[Nerevarine cult\]",
         r"notify: Nerevarine cult notes has been added to your inventory\.",
         r"autoinput: journal A1_4_MuzgobInformant = 20", r"frames/s \d+;"],
    ),
    "vivec-addhiranirr": (
        [("setup", "JOURNAL:A1_V_VivecInformants:1\nJOURNAL:A1_6_AddhiranirrInformant:15\n")],
        "600\ntalk addhiranirr\n800\ntopic Census and Excise agent\n1000\njournal A1_6_AddhiranirrInformant\n800\ntopic Sixth House cult\n1200\njournal A1_6_AddhiranirrInformant\n30000\n",
        [r"psp runtime: setup journal A1_6_AddhiranirrInformant = 15",
         r"autoinput: talk to addhiranirr",
         r"dialogue: \[Census and Excise agent\] Really\? You have made the agent go away\?",
         r"autoinput: journal A1_6_AddhiranirrInformant = 30",
         r"dialogue: \[Sixth House cult\] This Addhiranirr knows about",
         r"notify: Your journal has been updated\.",
         r"autoinput: journal A1_6_AddhiranirrInformant = 45 \(finished\)", r"frames/s \d+;"],
    ),
    "vivec-duvianus": (
        [("setup", "JOURNAL:A1_V_VivecInformants:1\nJOURNAL:A1_6_AddhiranirrInformant:12\n")],
        "600\ntalk duvianus platorius\n800\ntopic Addhiranirr\n1000\n80 cross\n1200\njournal A1_6_AddhiranirrInformant\n30000\n",
        [r"psp runtime: setup journal A1_6_AddhiranirrInformant = 12",
         r"autoinput: talk to duvianus platorius",
         r"dialogue: \[Addhiranirr\] Yes\. Her name is Addhiranirr",
         r"autoinput: topic Addhiranirr -> response \(history \d+, journal \d+, gold \d+\)",
         r"notify: Your journal has been updated\.",
         r"autoinput: journal A1_6_AddhiranirrInformant = 15", r"frames/s \d+;"],
    ),
    "vivec-huleeya": (
        [("setup", "JOURNAL:A1_V_VivecInformants:1\n")],
        "600\ntalk huleeya\n800\ntopic friend's bookstore\n1000\njournal A1_7HuleeyaInformant\n800\ntopic troublesome fools\n1200\njournal A1_7HuleeyaInformant\n30000\n",
        [r"psp runtime: setup journal A1_V_VivecInformants = 1",
         r"autoinput: talk to huleeya",
         r"dialogue: \[friend's bookstore\] My friend, Jobasha the Khajiit",
         r"autoinput: journal A1_7HuleeyaInformant = 1",
         r"dialogue: \[troublesome fools\] The sight of a free Argonian",
         r"notify: Your journal has been updated\.",
         r"autoinput: journal A1_7HuleeyaInformant = 2", r"frames/s \d+;"],
    ),
    "vivec-mehra-milo": (
        [("setup", "JOURNAL:A1_V_VivecInformants:1\n")],
        "600\ntalk mehra milo\n800\njournal A1_10_MehraMilo\n80 circle\n600\ngoto 80 885\n15000\ntalk mehra milo\n1200\njournal A1_10_MehraMilo\n800\ntopic Progress of Truth\n1000\njournal A1_10_MehraMilo\n800\ntopic Nerevarine cult\n1200\njournal A1_10_MehraMilo\n1000\n",
        [r"psp runtime: setup journal A1_V_VivecInformants = 1",
         r"autoinput: talk to mehra milo", r"notify: Your journal has been updated\.",
         r"autoinput: journal A1_10_MehraMilo = 10", r"autoinput: arrived",
         r"ai: mehra milo package 1 done at", r"dialogue: \[\] Go ahead\.",
         r"autoinput: journal A1_10_MehraMilo = 20",
         r"dialogue: \[Progress of Truth\] This book lists the disputes",
         r"autoinput: journal A1_10_MehraMilo = 30",
         r"dialogue: \[Nerevarine cult\] The Temple worships Nerevar",
         r"autoinput: journal A1_10_MehraMilo = 50 \(finished\)", r"frames/s \d+;"],
    ),
    "zainsubani-form": (
        [("setup", "JOURNAL:A1_11_ZainsubaniInformant:1\n")],
        "600\ntalk hassour zainsubani\n800\ntopic thoughtful gift\n1000\njournal A1_11_ZainsubaniInformant\n1000\n",
        [r"psp runtime: setup journal A1_11_ZainsubaniInformant = 1",
         r"autoinput: talk to hassour zainsubani",
         r"dialogue: \[thoughtful gift\] Yes\. A gift that shows you have taken the care",
         r"autoinput: topic thoughtful gift -> response",
         r"notify: Your journal has been updated\.",
         r"autoinput: journal A1_11_ZainsubaniInformant = 20", r"frames/s \d+;"],
    ),
    "zainsubani-gift": (
        [("setup", "JOURNAL:A1_11_ZainsubaniInformant:20\nGIVE:bk_ashland_hymns\n")],
        "600\ntalk hassour zainsubani\n800\ntopic thoughtful gift\n1000\njournal A1_11_ZainsubaniInformant\n800\ntopic Ashlanders\n1200\njournal A1_11_ZainsubaniInformant\n1000\n",
        [r"psp runtime: setup journal A1_11_ZainsubaniInformant = 20",
         r"psp runtime: setup gave bk_Ashland_Hymns x1",
         r"autoinput: talk to hassour zainsubani",
         r"dialogue: \[thoughtful gift\] This is a gift for me\?",
         r"notify: Ashland Hymns has been removed from your inventory\.",
         r"autoinput: journal A1_11_ZainsubaniInformant = 31",
         r"dialogue: \[Ashlanders\] There is too much to tell",
         r"notify: Zainsubani's Notes has been added to your inventory\.",
         r"autoinput: journal A1_11_ZainsubaniInformant = 50 \(finished\)", r"frames/s \d+;"],
    ),
    "caius-to-urshilaku": (
        [("setup", "JOURNAL:A1_1_FindSpymaster:22\nJOURNAL:A1_2_AntabolisInformant:20\nJOURNAL:A1_4_MuzgobInformant:55\nJOURNAL:A1_6_AddhiranirrInformant:45\nJOURNAL:A1_7HuleeyaInformant:50\nJOURNAL:A1_10_MehraMilo:50\nJOURNAL:A1_V_VivecInformants:50\nJOURNAL:A1_11_ZainsubaniInformant:50\nJOURNAL:A1_Dreams:1\nJOIN:blades:1\n")],
        "600\ntalk caius cosades\n800\ntopic orders\n1000\njournal A1_11_ZainsubaniInformant\n800\nchoice 1\n800\nchoice 2\n800\nchoice 3\n1200\njournal A2_1_MeetSulMatuul\n1000\n",
        [r"psp runtime: setup journal A1_11_ZainsubaniInformant = 50",
         r"psp runtime: setup joined blades at rank 1",
         r"autoinput: talk to caius cosades",
         r"dialogue: \[Orders\] Thanks for your report\. But keep Zainsubani's notes",
         r"autoinput: journal A1_11_ZainsubaniInformant = 50 \(finished\)",
         r"autoinput: choice value 1 \(Continue\)",
         r"autoinput: choice value 2 \(Continue\)",
         r"autoinput: choice value 3 \(Continue\)",
         r"dialogue: \[\] So\. Zainsubani says Sul-Matuul and Nibani Maesa",
         r"faction: blades rank 2",
         r"notify: 200 Gold has been added to your inventory\.",
         r"notify: decoded package has been added to your inventory\.",
         r"autoinput: journal A2_1_MeetSulMatuul = 1", r"frames/s \d+;"],
    ),
    "zabamund-tribute": (
        [("setup", "JOURNAL:A2_1_MeetSulMatuul:1\nGIVE:Gold_001:1000\n")],
        "600\ntalk zabamund\n800\ntopic Nerevarine prophecies\n1000\nchoice 4\n1200\njournal A2_1_MeetSulMatuul\n1000\n",
        [r"psp runtime: setup journal A2_1_MeetSulMatuul = 1",
         r"psp runtime: setup gave Gold_001 x1000",
         r"autoinput: talk to zabamund",
         r"dialogue: \[Nerevarine prophecies\] The Nerevarine Prophecies are not for outlanders",
         r"autoinput: choice value 4 \(Offer to pay a tribute of 200 gold",
         r"notify: 200 Gold has been removed from your inventory\.",
         r"dialogue: \[\] Yes, a gift of 200 gold coins",
         r"autoinput: journal A2_1_MeetSulMatuul = 35", r"frames/s \d+;"],
    ),
    "sulmatuul-rite": (
        [("setup", "JOURNAL:A2_1_MeetSulMatuul:35\n")],
        "600\ntalk sul-matuul\n800\ntopic initiation rite\n1000\njournal A2_1_MeetSulMatuul\n1000\n",
        [r"psp runtime: setup journal A2_1_MeetSulMatuul = 35",
         r"autoinput: talk to sul-matuul",
         r"dialogue: \[initiation rite\] To be adopted into the tribe",
         r"notify: Your journal has been updated\.",
         r"autoinput: journal A2_1_MeetSulMatuul = 40", r"frames/s \d+;"],
    ),
    "sulmatuul-join": (
        [("setup", "JOURNAL:A2_1_MeetSulMatuul:40\nGIVE:bonebiter_bow_unique\n")],
        "600\ntalk sul-matuul\n800\ntopic initiation rite\n1000\njournal A2_1_MeetSulMatuul\n1000\n",
        [r"psp runtime: setup journal A2_1_MeetSulMatuul = 40",
         r"autoinput: talk to sul-matuul",
         r"dialogue: \[initiation rite\] This is my father's Bonebiter Bow",
         r"faction: joined ashlanders",
         r"notify: Your journal has been updated\.",
         r"autoinput: journal A2_1_MeetSulMatuul = 45", r"frames/s \d+;"],
    ),
    "nibani-prophecies": (
        [("setup", "JOURNAL:A2_1_MeetSulMatuul:45\n")],
        "600\ntalk nibani maesa\n800\ntopic aspect and uncertain parents\n1000\njournal A2_1_MeetSulMatuul\n800\ntopic the moon-and-star\n1000\njournal A2_1_MeetSulMatuul\n800\ntopic lost prophecies\n1000\njournal A2_1_MeetSulMatuul\n800\ntopic pass the test\n1200\njournal A2_1_MeetSulMatuul\n1000\n",
        [r"psp runtime: setup journal A2_1_MeetSulMatuul = 45",
         r"autoinput: talk to nibani maesa",
         r"dialogue: \[aspect and uncertain parents\] If what you say is true",
         r"autoinput: journal A2_1_MeetSulMatuul = 51",
         r"dialogue: \[the moon-and-star\] Legend says Indoril Nerevar",
         r"autoinput: journal A2_1_MeetSulMatuul = 52",
         r"dialogue: \[lost prophecies\] There are Nerevarine prophecies that have been lost",
         r"autoinput: journal A2_1_MeetSulMatuul = 56",
         r"dialogue: \[pass the test\] You are not the Nerevarine",
         r"notify: The Seven Visions has been added to your inventory\.",
         r"notify: The Stranger has been added to your inventory\.",
         r"autoinput: journal A2_1_MeetSulMatuul = 60 \(finished\)", r"frames/s \d+;"],
    ),
    "caius-sixthhouse": (
        [("setup", "JOURNAL:A1_2_AntabolisInformant:20\nJOURNAL:A1_V_VivecInformants:50\nJOURNAL:A1_11_ZainsubaniInformant:50\nJOURNAL:A2_1_MeetSulMatuul:60\nJOIN:blades:2\nGIVE:silver_longsword\nGIVE:Gold_001:3000\n")],
        "600\ntalk caius cosades\n800\ntopic orders\n1000\nchoice 1\n1000\nchoice 3\n1200\njournal A2_2_6thHouse\n800\ntopic Sixth House base\n1200\njournal A2_2_6thHouse\n1000\n",
        [r"psp runtime: setup journal A2_1_MeetSulMatuul = 60",
         r"psp runtime: setup joined blades at rank 2",
         r"autoinput: talk to caius cosades",
         r"dialogue: \[Orders\] You've spoken with Sul-Matuul and Nibani Maesa",
         r"autoinput: choice value 1 \( I'm ready for anything\.\)",
         r"autoinput: choice value 3 \(Continue\)",
         r"notify: 400 Gold has been added to your inventory\.",
         r"autoinput: journal A2_2_6thHouse = 5",
         r"dialogue: \[Sixth House base\] Champion Raesa Pullia at Fort Buckmoth",
         r"autoinput: journal A2_2_6thHouse = 7", r"frames/s \d+;"],
    ),
    "raesa-pullia": (
        [("setup", "JOURNAL:A2_2_6thHouse:7\n")],
        "600\ntalk raesa pullia\n800\ntopic Sixth House base\n1000\nchoice 1\n1200\njournal A2_2_6thHouse\n1000\n",
        [r"psp runtime: setup journal A2_2_6thHouse = 7",
         r"autoinput: talk to raesa pullia",
         r"dialogue: \[Sixth House base\] Only one trooper returned",
         r"autoinput: choice value 1 \(Continue\)",
         r"dialogue: \[\] This Dagoth Gares slew the rest of the patrol",
         r"notify: Your journal has been updated\.",
         r"autoinput: journal A2_2_6thHouse = 10", r"frames/s \d+;"],
    ),
    "dagoth-gares-dialogue": (
        [("setup", "JOURNAL:A2_2_6thHouse:10\nENABLE:dagoth gares\nTP:4159:4600:12160:0\n")],
        "600\ntalk dagoth gares\n800\ntopic Dagoth Ur\n1000\njournal A2_2_6thHouse\n800\ntopic Sixth House\n800\ntopic Sixth House servants\n800\ntopic our enemy\n800\ntopic Ilunibi shrine\n1000\njournal A2_2_6thHouse\n800\ntopic Lord's friendship\n1000\nchoice 1\n1200\njournal A2_2_6thHouse\n1000\n",
        [r"psp runtime: setup enabled dagoth gares ref \d+",
         r"psp runtime: setup tp 4159 4600 12160 yaw 0",
         r"autoinput: talk to dagoth gares",
         r"dialogue: \[Dagoth Ur\] Dagoth Ur is the Awakened Lord",
         r"autoinput: journal A2_2_6thHouse = 40",
         r"dialogue: \[Sixth House\] The Sixth House was not dead",
         r"dialogue: \[Sixth House servants\] Forgive the rude welcome",
         r"dialogue: \[our enemy\] Lord Dagoth would far rather",
         r"dialogue: \[Ilunibi shrine\] Ilunibi shrine is just a small",
         r"autoinput: journal A2_2_6thHouse = 48",
         r"dialogue: \[Lord's friendship\] Lord Dagoth gives me these words",
         r"autoinput: choice value 1 \(Continue\)",
         r"dialogue: \[\] My Lord Dagoth bids you come to Red Mountain",
         r"autoinput: journal A2_2_6thHouse = 49", r"frames/s \d+;"],
    ),
    "caius-corprus-orders": (
        [("setup", "JOURNAL:A2_1_MeetSulMatuul:60\nJOURNAL:A2_2_6thHouse:50\nJOURNAL:A2_3_CorprusCure:1\nJOIN:blades:3\nGIVE:misc_dwrv_artifact50\nGIVE:silver_longsword\nGIVE:Gold_001:3000\n")],
        "600\ntalk caius cosades\n800\ntopic Tel Fyr\n1200\njournal A2_3_CorprusCure\n1000\n",
        [r"psp runtime: setup journal A2_3_CorprusCure = 1",
         r"psp runtime: setup joined blades at rank 3",
         r"autoinput: talk to caius cosades",
         r"dialogue: \[Tel Fyr\] Tel Fyr, Divayth Fyr's tower",
         r"autoinput: journal A2_3_CorprusCure = 5", r"frames/s \d+;"],
    ),
    "divayth-fyr-corprus": (
        [("setup", "JOURNAL:A2_1_MeetSulMatuul:60\nJOURNAL:A2_2_6thHouse:50\nJOURNAL:A2_3_CorprusCure:5\nJOIN:blades:3\nGIVE:misc_dwrv_artifact50\nTP:3996:3920:14408:90\n")],
        "600\ntalk divayth fyr\n800\nchoice 1\n1200\njournal A2_3_CorprusCure\n800\ntopic corprus disease\n1200\njournal A2_3_CorprusCure\n800\nchoice 1\n800\nchoice 3\n1200\njournal A2_3_CorprusCure\n1000\n",
        [r"psp runtime: setup journal A2_3_CorprusCure = 5",
         r"psp runtime: setup tp 3996 3920 14408 yaw 90",
         r"autoinput: talk to divayth fyr",
         r"dialogue: \[\] Say\. That's an interesting Dwemer piece",
         r"autoinput: choice value 1 \(Offer the Dwemer artifact as a gift\.\)",
         r"notify: Dwemer Coherer has been removed from your inventory\.",
         r"autoinput: journal A2_3_CorprusCure = 15",
         r"dialogue: \[corprus disease\] How interesting\. Did you know that corprus",
         r"autoinput: journal A2_3_CorprusCure = 20",
         r"autoinput: choice value 1 \(Explain that you may fulfill the Nerevarine prophecies\.\)",
         r"autoinput: choice value 3 \(Continue\)",
         r"dialogue: \[\] I've got a potion\. In theory, it should cure corprus",
         r"autoinput: journal A2_3_CorprusCure = 25", r"frames/s \d+;"],
    ),
    "yagrum-boots": (
        [("setup", "JOURNAL:A2_3_CorprusCure:25\nTP:5244:2420:12184:0\n")],
        "600\ntalk yagrum bagarn\n800\ntopic Dwemer boots\n1200\njournal A2_3_CorprusCure\n1000\n",
        [r"psp runtime: setup journal A2_3_CorprusCure = 25",
         r"psp runtime: setup tp 5244 2420 12184 yaw 0",
         r"autoinput: talk to yagrum bagarn",
         r"dialogue: \[Dwemer boots\] Lord Fyr obtained these enchanted Dwemer boots",
         r"notify: Dwemer Boots of Flying has been added to your inventory\.",
         r"notify: Your journal has been updated\.",
         r"autoinput: journal A2_3_CorprusCure = 40", r"frames/s \d+;"],
    ),
    "divayth-fyr-potion": (
        [("setup", "JOURNAL:A2_1_MeetSulMatuul:60\nJOURNAL:A2_2_6thHouse:50\nJOURNAL:A2_3_CorprusCure:40\nJOIN:blades:3\nGIVE:dwemer_boots of flying\nTP:3996:3920:14408:90\n")],
        "600\ntalk divayth fyr\n800\ntopic potion\n1000\nchoice 1\n800\nchoice 4\n800\nchoice 5\n1200\njournal A2_3_CorprusCure\n1000\n",
        [r"psp runtime: setup journal A2_3_CorprusCure = 40",
         r"psp runtime: setup gave dwemer_boots of flying x1 \(equipped\)",
         r"autoinput: talk to divayth fyr",
         r"dialogue: \[potion\] The boots first, please",
         r"notify: Dwemer Boots of Flying has been removed from your inventory\.",
         r"autoinput: choice value 1 \(Yes, give me the potion\)",
         r"autoinput: choice value 4 \(Continue\)",
         r"autoinput: choice value 5 \(Continue\)",
         r"dialogue: \[\] Remarkable\. Let me check your skin",
         r"notify: You are cured of common disease\.",
         r"notify: You are cured of blight disease\.",
         r"autoinput: journal A2_3_CorprusCure = 50 \(finished\)", r"frames/s \d+;"],
    ),
    "caius-promotion": (
        [("setup", "JOURNAL:A2_1_MeetSulMatuul:60\nJOURNAL:A2_2_6thHouse:50\nJOURNAL:A2_3_CorprusCure:50\nJOIN:blades:3\n")],
        "600\ntalk caius cosades\n800\ntopic promoted to Operative\n1200\njournal A2_4_MiloCaiusGone\n800\ntopic orders\n1200\njournal A2_4_MiloGone\n1000\n",
        [r"psp runtime: setup journal A2_3_CorprusCure = 50",
         r"psp runtime: setup joined blades at rank 3",
         r"autoinput: talk to caius cosades",
         r"dialogue: \[promoted to Operative\] That makes you the ranking Blades agent",
         r"notify: 750 Gold has been added to your inventory\.",
         r"notify: Caius' Ring has been added to your inventory\.",
         r"autoinput: journal A2_4_MiloCaiusGone = 5",
         r"dialogue: \[Orders\] Continue pursuing the Nerevarine prophecies",
         r"faction: blades rank 4",
         r"autoinput: journal A2_4_MiloGone = 1", r"frames/s \d+;"],
    ),
    "milo-note": (
        [("setup", "JOURNAL:A2_4_MiloGone:1\n")],
        "600\ntalk bk_notetoamaya\n1000\njournal A2_4_MiloGone\n300\n80 circle\n1000\n",
        [r"psp runtime: setup journal A2_4_MiloGone = 1",
         r"autoinput: talk to bk_notetoamaya", r"notify: Your journal has been updated\.",
         r"autoinput: journal A2_4_MiloGone = 10", r"frames/s \d+;"],
    ),
    "mehra-escape-scroll": (
        [("setup", "JOURNAL:A2_4_MiloGone:15\nGIVE:sc_divineintervention\nTP:-1157:-606:182:180\n")],
        "600\ntalk mehra milo\n800\ntopic Divine Intervention scrolls\n1000\nchoice 1\n1200\njournal A2_4_MiloGone\n1000\n",
        [r"psp runtime: setup journal A2_4_MiloGone = 15",
         r"psp runtime: setup tp -1157 -606 182 yaw 180",
         r"autoinput: talk to mehra milo",
         r"dialogue: \[Divine Intervention scrolls\] I'll need one Divine Intervention scroll",
         r"notify: Scroll of Divine Intervention has been removed from your inventory\.",
         r"autoinput: choice value 1 \(Continue\)",
         r"autoinput: journal A2_4_MiloGone = 20", r"frames/s \d+;"],
    ),
    "holamayan-prophecy": (
        [("setup", "JOURNAL:A2_4_MiloGone:20\nTP:21:-605:-423:0\n")],
        "600\ntalk gilvas barelo\n800\ntopic lost prophecies\n1000\nchoice 1\n1200\njournal A2_4_MiloGone\n1000\n",
        [r"psp runtime: setup journal A2_4_MiloGone = 20",
         r"psp runtime: setup tp 21 -605 -423 yaw 0",
         r"autoinput: talk to gilvas barelo",
         r"dialogue: \[lost prophecies\] I have reviewed the Apographa",
         r"autoinput: choice value 1 \(Continue\)",
         r"notify: The Lost Prophecy has been added to your inventory\.",
         r"notify: The Seven Curses has been added to your inventory\.",
         r"notify: Kagrenac's Tools has been added to your inventory\.",
         r"autoinput: journal A2_4_MiloGone = 50 \(finished\)", r"frames/s \d+;"],
    ),
    "nibani-incarnate": (
        [("setup", "JOURNAL:A2_1_MeetSulMatuul:60\nJOURNAL:A2_3_CorprusCure:50\nJOURNAL:A2_4_MiloGone:50\n")],
        "600\ntalk nibani maesa\n800\ntopic lost prophecies\n1200\njournal A2_6_Incarnate\n1000\n",
        [r"psp runtime: setup journal A2_4_MiloGone = 50",
         r"autoinput: talk to nibani maesa",
         r"dialogue: \[lost prophecies\] You have these lost prophecies\?",
         r"notify: Your journal has been updated\.",
         r"autoinput: journal A2_6_Incarnate = 1", r"frames/s \d+;"],
    ),
    "sulmatuul-third-trial": (
        [("setup", "JOURNAL:A2_6_Incarnate:5\n")],
        "600\ntalk sul-matuul\n800\ntopic Third trial\n1000\nchoice 1\n800\nchoice 2\n1200\njournal A2_6_Incarnate\n1000\n",
        [r"psp runtime: setup journal A2_6_Incarnate = 5",
         r"autoinput: talk to sul-matuul",
         r"dialogue: \[Third trial\] You have entered the path of the Nerevarine",
         r"autoinput: choice value 1 \(Continue\)",
         r"dialogue: \[\] Nearby lies Kogoruhn",
         r"autoinput: choice value 2 \(Continue\)",
         r"notify: Your journal has been updated\.",
         r"autoinput: journal A2_6_Incarnate = 10", r"frames/s \d+;"],
    ),
    "sulmatuul-third-trial-tokens": (
        [("setup", "JOURNAL:A2_6_Incarnate:10\nGIVE:misc_goblet_dagoth\nGIVE:shadow_shield\nGIVE:ingred_corprus_weepings_01\n")],
        "600\ntalk sul-matuul\n800\ntopic Third trial\n1000\nchoice 1\n800\nchoice 2\n1200\njournal A2_6_Incarnate\n1000\n",
        [r"psp runtime: setup journal A2_6_Incarnate = 10",
         r"psp runtime: setup gave ingred_corprus_weepings_01 x1",
         r"autoinput: talk to sul-matuul",
         r"dialogue: \[Third trial\] I am impressed\. These three tokens",
         r"autoinput: choice value 1 \(Continue\)",
         r"dialogue: \[\] the eye of the needle lies in the teeth of the wind",
         r"autoinput: choice value 2 \(Continue\)",
         r"faction: ashlanders rank 0",
         r"notify: Malipu-Ataman's Belt +has been added to your inventory\.",
         r"autoinput: journal A2_6_Incarnate = 15", r"frames/s \d+;"],
    ),
    "cavern-moon-and-star": (
        [("setup", "JOURNAL:A2_6_Incarnate:15\nTP:29:-1376:-102:0\n")],
        "600\ntalk moon_and_star\n1500\njournal A2_6_Incarnate\n1000\n80 circle\n1000\n",
        [r"psp runtime: setup journal A2_6_Incarnate = 15",
         r"psp runtime: setup tp 29 -1376 -102 yaw 0",
         r"autoinput: talk to moon_and_star",
         r"pickup: moon_and_star x1",
         r"notify: Your journal has been updated\.",
         r"faction: joined nerevarine",
         r"show: ghost_npc_ane teria restored",
         r"autoinput: journal A2_6_Incarnate = 50 \(finished\)", r"frames/s \d+;"],
    ),
    "join-mages": (
        [],
        "600\ntalk ranis athrys\n1000\ntopic join the Mages Guild\n1000\n80 cross\n1000\n30000\n",
        [r"autoinput: talk to ranis athrys", r"dialogue: \[join the Mages Guild\]",
         r"You are now a member of the Mages Guild", r"faction: joined mages guild",
         r"frames/s \d+;"],
    ),
    "morag-join-vivec": (
        [],
        "700\ntalk eno hlaalu\n1000\ntopic join the Morag Tong\n1000\n80 cross\n1200\n30000\n",
        [r"autoinput: talk to eno hlaalu", r"dialogue: \[join the Morag Tong\] The Morag Tong has been watching you",
         r"notify: Honorable Writ of Execution has been added to your inventory\.",
         r"faction: joined morag tong", r"frames/s \d+;"],
    ),
    "join-fighters": (
        [],
        "600\ntalk eydis fire-eye\n1000\ntopic join the Fighters Guild\n1000\n80 cross\n1000\n30000\n",
        [r"autoinput: talk to eydis fire-eye", r"dialogue: \[join the Fighters Guild\]",
         r"You are now .* Associate in the Fighters Guild", r"faction: fighters guild rank 0",
         r"frames/s \d+;"],
    ),
    "join-hlaalu": (
        [],
        "600\ntalk nileno dorvayn\n1000\ntopic join House Hlaalu\n1000\n80 cross\n1000\n30000\n",
        [r"autoinput: talk to nileno dorvayn", r"dialogue: \[join House Hlaalu\]",
         r"You are now a member of House Hlaalu", r"faction: joined hlaalu",
         r"frames/s \d+;"],
    ),
    "hlaalu-quest": (
        [],
        "600\ntalk nileno dorvayn\n1000\ntopic join House Hlaalu\n1000\n80 cross\n1000\n80 circle\n800\ntalk nileno dorvayn\n1000\ntopic alchemical formulas\n1000\n80 cross\n1000\n30000\n",
        [r"faction: joined hlaalu", r"dialogue: \[alchemical formulas\] Go to Vivec, to the shop of Aurane Frernis",
         r"notify: Your journal has been updated\.", r"autoinput: topic alchemical formulas -> response",
         r"frames/s \d+;"],
    ),
    "redoran-quest": (
        [],
        "600\ntalk neminda\n1000\ntopic join House Redoran\n1000\n80 cross\n1500\ntopic duties\n1500\ntopic hostile mudcrabs\n1500\n30000\n",
        [r"autoinput: talk to neminda", r"dialogue: \[join House Redoran\]",
         r"You are now .* in House Redoran", r"faction: joined redoran",
         r"dialogue: \[hostile mudcrabs\]", r"notify: Your journal has been updated\.",
         r"autoinput: topic hostile mudcrabs -> response \(history \d+, journal [1-9]\d*",
         r"frames/s \d+;"],
    ),
    "join-imperial-legion": (
        [],
        "600\ntalk general darius\n1000\ntopic join the Imperial Legion\n1000\n80 cross\n1000\n30000\n",
        [r"autoinput: talk to general darius", r"dialogue: \[join the Imperial Legion\]",
         r"You are now .* in the Imperial Legion", r"faction: joined imperial legion",
         r"notify: Imperial Chain Cuirass has been added to your inventory\.", r"frames/s \d+;"],
    ),
    "join-imperial-cult": (
        [],
        "600\ntalk lalatia varian\n1000\ntopic lay_member\n1000\ntopic join the Imperial Cult\n1000\n80 cross\n1200\n30000\n",
        [r"autoinput: talk to lalatia varian", r"dialogue: \[join the Imperial Cult\]",
         r"You are now a Layman in the Imperial Cult", r"faction: joined imperial cult",
         r"notify: For my Gods and Emperor has been added to your inventory\.", r"frames/s \d+;"],
    ),
    "join-telvanni": (
        [],
        "600\ntalk raven omayn\n1000\ntopic Mouth\n1000\ntopic House Telvanni\n1000\ntopic join House Telvanni\n1000\n80 cross\n1500\n80 cross\n1500\n30000\n",
        [r"autoinput: talk to raven omayn", r"dialogue: \[join House Telvanni\]",
         r"You are now a member of House Telvanni", r"faction: joined telvanni", r"frames/s \d+;"],
    ),
    "hlaalu-advancement": (
        [],
        "600\ntalk nileno dorvayn\n1000\ntopic join House Hlaalu\n1000\n80 cross\n1000\n80 circle\n800\ntalk nileno dorvayn\n1000\ntopic Advancement\n1000\n80 cross\n1000\n30000\n",
        [r"faction: joined hlaalu", r"dialogue: \[Advancement\] No one doubts your ability to handle business",
         r"autoinput: topic Advancement -> response", r"frames/s \d+;"],
    ),
    "join-temple": (
        [],
        "600\ntalk feldrelo sadri\n1000\ntopic join the Temple\n1000\n80 cross\n1000\n30000\n",
        [r"autoinput: talk to feldrelo sadri", r"dialogue: \[join the Temple\]",
         r"You are now a Layman in the Temple", r"faction: temple rank 0",
         r"frames/s \d+;"],
    ),
    "join-thieves": (
        [],
        "600\ntalk habasi\n1000\ntopic join the Thieves Guild\n1000\n80 cross\n1000\n30000\n",
        [r"autoinput: talk to habasi", r"dialogue: \[join the Thieves Guild\]",
         r"You are now a Toad in the Thieves Guild", r"faction: joined thieves guild",
         r"frames/s \d+;"],
    ),
    "morag-join": (
        [],
        "600\ntalk ethasi rilvayn\n1000\ntopic join the Morag Tong\n1000\n30000\n",
        [r"autoinput: talk to ethasi rilvayn", r"dialogue: \[join the Morag Tong\]",
         r"you must seek out Eno Hlaalu", r"autoinput: topic join the Morag Tong -> response",
         r"frames/s \d+;"],
    ),
    "mages-quest": (
        [],
        "600\ntalk ranis athrys\n1000\ntopic join the Mages Guild\n1000\n80 cross\n1000\n80 circle\n800\n"
        "talk ajira\n1000\ntopic duties\n1000\n80 cross\n1000\n30000\n",
        [r"faction: joined mages guild", r"autoinput: talk to ajira",
         r"dialogue: \[duties\] Yes, Ajira has duties for you",
         r"autoinput: topic duties -> response", r"frames/s \d+;"],
    ),
    "fighters-quest": (
        [],
        "600\ntalk eydis fire-eye\n1000\ntopic join the Fighters Guild\n1000\n80 cross\n1000\n80 circle\n800\n"
        "talk eydis fire-eye\n1000\ntopic orders\n1000\n80 cross\n1000\n30000\n",
        [r"faction: fighters guild rank 0", r"autoinput: talk to eydis fire-eye",
         r"dialogue: \[Orders\] I have a very simple contract", r"autoinput: topic orders -> response",
         r"frames/s \d+;"],
    ),
    "thieves-quest": (
        [],
        "600\ntalk habasi\n1000\ntopic join the Thieves Guild\n1000\n80 cross\n1000\n80 circle\n800\n"
        "talk habasi\n1000\ntopic jobs\n1000\n80 cross\n1000\n30000\n",
        [r"faction: joined thieves guild", r"autoinput: talk to habasi",
         r"dialogue: \[jobs\] A good friend of Habasi wants a diamond",
         r"autoinput: topic jobs -> response", r"frames/s \d+;"],
    ),
    "temple-quest": (
        [],
        "600\ntalk feldrelo sadri\n1000\ntopic join the Temple\n1000\n80 cross\n1000\n80 circle\n800\n"
        "talk feldrelo sadri\n1000\ntopic duties\n1000\n80 cross\n1000\n30000\n",
        [r"faction: temple rank 0", r"autoinput: talk to feldrelo sadri",
         r"dialogue: \[duties\] Before I give you any other duties, you should prove your faith",
         r"autoinput: topic duties -> response", r"frames/s \d+;"],
    ),
    "spell-cast": (
        [],
        "600\ntalk masalinie merian\n800\n80 down\n150\n80 cross\n1000\n80 cross\n1000\n80 circle\n800\n80 circle\n800\n80 circle\n1500\n"
        "80 start\n500\n80 down\n150\n80 cross\n600\n80 down\n150\n80 down\n150\n80 cross\n800\n80 circle\n800\n80 circle\n1500\n30000\n",
        [r"spells: bought bound dagger from masalinie merian", r"notify: Bound Dagger is ready",
         r"magic: cast bound dagger", r"frames/s \d+;"],
    ),
    "spell-shop": (
        [],
        "600\ntalk masalinie merian\n800\n80 down\n150\n80 cross\n1000\n80 cross\n1000\n80 circle\n800\n"
        "80 circle\n800\n80 circle\n1500\n30000\n",
        [r"autoinput: talk to masalinie merian", r"notify: You learned Bound Dagger\.",
         r"spells: bought .* from masalinie merian for \d+",
         r"notify: Choose a spell on the Magic screen first\.", r"frames/s \d+;"],
    ),
    "training": (
        [],
        "600\ntalk caius cosades\n800\n80 down\n150\n80 cross\n1000\n80 cross\n1000\n30000\n",
        [r"autoinput: talk to caius cosades",
         r"training: skill \d+ for \d+ gold", r"frames/s \d+;"],
    ),
    "repair-service": (
        [],
        "600\ntalk meldor\n800\n80 down\n150\n80 down\n150\n80 cross\n1000\n30000\n",
        [r"autoinput: talk to meldor", r"profile state: .* screen 25 ", r"frames/s \d+;"],
    ),
    "enchant-service": (
        [],
        "600\ntalk galbedir\n800\n80 down\n150\n80 down\n150\n80 cross\n1000\n30000\n",
        [r"autoinput: talk to galbedir", r"profile state: .* screen 31 ", r"frames/s \d+;"],
    ),
    "spellmake-service": (
        [],
        "600\ntalk estirdalin\n800\n80 down\n150\n80 down\n150\n80 cross\n1000\n30000\n",
        [r"autoinput: talk to estirdalin", r"profile state: .* screen 30 ", r"frames/s \d+;"],
    ),
    "silt-strider": (
        [],
        "600\ntalk darvame hleran\n800\n80 down\n150\n80 cross\n1000\n80 cross\n1500\n30000\n",
        [r"autoinput: talk to darvame hleran",
         r"travel: Darvame Hleran to Balmora for 15 gold",
         r"travel: Balmora in \d+ ms", r"frames/s \d+;"],
    ),
    "magic-tooltip": (
        [("screen", "magic")],
        "1400\n80 select\n1500\n",
        [r"force-screen magic", r"magic: effect tooltip"],
    ),
    "skill-tooltip": (
        [("screen", "stats")],
        "1400\n80 r\n150\n1500 select\n",
        [r"force-screen stats", r"stats: skill tooltip"],
    ),
    "options-prefs": (
        [("screen", "options")],
        "1400\n80 right\n400\n30000\n",
        [r"force-screen options", r"options: changed tab 0 row 0", r"frames/s \d+;"],
    ),
    "options-audio": (
        [("screen", "options")],
        "1400\n80 r\n150\n80 right\n400\n30000\n",
        [r"force-screen options", r"options: changed tab 1 row 0", r"frames/s \d+;"],
    ),
    "options-video": (
        [("screen", "options")],
        "1400\n80 r\n150\n80 r\n150\n80 right\n400\n",
        [r"force-screen options", r"options: changed tab 2 row 0", r"frames/s \d+;"],
    ),
    "options-controls": (
        [("screen", "options")],
        "1400\n80 r\n150\n80 r\n150\n80 r\n150\n80 right\n400\n30000\n",
        [r"force-screen options", r"options: changed tab 3 row 0", r"frames/s \d+;"],
    ),
    "options-binding": (
        [("screen", "options")],
        "1400\n80 r\n150\n80 r\n150\n80 r\n150\n80 down\n100\n80 down\n100\n80 down\n100\n80 right\n400\n30000\n",
        [r"force-screen options", r"options: changed tab 3 row 3", r"frames/s \d+;"],
    ),
    "options-reset": (
        [("screen", "options")],
        "1400\n80 r\n150\n80 r\n150\n80 r\n150\n80 square\n500\n30000\n",
        [r"force-screen options", r"options: reset tab 3", r"frames/s \d+;"],
    ),
    "options-binding-use": (
        [("screen", "options")],
        "1400\n80 r\n150\n80 r\n150\n80 r\n150\n80 down\n100\n80 down\n100\n80 down\n100\n80 right\n400\n80 circle\n800\n80 start\n800\n80 circle\n800\n30000\n",
        [r"options: changed tab 3 row 3", r"use: tap on -1 \(nothing\), controls 1", r"frames/s \d+;"],
    ),
    "book": (
        [("screen", "book bk_abcs")],
        None,
        [r"force-screen book", r"frames/s \d+;"],
    ),
    "scroll": (
        [("screen", "scroll bk_guide_to_vvardenfell")],
        None,
        [r"force-screen scroll", r"frames/s \d+;"],
    ),
    "levelup": (
        [("screen", "levelup")],
        None,
        [r"force-screen levelup", r"levelup: draw class"],
    ),
    "rest": (
        [("screen", "rest")],
        None,
        [r"force-screen rest", r"frames/s \d+;"],
    ),
    "rest-wait": (
        [("screen", "rest")],
        "1400\n80 cross\n1500\n30000\n",
        [r"force-screen rest", r"rest: 1 of 1 hours waiting", r"frames/s \d+;"],
    ),
    "rest-wait-hours": (
        [("screen", "rest")],
        "1200\n80 right\n80 cross\n1500\n30000\n",
        [r"force-screen rest", r"rest: 2 of 2 hours waiting", r"frames/s \d+;"],
    ),
    "rest-cancel": (
        [("screen", "rest")],
        "1200\n80 circle\n1000\n30000\n",
        [r"force-screen rest", r"profile state: .* screen 0 .* cell Seyda Neen, Census and Excise Office", r"frames/s \d+;"],
    ),
    "arrest": (
        [("screen", "arrest")],
        None,
        [r"force-screen arrest", r"frames/s \d+;"],
    ),
    "death": (
        [("screen", "death")],
        None,
        [r"force-screen death", r"frames/s \d+;"],
    ),
    "end": (
        [("screen", "end")],
        None,
        [r"force-screen end", r"frames/s \d+;"],
    ),
}


# Scenarios that need a different verification EBOOT start cell; omitted from the default run unless named with --only
# (the EBOOT must be built with MWPSP_START_CELL matching the scenario's cell).
LOCATION_SCENARIOS = {
    "barter": "seyda_neen__arrille_s_tradehouse",
    "barter-sell": "seyda_neen__arrille_s_tradehouse",
    "weather-rain": "exterior cell (e.g. ext_m2_m3)",
    "sky-noon": "exterior cell (e.g. ext_m2_m3)",
    "caius-orders": "balmora__caius_cosades__house",
    "caius-chain": "balmora__caius_cosades__house",
    "join-mages": "balmora__guild_of_mages",
    "sharn-chain": "balmora__guild_of_mages",
    "mages-quest": "balmora__guild_of_mages",
    "spell-cast": "balmora__guild_of_mages",
    "spell-shop": "balmora__guild_of_mages",
    "silt-strider": "ext_m2_m9",
    "combat-exchange": "ext_m2_m10",
    "training": "balmora__caius_cosades__house",
    "full-balmora": "ext_m2_m2 (requires out/full package)",
    "full-sadrith-mora": "ext_17_4 (requires out/full package)",
    "full-vivec-exterior": "ext_3_m10 (requires out/full package)",
    "full-ald-ruhn": "ext_m2_6 (requires out/full package)",
    "full-seyda-neen": "ext_m2_m10 (requires out/full package)",
    "full-ship-door": "imperial_prison_ship (requires out/full package)",
    "full-ship-race": "imperial_prison_ship (requires out/full package; ship door then race menu)",
    "stream-trim": "imperial_prison_ship (requires out/full package; ship door then bounded record-cache trim)",
    "full-ship-save-load": "imperial_prison_ship (requires out/full package; save-load hook)",
    "full-exterior-save-load": "ext_m2_m10 (requires out/full package; save-load hook)",
    "morag-join-vivec": "vivec__arena_hidden_area (requires out/full package)",
    "vivec-addhiranirr": "vivec__st__olms_underworks (requires out/full package)",
    "vivec-duvianus": "vivec__st__olms_waistworks (requires out/full package)",
    "vivec-huleeya": "vivec__black_shalk_cornerclub (requires out/full package)",
    "vivec-mehra-milo": "vivec__library_of_vivec (requires out/full package)",
    "zainsubani-form": "ald_ruhn__ald_skar_inn (requires out/full package)",
    "zainsubani-gift": "ald_ruhn__ald_skar_inn (requires out/full package)",
    "caius-to-urshilaku": "balmora__caius_cosades__house (requires out/full package)",
    "zabamund-tribute": "urshilaku_camp__zabamund_s_yurt (requires out/full package)",
    "sulmatuul-rite": "urshilaku_camp__ashkhan_s_yurt (requires out/full package)",
    "sulmatuul-join": "urshilaku_camp__ashkhan_s_yurt (requires out/full package)",
    "nibani-prophecies": "urshilaku_camp__wise_woman_s_yurt (requires out/full package)",
    "caius-sixthhouse": "balmora__caius_cosades__house (requires out/full package)",
    "raesa-pullia": "buckmoth_legion_fort__interior (requires out/full package)",
    "dagoth-gares-dialogue": "ilunibi__soul_s_rattle (requires out/full package; setup TP + ENABLE)",
    "caius-corprus-orders": "balmora__caius_cosades__house (requires out/full package)",
    "divayth-fyr-corprus": "tower_of_tel_fyr__hall_of_fyr (requires out/full package; setup TP)",
    "yagrum-boots": "corprusarium_bowels (requires out/full package; setup TP)",
    "divayth-fyr-potion": "tower_of_tel_fyr__hall_of_fyr (requires out/full package; setup TP)",
    "caius-promotion": "balmora__caius_cosades__house (requires out/full package)",
    "milo-note": "vivec__milo_s_quarters (requires out/full package)",
    "mehra-escape-scroll": "ministry_of_truth__holding_cells (requires out/full package; setup TP)",
    "holamayan-prophecy": "holamayan_monastery (requires out/full package; setup TP)",
    "nibani-incarnate": "urshilaku_camp__wise_woman_s_yurt (requires out/full package)",
    "sulmatuul-third-trial": "urshilaku_camp__ashkhan_s_yurt (requires out/full package)",
    "sulmatuul-third-trial-tokens": "urshilaku_camp__ashkhan_s_yurt (requires out/full package)",
    "cavern-moon-and-star": "cavern_of_the_incarnate (requires out/full package; setup TP)",
    "join-fighters": "balmora__guild_of_fighters",
    "fighters-quest": "balmora__guild_of_fighters",
    "join-hlaalu": "balmora__hlaalu_council_manor",
    "hlaalu-quest": "balmora__hlaalu_council_manor",
    "hlaalu-advancement": "balmora__hlaalu_council_manor",
    "redoran-quest": "ald_ruhn__redoran_council_entrance (requires out/full package)",
    "join-imperial-legion": "gnisis__madach_tradehouse (requires out/full package)",
    "join-imperial-cult": "ebonheart__imperial_chapels (requires out/full package)",
    "join-telvanni": "sadrith_mora__telvanni_council_house (requires out/full package)",
    "join-temple": "balmora__temple",
    "temple-quest": "balmora__temple",
    "join-thieves": "balmora__south_wall_cornerclub",
    "thieves-quest": "balmora__south_wall_cornerclub",
    "morag-join": "balmora__morag_tong_guild",
    "walkto": "ext_m2_m3",
    "repair-service": "balmora__meldor__armorer",
    "enchant-service": "balmora__guild_of_mages",
    "spellmake-service": "balmora__guild_of_mages",
    "weather-ash": "exterior cell (e.g. ext_m2_m3)",
    "sky-midnight": "exterior cell (e.g. ext_m2_m3)",
    "sky-cloudy": "exterior cell (e.g. ext_m2_m3)",
    "weather-thunder": "exterior cell (e.g. ext_m2_m3)",
}


def run_scenarios(eboot, data, names, timeout=20.0, log_dir=None, emulator=None, config_dir=None):
    results = []
    for name in names:
        hooks, input_text, expectations = SCENARIOS[name]
        log_out = None
        if log_dir:
            Path(log_dir).mkdir(parents=True, exist_ok=True)
            log_out = str(Path(log_dir) / f"{name}.log")
        ok, log_text, _ = psp_runner.run_ppsspp(
            eboot, data, hooks=hooks, expectations=expectations, timeout=timeout,
            emulator=emulator, log_out=log_out, input_text=input_text, config_dir=config_dir)
        missing = psp_runner.missing_expectations(log_text, expectations)
        if name == "full-exterior-save-load" and "memory: no block of" in log_text:
            missing.append("reload without allocation failures")
        if "card: open failed" in log_text:
            missing.append("card cache opened every data file")
        if "audio: music open failed" in log_text:
            missing.append("music descriptor opened")
        results.append((name, ok and not missing, missing))
    return results


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--eboot", required=True, help="AUTOINPUT verification EBOOT.PBP")
    parser.add_argument("--data", default=str(ROOT / "out/world"), help="local converted package")
    parser.add_argument("--only", help="comma-separated scenario names (default: all)")
    parser.add_argument("--timeout", type=float, default=20.0, help="per-scenario timeout in seconds")
    parser.add_argument("--keep-log", help="directory for per-scenario boot.log copies")
    parser.add_argument("--emulator", help="PPSSPPSDL/PPSSPP binary")
    parser.add_argument("--config-dir", help="directory containing ppsspp.ini")
    args = parser.parse_args(argv)
    names = [n.strip() for n in args.only.split(",")] if args.only else [
        n for n in SCENARIOS if n not in LOCATION_SCENARIOS]
    unknown = [n for n in names if n not in SCENARIOS]
    if unknown:
        print("unknown scenario(s): " + ", ".join(unknown), file=sys.stderr)
        return 2
    try:
        results = run_scenarios(args.eboot, args.data, names, args.timeout, args.keep_log,
                                args.emulator, args.config_dir)
    except (OSError, ValueError) as error:
        print(f"psp_smoke: {error}", file=sys.stderr)
        return 2
    failed = 0
    for name, ok, missing in results:
        if ok:
            print(f"PASS {name}")
        else:
            failed += 1
            print(f"FAIL {name}: missing {missing}", file=sys.stderr)
    print(f"psp_smoke: {len(results) - failed}/{len(results)} passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
