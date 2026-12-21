# Asset format audit and PSP profile decision

## Current 3DS data format (observed)

- `tools/convert/convert_cell.py::write_cell` writes little-endian `MWC1` headers. The current cell writer emits format 10, or 11 when shared models are present. `source/mwrender/objects.cpp::cellLoad` accepts versions 1 through 11.
- Cell batches hold texture names, render flags, bounds, quantized positions/UVs and RGBA bytes, 16-bit indices, plus collision, actor and door data. Format 11 adds shared geometry placements and color sets. The converter and runtime layouts are coupled.
- `tools/convert/textures.py::TextureSet` names cell textures as `.t3x` and uses `tex3ds` for ETC1/ETC1A4 output. `source/mwrender/objects.cpp::texImportFile` loads those through `Tex3DS_TextureImportStdio` into `C3D_Tex`.
- Additional `.t3x` payloads are emitted by `worldmap.py`, `uiassets.py`, `artassets.py`, `movies.py`, and `particles.py`. Their pixel encodings include ETC, RGB565, RGBA4, LA8, and movie-frame T3X containers; filename substitution alone cannot convert them.
- Textures are sharded by CRC32 of their names (`tools/convert/textures.py::shard_dir`, `source/components/files/datapath.hpp::shardedPath`). Cell and game data refer to texture names and paths, so the profile must be selected consistently by conversion and loading.

## PSP evidence and constraint

Installed PSPSDK header `/opt/pspdev/psp/sdk/include/pspgu.h` declares `GU_PSM_5650`, `GU_PSM_4444`, `GU_PSM_8888` and `sceGuTexImage`. The installed PSPSDK OSL helper `/opt/pspdev/psp/include/oslib/drawing.h::oslRgbGet5650` confirms red in bits 0–4, green in bits 5–10, and blue in bits 11–15. PTX1 v3 follows that layout; versions 1 and 2 packed opaque red and blue in reverse and are rejected. The current 3DS ETC/T3X payload is not a PSP texture representation.

## PSP PTX1 texture foundation

`tools/convert/psptexture.py` defines a direct-color `PTX1` file for a single texture. The 20-byte little-endian header is `<4sHBBHHHHI`: magic, version, format, flags, width, height, row stride in pixels, reserved, and payload byte count. Version 3 accepts power-of-two dimensions from 1 to 512. Format 1 is PSP GU 5650 for opaque input, with red in bits 0–4, green in bits 5–10 and blue in bits 11–15; format 2 stores PSP GE ABGR4444 when any texel is translucent. Rows are linear, tightly packed, little-endian 16-bit pixels. Versions 1 and 2 are rejected because their PSP RGB565 channel order was wrong (and version 1 also had an incorrect format-2 channel order). The standalone command accepts an input image and output file; `--opaque` forces RGB565.

Set `MW3DS_PROFILE=psp` before running the level converter to select `.ptx` names, the PTX1 encoder, a 128-texel default side cap (`--max-tex`, up to 512), and a profile-specific texture cache. The 128 default is what lets a town cell's near texture set fit beside its geometry and actors; 256 leaves many textures deferred. `MW3DS_PROFILE=3ds` remains the default and keeps the existing T3X names and cache key. Cell, particle and global world-map textures use PTX1 on PSP; the PSP runtime draws the global map and its detail tiles with saved cell/place discovery overlays. UI and art assets are converted to PTX1 (`ui/` and `art/`); movies remain omitted pending a Bink decoder. The PSP reading and loading pictures (book, scroll, splash) are 256-wide indexed8 PTX1 pages to keep them small beside resident cell textures; older RGB565 pads still load through the runtime's size check. `python3 tools/test/psp_map_profile.py` checks synthetic map/detail PTX1 bounds and headers. The PTX1 encoder does not swizzle or emit mipmaps. PTX1 v3 color order has PPSSPP evidence for original actor textures and the lower hull, but full visual parity and physical PSP sampling remain unverified.

## PSP package manifest

The PSP converter emits an uncompressed root `manifest.json` with `magic: "MWPSP"`, `manifest_version: 1`, `profile: "psp"`, cell format `MWC1` and supported cell versions `[10, 11]`, texture format `PTX1` and version `3`, the configured maximum texture edge, and audio format `SND1-PCM16`. The PSP runtime reads this file with a 512-byte bound and rejects a missing, malformed, incompatible or out-of-range manifest before loading the game database. The 3DS profile removes a stale PSP manifest from a reused output directory and retains its existing T3X path. Synthetic converter checks live in `tools/test/psp_asset_manifest.py`; runtime parser checks live in `tools/test/psp_asset_manifest.cpp`; the complete converter has emitted this manifest in a local opening-area package. Older PSP conversion output without `manifest.json` or with a different PTX1 encoding version must be regenerated.

## Audio files

The inherited sound reader accepts `SND1` mono PCM16, `SND2` IMA-ADPCM and `SND3` DSP-ADPCM. `tools/convert/level.py::convert_sound` emits `SND1` for `MW3DS_PROFILE=psp`, while the default 3DS profile continues to emit `SND3`. The PSP converter verifies cached PCM file length against its header before reuse. PSP profile sound payloads therefore need four times the PCM bytes of `SND3`; this trades Memory Stick/package size and cache memory for avoiding the 3DS DSP codec on the Allegrex. The PSP mixer and sound manager have bounded effects caching and a three-block streamed music path and are initialized by the EBOOT; playback and underruns remain runtime-unverified.

## Current status

`source/platform/psp_texture.cpp` reads PTX1 files for the shared cell texture cache and also exposes a bounded in-memory decoder. Both paths validate magic/version, reserved fields, dimensions, format, stride and payload size; file loads reject trailing bytes. The decoder allocates aligned storage and writes it back from the CPU cache. The PSP EBOOT requires a valid PSP package manifest before attempting to load a configured MWC1 cell and falls back to an in-memory synthetic PTX1 checker cell if package loading fails. A converted original Imperial Prison Ship mesh and actor data have run in PPSSPP with PTX1 v3; the user confirmed the lower hull, Jiub's red eyes and upright face. Texture parity elsewhere and physical PSP rendering remain unverified.

The local opening-area conversion produced a version-10 `imperial_prison_ship.cel` with 117 main batches; its largest batch has 9,583 vertices and 25,023 indices. The PSP renderer's fixed scratch array is 16,384 vertices, enough for that batch. The largest main batch among the 57 converted cells was also the ship's. This bound has not been measured across all Morrowind cells or plugin content.


## Optional packed texture archive (`tex.pak`)

`tools/convert/pack_textures.py` (and PSP level conversion) packs every `tex/**/*.ptx` into `<data>/tex.pak`, sorted by
the 64-bit FNV-1a hash of the PTX filename. Header 16 bytes: magic `MWPK`, u32 version 1, u32 entry count, u32 reserved;
entries 16 bytes each: u64 hash, u32 absolute file offset, u32 file size; payloads are complete PTX1 files aligned to 16
bytes. The runtime (`source/platform/psp_texture.cpp`) opens this once, binary-searches the index, reads the PTX header and
payload directly, and falls back to the individual `tex/<shard>/<name>.ptx` files when the pack is absent or a name is not
present. A pack must be generated from the same converted package as the rest of `data/`; older EBOOTs ignore it.
`tools/test/psp_texture_pack.cpp` and `python3 tools/convert/pack_textures.py <package>` are the host checks.
