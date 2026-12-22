# PSP asset formats and converter profile

All converted assets are generated locally from the user's legitimate Morrowind installation; none are committed.
`MW3DS_PROFILE=psp` selects this profile; unset/`3ds` keeps the inherited `.t3x`/`MWC1`/`SND3` path.

## MWC1 cells (`tools/convert/convert_cell.py`)

Little-endian `MWC1` container, zlib-compressed (`MWZ1` wrapper) for cells. Runtime accepts cell versions 1–11;
converter writes version 10, or 11 with shared-model placements. Layouts include batch geometry (texture index/name,
render flags, bounds, quantized positions/UVs, RGBA colors), 16-bit indices, collision triangles, actor placements,
doors and shared geometry/color sets. Source parsers validate magic/version/bounds/counts/indices before allocation;
malformed or truncated cells are rejected.

## PTX1 textures (`tools/convert/psptexture.py`)

Fixed 20-byte little-endian header: magic `PTX1`, `u16 version` (3), `u8 format`, `u8 flags`, `u16 width`,
`u16 height`, `u16 stride`, `u16 reserved`, `u32 payload bytes`. Dimensions are powers of two 1..512. Versions 1–2
(red/blue swapped) are rejected.

| Format | GE format | Payload |
|---|---|---|
| 1 | `GU_PSM_5650` | Opaque RGB565, little-endian, red bits 0–4, green 5–10, blue 11–15. |
| 2 | `GU_PSM_4444` | ABGR4444 nibbles, little-endian. |
| 3 (default) | `GU_PSM_T8` | Tightly packed 8-bit palette indices (`width×height`), then 16-byte-aligned 256×RGBA8888 palette (R in low byte). Fully transparent pixels use the last palette entry. |

Converter PSP default is **128-texel maximum edge** (`--max-tex`, up to 512) and format 3 (median-cut palettization);
the runtime still accepts formats 1 and 2. `python3 tools/convert/palettize.py <data>` re-encodes old 16-bit `tex/`
files in place. PTX1 files are sharded under `tex/<crc32-hex>/<name>.ptx` by filename CRC32; the loader validates
header, stride, palette bounds and payload size before allocation and rejects trailing bytes.

### Optional packed archive `tex.pak`

Built by `python3 tools/convert/pack_textures.py <data>` and automatically at the end of PSP level conversion. Layout:
16-byte header (`MWPK`, u32 version 1, u32 entry count, u32 reserved); `entryCount` sorted 16-byte entries (`u64`
FNV-1a hash of texture filename stem, `u32` absolute file offset, `u32` file size); payloads are complete PTX1 files
aligned to 16 bytes. Runtime opens the pack once, binary-searches hashes, reads headers/payloads directly, and falls
back to sharded `tex/` files when absent or missing an entry. Old EBOOTs ignore `tex.pak`.

## MWPSP manifest (`manifest.json`)

Uncompressed root JSON: `magic: "MWPSP"`, `manifest_version: 1`, `profile: "psp"`, cell format `MWC1` with supported
versions `[10, 11]`, texture format `PTX1` version `3`, configured max texture edge, audio format `SND1-PCM16`.
Runtime reads with a 512-byte bound and rejects missing, malformed, incompatible or out-of-range manifests before
loading the game database. `game.json`/`game_ui.json` contain converted ESM-derived tables (objects, actors,
dialogue, scripts, journal, weather, UI layout/texture references, fonts, icon indices). `distant.bin`, `map*.ptx`,
`art/`, `ui/`, `cells/`, `tex/`/`tex.pak`, `snd/`, `music/` accompany them.

Optional P0-A record streaming (ADR 0001): when `MW3DS_RECORD_STORE=1` during `tools/convert/level.py`, the PSP
profile additionally writes `records_objects.mwrs` and `records_actors.mwrs` (MWRS v1, zlib JSON records, CRC32,
sorted lowercase ids) and a bounded `record_store` manifest block:

```json
"record_store":{"version":1,"profile":"psp","objects":"records_objects.mwrs","actors":"records_actors.mwrs","firstperson_items":"records_fp_items.mwrs","enchantments":"records_enchantments.mwrs"}
```

Absent block keeps the legacy all-JSON loading path; present block must name safe `.mwrs` basenames, version 1 and
profile `psp`, and the runtime rejects missing/corrupt stores explicitly. Optional `firstperson_items` (absent means
the in-memory JSON items path) streams first-person item records on demand; optional `enchantments` loads enchantment
definitions when an object referencing one is materialized (absent means the JSON enchantments map stays loaded). Runtime loads object records on demand and
keeps actor records behind compact id placeholders (`ActorCollection`), materializing refs/spawn actors as needed.
`actor` JSON order is preserved as the original actor-record index. Converter splits third-person body parts into
optional `game_thirdperson.json`; old packages keep them in `game_firstperson.json` and runtime falls back to that.

## Audio (`tools/convert/level.py::convert_sound`)

PSP profile emits `SND1` mono signed 16-bit PCM (PCM16); inherited 3DS profile emits `SND3` DSP-ADPCM. `SND2`
IMA-ADPCM remains readable. Game audio mixes SND1 effects/music through the PSP mixer; long music tracks stream.

## UI, art and world assets

`artassets.py`, `uiassets.py`, `worldmap.py`, `firstperson.py`, `sky_bodies` and `weather_art` emit PTX1/JSON for:
four fonts (Magic Cards, Century Gothic regular/big, Daedric), 39 frame 9-slice pieces, 7+ button sets, 130 menu/HUD
textures, 737 item icons, 39 attribute/skill/HUD icons, title logo, book/scroll pictures (35 `bookart/`), 11 loading
splashes, 21 level-up pictures, 13 birthsign constellations, sneak eye, world map base/detail tiles, sky bodies
(`tx_sun_05`, `tx_sun_flash_grey_05`, `tx_masser_*`, `tx_secunda_*`, `tx_mooncircle_*`, `tx_stars*`), weather clouds
and precipitation art. The PSP conversion profile emits weather particle art automatically under `art/weather/`:
`rain.ptx`, `ash_flake.ptx`, `ash_cloud.ptx`, `blight_cloud.ptx`, `rain_sheet.ptx` (128×256 RGBA4444, 65,556 B) and
`splash.ptx`; Bloodmoon adds `snow_flake.ptx` and `blizzard_cloud.ptx` when enabled. `python3 tools/convert/artassets.py
--weather` regenerates them into an existing package (with `MW3DS_PROFILE=psp MW3DS_OUT=<package>`). Bink movies remain
unconverted (explicit unavailable). Source conversion keys are documented in `tools/convert/level.py` and
`docs/psp/BUILD.md`.

## Current status / open format work

Default package `out/world` (167 cells, 2,619 textures, `tex.pak` 29,500,576 bytes, six weather particle PTX1 files)
passes `psp_render_audit.py` with no issues. Open: full-world cell/object/NPC conversion scope, optional Bloodmoon
snow/blizzard + werewolf art conversion/testing, caustic art wiring, and movie decoding if pursued. No format change
may silently disable gameplay, theft/quest rules, or asset validation.
