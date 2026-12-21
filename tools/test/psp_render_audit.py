#!/usr/bin/env python3
"""Audit a converted MWPSP package and its PPSSPP boot logs for rendering gaps.

The check is data-driven and uses no game content of its own: point it at a
locally converted package (``MW3DS_OUT``) and at the boot logs/screenshots of a
verification run.  It verifies that

  * every texture a cell names exists as a readable PTX1 file,
  * every batch's texture index and triangle indices are in range,
  * every UI atlas, font, icon page and menu/HUD texture named by game_ui.json
    is present,
  * the runtime logged no missing/failed texture, no truncation and no
    out-of-memory error, and did draw the cell,
  * the supplied screenshots are not blank.

Exit code 1 and a list of findings when anything is wrong; otherwise
``RENDER AUDIT: NO ISSUES FOUND``.
"""
import argparse
import json
import re
import struct
import sys
import zlib
from pathlib import Path

CELL_MAGIC = b"MWC1"
PTX_MAGIC = b"PTX1"

findings = []
EXPECT = set()
ALLOW_LEGACY_NEAR = False


def fail(message):
    findings.append(message)


def load_json(path):
    raw = path.read_bytes()
    if raw[:4] == b"MWZ1":
        raw = zlib.decompress(raw[8:])
    return json.loads(raw)


def texture_shard(name):
    return "%02x" % (zlib.crc32(name.encode("latin-1")) & 63)


def check_ptx(data_dir, name):
    path = data_dir / "tex" / texture_shard(name) / name
    if not path.is_file():
        fail("cell texture missing: %s" % name)
        return
    try:
        raw = path.read_bytes()
    except OSError as exc:
        fail("cell texture unreadable: %s (%s)" % (name, exc))
        return
    if len(raw) < 20 or raw[:4] != PTX_MAGIC:
        fail("cell texture is not PTX1: %s" % name)
        return
    _magic, _version, _fmt, _flags, width, height, _stride, _pad, payload = struct.unpack_from("<4sHBBHHHHI", raw, 0)
    if not (1 <= width <= 512 and 1 <= height <= 512):
        fail("cell texture has an invalid size: %s %dx%d" % (name, width, height))
    if payload > len(raw) - 20:
        fail("cell texture payload exceeds its file: %s" % name)


def audit_cell(data_dir, path):
    raw = path.read_bytes()
    if raw[:4] == b"MWZ1":
        try:
            data = zlib.decompress(raw[8:])
        except zlib.error as exc:
            fail("%s: cannot inflate cell (%s)" % (path.name, exc))
            return
    else:
        data = raw
    if len(data) < 44 or data[:4] != CELL_MAGIC:
        fail("%s: not an MWC1 cell" % path.name)
        return
    version = struct.unpack_from("<I", data, 4)[0]
    if not 1 <= version <= 11:
        fail("%s: unsupported cell version %d" % (path.name, version))
        return
    offset = 44
    if version >= 4:
        if offset + 28 > len(data):
            fail("%s: cell V4 header is truncated" % path.name)
            return
        offset += 28
    if offset + 4 > len(data):
        fail("%s: texture count is truncated" % path.name)
        return
    num_textures = struct.unpack_from("<I", data, offset)[0]
    offset += 4
    if num_textures > (len(data) - offset) // 64:
        fail("%s: texture count %d is implausible" % (path.name, num_textures))
        return
    names = []
    for _ in range(num_textures):
        names.append(data[offset:offset + 64].split(b"\0", 1)[0].decode("latin-1"))
        offset += 64
    for name in names:
        check_ptx(data_dir, name)
    if offset + 4 > len(data):
        fail("%s: static batch count is truncated" % path.name)
        return
    count = struct.unpack_from("<I", data, offset)[0]
    offset += 4
    if count > (len(data) - offset) // 84:
        fail("%s: static batch count %d is implausible" % (path.name, count))
        return
    for index in range(count):
        if offset + 84 > len(data):
            fail("%s: batch %d header is truncated" % (path.name, index))
            return
        tex, _flags, _alpha, _maxd, nv, ni = struct.unpack_from("<iBBHII", data, offset)
        offset += 84
        if tex < -1 or tex >= num_textures:
            fail("%s: batch %d texture index %d is out of range" % (path.name, index, tex))
        if nv > 65536 or ni > (1 << 22):
            fail("%s: batch %d has an implausible size (%d verts, %d indices)" % (path.name, index, nv, ni))
            return
        stride = 16
        vertex_bytes = nv * stride
        index_bytes = ni * 2
        padding = (ni & 1) * 2
        if offset + vertex_bytes + index_bytes + padding > len(data):
            fail("%s: batch %d payload is truncated" % (path.name, index))
            return
        index_at = offset + vertex_bytes
        if version >= 7:
            # Indices are stored as byte planes of deltas (components/misc/planes.hpp).
            planes = data[index_at:index_at + index_bytes]
            if ni:
                low, high = planes[0:ni], planes[ni:2 * ni]
                total = 0
                for k in range(ni):
                    total = (total + low[k] + (high[k] << 8)) & 0xFFFF
                    if total >= nv:
                        fail("%s: batch %d index %d is out of range (%d >= %d)"
                             % (path.name, index, k, total, nv))
                        break
        else:
            for k in range(ni):
                value = struct.unpack_from("<H", data, index_at + k * 2)[0]
                if value >= nv:
                    fail("%s: batch %d index %d is out of range (%d >= %d)"
                         % (path.name, index, k, value, nv))
                    break
        offset += vertex_bytes + index_bytes + padding


def audit_ui(data_dir):
    game_ui = data_dir / "game_ui.json"
    game = data_dir / "game.json"
    if not game_ui.is_file():
        fail("game_ui.json is missing")
        return
    ui = load_json(game_ui).get("ui") or {}
    for key in ("menu", "atlas", "font", "fonts", "icons", "textures", "key_icons", "colors"):
        if key not in ui:
            fail("game_ui.json ui is missing %s" % key)
    files = set()

    def add(entry):
        if isinstance(entry, dict) and entry.get("file"):
            files.add(entry["file"])

    for name, entry in (ui.get("textures") or {}).get("files", {}).items():
        add(entry)
    for name, entry in (ui.get("key_icons") or {}).get("files", {}).items():
        add(entry)
    for entry in (ui.get("icons") or {}).get("pages", []):
        add(entry)
    for entry in (ui.get("fonts") or {}).values():
        add(entry)
    add(ui.get("font") or {})
    add(ui.get("menu") or {})
    add(ui.get("atlas") or {})
    for name in sorted(files):
        if not (data_dir / name).is_file():
            fail("UI asset missing: %s" % name)
    if len((ui.get("textures") or {}).get("files", {})) != 130:
        fail("expected 130 menu/HUD textures, got %d"
             % len((ui.get("textures") or {}).get("files", {})))
    if len((ui.get("key_icons") or {}).get("files", {})) != 39:
        fail("expected 39 key icons, got %d"
             % len((ui.get("key_icons") or {}).get("files", {})))
    pages = (ui.get("icons") or {}).get("pages", [])
    if not pages:
        fail("no item-icon pages")
    if not (ui.get("icons") or {}).get("page"):
        fail("item-icon atlas page is not named")
    if set((ui.get("fonts") or {})) != {"magic", "gothic", "gothic_big", "daedric"}:
        fail("UI font set is not magic/gothic/gothic_big/daedric")
    if len(ui.get("colors") or {}) != 18:
        fail("expected 18 [Font Color] entries, got %d" % len(ui.get("colors") or {}))
    if len((ui.get("menu") or {}).get("pieces", {})) != 7:
        fail("menu atlas does not have 7 pieces")
    if len((ui.get("atlas") or {}).get("pieces", {})) < 32:
        fail("frame atlas has fewer than 32 pieces")


LOG_FAILURES = [
    (re.compile(r"missing texture", re.I), "missing texture"),
    (re.compile(r"near texture deferred", re.I), "near texture deferred"),
    (re.compile(r"no room to read textures", re.I), "no room to read textures"),
    (re.compile(r"zfile: inflate failed", re.I), "zfile inflate failure"),
    (re.compile(r"out of memory", re.I), "out of memory"),
    (re.compile(r"(texture|cell|batch).*(truncated|invalid|failed)", re.I), "cell/texture failure"),
    (re.compile(r"ui: cannot load", re.I), "UI asset load failure"),
    (re.compile(r"weather: .*unavailable", re.I), "weather art load failure"),
    (re.compile(r"sky: texture .*unavailable", re.I), "sky art load failure"),
]
LOG_REQUIRED = [
    (re.compile(r"cell: .*\(0 missing, \d+ deferred\)"), "a cell loaded with 0 missing textures"),
    (re.compile(r"cell: .* [1-9]\d* actors"), "actor instances loaded with the cell"),
    (re.compile(r"tex: [1-9]\d* resident textures|psp renderer: cell textures ([1-9]\d*)/\1 bound"),
     "resident textures reported"),
    (re.compile(r"psp renderer diagnostic: .*draws=([1-9]\d*)"), "a rendered frame with draws"),
]


def audit_log(path):
    text = path.read_text(errors="replace")
    for line in text.splitlines():
        if "user-partition allocation" in line and "failed" in line:
            continue        # PPSSPP probing for a larger user partition before the game starts
        for pattern, label in LOG_FAILURES:
            if pattern.search(line):
                if ALLOW_LEGACY_NEAR and label == "near texture deferred":
                    continue        # (a 256-texel visual package; the PSP default 128 is still strict)
                fail("%s: %s: %s" % (path.name, label, line.strip()))
                break
    return text


def audit_log_evidence(text):
    for pattern, label in LOG_REQUIRED:
        if not pattern.search(text):
            fail("no log evidence of %s" % label)
    if "guard" in EXPECT:
        if not re.search(r"profile guard triangles per frame: checked [1-9]\d* clipped [1-9]\d* culled [1-9]", text):
            fail("no frame interval with guard clipping and culling")
        if re.search(r"(?:[1-9]\d* textures let go|tex: [1-9]\d* let go|transparent draw queue exceeded)", text):
            fail("texture loss or transparent queue overflow during guard run")
        bound = re.findall(r"psp renderer: cell textures (\d+)/(\d+) bound", text)
        if not bound or any(a != b for a, b in bound):
            fail("expected all cell textures bound throughout guard run")
    if "inventory" in EXPECT and not re.search(r"profile state: .* screen 4 ", text):
        fail("no log evidence of an open inventory screen")
    if "viewmodel" in EXPECT and not re.search(r"viewmodel draw: [1-9]\d* mesh draws", text):
        fail("no log evidence of a drawn first-person view model")
    if "animation" in EXPECT:
        timings = re.findall(r"actors [0-9]+\.[0-9]+.*deform (\d+\.\d+)", text)
        if not any(float(ms) > 0 for ms in timings):
            fail("no log evidence of actor deformation")
    if "icons" in EXPECT:
        if not re.search(r"ui: item icon page .*", text):
            fail("no item icon page was loaded")
        if not re.search(r"ui: button-word hints use PSP badges", text):
            fail("no button badges were drawn")
    if "hud" in EXPECT:
        if not re.search(r"hud: weapon .* effects [0-9]+", text):
            fail("no HUD weapon/spell/effects evidence")
        if not re.search(r"hud: cell .+", text):
            fail("no HUD cell-name evidence")
        if not re.search(r"hud: spell .* cost [0-9]+, magicka", text):
            fail("no HUD spell-cost bar evidence")
        if not re.search(r"hud: target .+ hp [0-9]+/[0-9]+", text):
            fail("no HUD target-health evidence")
        if not re.search(r"hud: breath [0-9]", text):
            fail("no HUD breath-bar evidence")
        if not re.search(r"hud: weapon charge [0-9]", text):
            fail("no HUD weapon-charge bar evidence")
    if "minimap" in EXPECT and not re.search(r"hud: minimap [0-9]+x[0-9]+ local map draws [1-9]", text):
        fail("no HUD minimap evidence")
    if "chargen" in EXPECT:
        if not re.search(r"chargen: birthsign art [A-Za-z_]+ [0-9]+x[0-9]+", text):
            fail("no birthsign constellation evidence")
        if not re.search(r"stats: attribute and skill icons from icons/k", text):
            fail("no stats attribute/skill icon evidence")
    if "book" in EXPECT and not re.search(
            r"book: art (book|scroll) [0-9]+x[0-9]+ \(ptx [0-9]+x[0-9]+\)", text):
        fail("no reading-screen art evidence")
    if "splash" in EXPECT and not re.search(r"loading: splash splash_[a-z0-9_]+ [0-9]+x[0-9]+", text):
        fail("no loading-splash evidence")
    if "door" in EXPECT:
        if not re.search(r"door: chargen door exit -> Seyda Neen", text):
            fail("no interior-to-exterior door transition evidence")
        if not re.search(r"travel: Seyda Neen in [0-9]+ ms", text):
            fail("no completed door travel evidence")
    if "fog" in EXPECT:
        if not re.search(r"(?:hud|map): fog 32x32 bilinear", text):
            fail("no smooth (bilinear) interior fog evidence")
    if "music" in EXPECT and not re.search(r"audio: music [a-z0-9_\.]+ [0-9]+ Hz", text):
        fail("no music track was opened (the reader's open handshake)")
    if "hudfx" in EXPECT:
        if not re.search(r"psp runtime: force-hudfx", text):
            fail("no HUD-effects verification run (force-hudfx)")
        if not re.search(r"hud: hit indicators [1-9][0-9]*", text):
            fail("no hit-indicator evidence")
        if not re.search(r"hud: hurt flash [0-9]", text):
            fail("no hurt-flash evidence")
    if "dialogue" in EXPECT:
        if not re.search(r"psp runtime: force-screen dialog", text):
            fail("no dialogue verification run (force-screen dialog)")
        if not re.search(r"force-dialogue: .+ ref [0-9]+", text):
            fail("no dialogue opened for the chrome capture")
        if not re.search(r"profile state: .* screen 1 .* dialogue 1 ", text):
            fail("no open dialogue screen evidence")
    if "markers" in EXPECT:
        if not re.search(r"map: note marker \"[^\"]+\" at -?[0-9.]+", text):
            fail("no Tribunal map-note evidence (the note hook never ran)")
        if not re.search(r"(?:hud|map): note markers [1-9][0-9]*", text):
            fail("no drawn Tribunal map-note marker evidence")
    if "weather" in EXPECT:
        if not re.search(r"weather: precipitation (?:Rain|Thunderstorm|Ashstorm|Blight|Snow|Blizzard) "
                         r"\(rain [0-9.]+ ash [0-9.]+ blight [0-9.]+ snow [0-9.]+ blizzard [0-9.]+\)", text):
            fail("no weather precipitation evidence")
        if not re.search(r"weather: (?:rain|ash_flake|ash_cloud|blight_cloud|rain_sheet|splash|snow_flake|blizzard_cloud) "
                         r"texture loaded", text):
            fail("no weather particle texture loaded evidence")
    if "sky" in EXPECT:
        if not re.search(r"sky: texture (?:tx_sun_05|tx_sun_flash_grey_05|tx_stars|tx_mooncircle_[a-z_]+|"
                         r"tx_masser_[a-z_]+|tx_secunda_[a-z_]+|tx_sky_[a-z]+)\.ptx loaded", text):
            fail("no dynamic sky texture loaded evidence")


def audit_screenshot(path):
    try:
        from PIL import Image
    except ImportError:
        return
    try:
        image = Image.open(path).convert("RGB")
    except Exception as exc:
        fail("%s: cannot read screenshot (%s)" % (path.name, exc))
        return
    colors = image.getcolors(maxcolors=1 << 20)
    unique = len(colors) if colors else (1 << 20)
    if unique < 500:
        fail("%s: screenshot has only %d colours" % (path.name, unique))
    if image.getbbox() is None:
        fail("%s: screenshot is blank" % path.name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", required=True, type=Path, help="converted package root")
    parser.add_argument("--log", action="append", default=[], type=Path, help="PPSSPP boot.log")
    parser.add_argument("--screenshot", action="append", default=[], type=Path, help="captured PNG")
    parser.add_argument("--expect-guard", action="store_true", help="require guard clipping, culling and full binding")
    parser.add_argument("--expect-inventory", action="store_true", help="require an open inventory in a log")
    parser.add_argument("--expect-viewmodel", action="store_true", help="require first-person mesh draws in a log")
    parser.add_argument("--expect-animation", action="store_true", help="require actor deformation in a log")
    parser.add_argument("--expect-icons", action="store_true", help="require item icon pages and button badges in a log")
    parser.add_argument("--expect-hud", action="store_true", help="require the HUD weapon/spell/effects log line")
    parser.add_argument("--expect-minimap", action="store_true", help="require the HUD minimap log line")
    parser.add_argument("--expect-chargen", action="store_true",
                        help="require the birthsign art and stats icon log lines")
    parser.add_argument("--expect-book", action="store_true",
                        help="require the open-book/scroll reading art log line")
    parser.add_argument("--expect-splash", action="store_true",
                        help="require the loading-splash log line")
    parser.add_argument("--expect-door", action="store_true",
                        help="require the office-to-Seyda-Neen door transition and travel")
    parser.add_argument("--expect-fog", action="store_true",
                        help="require the smooth 32x32 bilinear interior fog log line")
    parser.add_argument("--expect-markers", action="store_true",
                        help="require a Tribunal map note and a drawn note marker in a log")
    parser.add_argument("--expect-music", action="store_true",
                        help="require a music track opened by the reader's handshake")
    parser.add_argument("--expect-hudfx", action="store_true",
                        help="require hit-indicator and hurt-flash log lines")
    parser.add_argument("--expect-dialogue", action="store_true",
                        help="require an opened dialogue window (chrome capture)")
    parser.add_argument("--expect-weather", action="store_true",
                        help="require precipitation and loaded weather particle art in a log")
    parser.add_argument("--expect-sky", action="store_true",
                        help="require a loaded dynamic sky body/cloud texture in a log")
    parser.add_argument("--allow-legacy-near-deferral", action="store_true",
                        help="accept near-texture deferrals for a 256-texel visual package; the PSP default remains strict")
    parser.add_argument("--allow-legacy-texture-cap", action="store_true",
                        help="accept a 256-texel package for a visual run (the PSP default is 128)")
    args = parser.parse_args()
    global ALLOW_LEGACY_NEAR
    ALLOW_LEGACY_NEAR = args.allow_legacy_near_deferral
    for key in ("guard", "inventory", "viewmodel", "animation", "icons", "hud", "minimap", "chargen", "book", "splash",
                "door", "fog", "markers", "music", "hudfx", "dialogue", "weather", "sky"):
        if getattr(args, "expect_" + key):
            EXPECT.add(key)
    data_dir = args.data
    if not data_dir.is_dir():
        fail("data directory does not exist: %s" % data_dir)
    else:
        cells = sorted((data_dir / "cells").rglob("*.cel"))
        if not cells:
            fail("no .cel files under %s" % (data_dir / "cells"))
        for cell in cells:
            audit_cell(data_dir, cell)
        audit_ui(data_dir)
        manifest = data_dir / "manifest.json"
        if not manifest.is_file():
            fail("manifest.json is missing")
        else:
            info = load_json(manifest)
            if info.get("profile") != "psp":
                fail("manifest profile is not psp")
            if int(info.get("max_texture_edge", 0)) > 128:
                if args.allow_legacy_texture_cap:
                    print("note: legacy %s-texel package accepted for this visual run (PSP default is 128)"
                          % info.get("max_texture_edge"))
                else:
                    fail("manifest texture cap is %s (PSP expects <= 128)" % info.get("max_texture_edge"))
    log_texts = []
    for log in args.log:
        if not log.is_file():
            fail("log does not exist: %s" % log)
        else:
            log_texts.append(audit_log(log))
    if EXPECT and not log_texts:
        fail("requested runtime evidence requires a boot log")
    if log_texts:
        audit_log_evidence("\n".join(log_texts))
    for shot in args.screenshot:
        if not shot.is_file():
            fail("screenshot does not exist: %s" % shot)
        else:
            audit_screenshot(shot)
    if findings:
        print("RENDER AUDIT: %d issue(s)" % len(findings))
        for item in findings[:200]:
            print("  - " + item)
        return 1
    print("RENDER AUDIT: NO ISSUES FOUND")
    return 0


if __name__ == "__main__":
    sys.exit(main())
