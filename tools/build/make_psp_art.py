"""Build the PSP XMB menu art from the project's own MW3DS emblem and OFL font.

Outputs (committed so an ordinary PSP build needs neither ffmpeg nor this script):
  tools/build/psp/icon0.png   144x80 still XMB icon (ICON0.PNG)
  tools/build/psp/icon1.pmf   144x80 animated XMB icon (ICON1.PMF, PSMF/H.264, version 0014)
  tools/build/psp/pic1.png    480x272 XMB background (PIC1.PNG)

Only original project art is used: icon.png (the MW3DS triangle-and-rune emblem) and Cinzel
(SIL OFL, tools/build/art/Cinzel-650.ttf). No Morrowind game art is included.

The PSMF muxer follows the public PSMF/MPEG-2 program-stream layout used by PSP firmware
(2048-byte header, 2048-byte packs, AVC stream 0xE0, random-access point records before
every IDR). H.264 encoding uses ffmpeg with libx264. Run with:
    python3 tools/build/make_psp_art.py
"""
from __future__ import annotations

import argparse
import math
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parents[2]
ART = ROOT / "tools" / "build" / "art"
OUT = ROOT / "tools" / "build" / "psp"
EMBLEM = ROOT / "icon.png"
FONT = ART / "Cinzel-650.ttf"

ICON_W, ICON_H = 144, 80
PIC_W, PIC_H = 480, 272
FPS_NUM, FPS_DEN = 30000, 1001
FRAMES = 75                 # 2.503 s loop, three GOPs with keyint 30
PACK = 2048
HEADER = 0x800
FRAME_TICKS = 3003          # 90 kHz ticks per picture at 30000/1001 fps
MUX_RATE = 25000            # 50-byte/s units -> 10 Mbit/s
SCR_LEAD = 36000            # 0.4 s before first DTS
VBV_KBIT = 375


# --------------------------------------------------------------------------------------------- image art
def stone(w: int, h: int, seed: int) -> Image.Image:
    rng = np.random.default_rng(seed)
    # layered smooth noise for a dark weathered-stone backdrop
    src = rng.random((h // 8 + 2, w // 8 + 2))
    coarse = Image.fromarray((src * 255).astype(np.uint8), "L").resize((w, h), Image.BICUBIC)
    fine = rng.normal(0, 13, (h, w))
    arr = np.asarray(coarse, dtype=np.float32) / 255.0
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    vignette = 1.0 - 0.45 * (((xx / max(1, w - 1) - 0.5) ** 2 + (yy / max(1, h - 1) - 0.5) ** 2) * 2.0)
    base = (11.0 + 18.0 * arr + fine) * np.clip(vignette, 0.4, 1.0)
    rgb = np.stack([base * 1.02, base * 0.98, base * 0.94], axis=-1)
    return Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8), "RGB")


def gold_text(text: str, font: ImageFont.FreeTypeFont, pad: int = 8) -> Image.Image:
    """Return an RGBA image of text with a warm vertical gold gradient and a dark shadow."""
    probe = Image.new("L", (1, 1))
    bbox = ImageDraw.Draw(probe).textbbox((0, 0), text, font=font)
    w, h = bbox[2] - bbox[0] + pad * 2, bbox[3] - bbox[1] + pad * 2
    mask = Image.new("L", (w, h), 0)
    ImageDraw.Draw(mask).text((pad - bbox[0], pad - bbox[1]), text, font=font, fill=255)
    yy = np.linspace(0, 1, h, dtype=np.float32)[:, None, None]
    # bright top bevel, deep amber body, cooler lower edge
    top = np.array([255, 233, 168], dtype=np.float32)[None, None, :]
    mid = np.array([222, 165, 63], dtype=np.float32)[None, None, :]
    bot = np.array([132, 76, 18], dtype=np.float32)[None, None, :]
    t = np.clip(yy * 1.25, 0, 1)
    grad = np.where(t < 0.5, top + (mid - top) * (t * 2), mid + (bot - mid) * ((t - 0.5) * 2))
    rgb = np.broadcast_to(grad, (h, w, 3)).astype(np.uint8)
    out = Image.fromarray(rgb, "RGB").convert("RGBA")
    out.putalpha(mask)
    # soft shadow beneath the lettering
    shadow = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    sh = Image.new("L", (w, h), 0)
    ImageDraw.Draw(sh).text((pad - bbox[0] + 2, pad - bbox[1] + 3), text, font=font, fill=170)
    sh = sh.filter(ImageFilter.GaussianBlur(1.4))
    shadow.putalpha(sh)
    canvas = Image.new("RGBA", (w + 4, h + 4), (0, 0, 0, 0))
    canvas.alpha_composite(shadow, (0, 0))
    canvas.alpha_composite(out, (1, 0))
    return canvas


def fit_font(text: str, max_w: int, max_h: int, start: int) -> ImageFont.FreeTypeFont:
    for size in range(start, 6, -1):
        f = ImageFont.truetype(str(FONT), size)
        b = ImageDraw.Draw(Image.new("L", (1, 1))).textbbox((0, 0), text, font=f)
        if b[2] - b[0] <= max_w and b[3] - b[1] <= max_h:
            return f
    return ImageFont.truetype(str(FONT), 6)


def emblem_rgba(size: int) -> Image.Image:
    im = Image.open(EMBLEM).convert("RGB").resize((size, size), Image.LANCZOS)
    # fade the square's border into the backdrop with a rounded vignette mask
    mask = Image.new("L", (size, size), 0)
    d = ImageDraw.Draw(mask)
    inset = max(1, size // 16)
    d.rounded_rectangle((inset, inset, size - inset, size - inset), radius=size // 8, fill=255)
    mask = mask.filter(ImageFilter.GaussianBlur(max(1.0, size / 32)))
    out = im.convert("RGBA")
    out.putalpha(mask)
    return out


def icon_base() -> tuple[Image.Image, Image.Image, Image.Image]:
    """Icon background, emblem layer and title layer, for static and animated rendering."""
    bg = stone(ICON_W, ICON_H, 0x505350).convert("RGBA")
    # soft warm halo behind the emblem
    halo = Image.new("RGBA", bg.size, (0, 0, 0, 0))
    ImageDraw.Draw(halo).ellipse((0, 6, 72, 78), fill=(118, 75, 24, 55))
    halo = halo.filter(ImageFilter.GaussianBlur(11))
    bg.alpha_composite(halo)
    emblem = emblem_rgba(64)
    emblem_layer = Image.new("RGBA", bg.size, (0, 0, 0, 0))
    emblem_layer.alpha_composite(emblem, (5, 8))
    title = gold_text("MWPSP", fit_font("MWPSP", 70, 38, 30))
    # place title to the right of the emblem, visually centred in its half
    title_layer = Image.new("RGBA", bg.size, (0, 0, 0, 0))
    title_layer.alpha_composite(title, (72 + (71 - title.width) // 2, (ICON_H - title.height) // 2))
    return bg, emblem_layer, title_layer


def make_icon0() -> Path:
    bg, emblem, title = icon_base()
    bg.alpha_composite(emblem)
    bg.alpha_composite(title)
    path = OUT / "icon0.png"
    bg.convert("RGB").save(path, optimize=True)
    return path


def make_pic1() -> Path:
    bg = stone(PIC_W, PIC_H, 0x505350).convert("RGBA")
    halo = Image.new("RGBA", bg.size, (0, 0, 0, 0))
    ImageDraw.Draw(halo).ellipse((20, 20, 230, 250), fill=(125, 78, 23, 85))
    halo = halo.filter(ImageFilter.GaussianBlur(34))
    bg.alpha_composite(halo)
    emblem = emblem_rgba(176)
    bg.alpha_composite(emblem, (36, 48))
    title = gold_text("MWPSP", fit_font("MWPSP", 255, 92, 96))
    bg.alpha_composite(title, (238 + (222 - title.width) // 2, 86 - title.height // 2))
    sub = "Morrowind on PSP"
    sub_img = gold_text(sub, fit_font(sub, 220, 30, 34))
    sub_img.putalpha(sub_img.getchannel("A").point(lambda v: int(v * 0.78)))
    bg.alpha_composite(sub_img, (238 + (222 - sub_img.width) // 2, 160 - sub_img.height // 2))
    path = OUT / "pic1.png"
    bg.convert("RGB").save(path, optimize=True)
    return path


def animation_frames():
    bg, emblem, title = icon_base()
    # gold mask for the moving highlight
    gold_mask = np.maximum(np.asarray(emblem.getchannel("A"), dtype=np.float32),
                           np.asarray(title.getchannel("A"), dtype=np.float32)) / 255.0
    for i in range(FRAMES):
        phase = 2.0 * math.pi * i / FRAMES
        frame = bg.copy()
        # gentle breathing glow around the emblem
        glow = np.asarray(emblem, dtype=np.float32)
        a = glow[..., 3:4] / 255.0
        pulse = 0.92 + 0.08 * math.sin(phase)
        glow[..., :3] = np.clip(glow[..., :3] * pulse + 26.0 * (0.5 + 0.5 * math.sin(phase)) * a, 0, 255)
        em = Image.fromarray(np.dstack([glow[..., :3], glow[..., 3:4]]).astype(np.uint8), "RGBA")
        frame.alpha_composite(em)
        frame.alpha_composite(title)
        arr = np.asarray(frame.convert("RGB"), dtype=np.float32).copy()
        # diagonal glint sweeping left-to-right and back once per loop
        sweep = 0.5 + 0.5 * math.sin(phase)
        cx = -0.35 + 1.7 * sweep
        yy, xx = np.mgrid[0:ICON_H, 0:ICON_W].astype(np.float32)
        coord = xx / ICON_W + 0.35 * (yy / ICON_H - 0.5)
        band = np.exp(-((coord - cx) / 0.085) ** 2)
        add = (band * gold_mask * 105.0)[..., None]
        arr += add * np.array([1.0, 0.86, 0.48], dtype=np.float32)
        yield np.clip(arr, 0, 255).astype(np.uint8).tobytes()


def encode_h264_es(frames: np.ndarray) -> bytes:
    cmd = [
        "ffmpeg", "-hide_banner", "-loglevel", "error", "-y",
        "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{ICON_W}x{ICON_H}",
        "-r", f"{FPS_NUM}/{FPS_DEN}", "-i", "pipe:0", "-an",
        "-c:v", "libx264", "-profile:v", "main", "-level:v", "2.1",
        "-pix_fmt", "yuv420p", "-b:v", "360k",
        "-x264-params",
        "ref=1:bframes=0:weightp=0:cabac=1:8x8dct=0:slices=1:keyint=30:min-keyint=15:"
        "aud=1:repeat-headers=1:nal-hrd=vbr:pic-struct=1:force-cfr=1:"
        f"vbv-maxrate=720:vbv-bufsize={VBV_KBIT}:threads=1",
        "-f", "h264", "pipe:1",
    ]
    done = subprocess.run(cmd, input=frames.tobytes(), capture_output=True)
    if done.returncode != 0:
        raise SystemExit(f"ffmpeg H.264 encode failed: {done.stderr.decode('utf-8', 'replace')}")
    return done.stdout


# --------------------------------------------------------------------------------------------- PSMF muxer
class BitReader:
    def __init__(self, data: bytes):
        self.data = data
        self.bit = 0

    def u(self, n: int) -> int:
        v = 0
        for _ in range(n):
            v = (v << 1) | ((self.data[self.bit >> 3] >> (7 - (self.bit & 7))) & 1)
            self.bit += 1
        return v

    def ue(self) -> int:
        zeros = 0
        while self.u(1) == 0:
            zeros += 1
        return (1 << zeros) - 1 + self.u(zeros)

    def se(self) -> int:
        k = self.ue()
        return (k + 1) // 2 if k & 1 else -(k // 2)


def rbsp_unescape(data: bytes) -> bytes:
    out = bytearray()
    zeros = 0
    for b in data:
        if zeros >= 2 and b == 3:
            zeros = 0
            continue
        out.append(b)
        zeros = zeros + 1 if b == 0 else 0
    return bytes(out)


def parse_sps(nal: bytes) -> dict:
    r = BitReader(rbsp_unescape(nal[1:]))
    s = {"profile": r.u(8), "constraints": r.u(8), "level": r.u(8)}
    r.ue()  # sps_id
    if s["profile"] in (100, 110, 122, 244, 44, 83, 86, 118, 128, 138, 139, 134, 135):
        raise ValueError("High-profile SPS is not supported by this muxer")
    r.ue()  # log2_max_frame_num_minus4
    poc = r.ue()
    if poc == 0:
        r.ue()
    elif poc == 1:
        r.u(1)
        r.se()
        r.se()
        for _ in range(r.ue()):
            r.se()
    r.ue()  # max_num_ref_frames
    r.u(1)  # gaps_in_frame_num_value_allowed
    s["width"] = (r.ue() + 1) * 16
    height_units = r.ue() + 1
    s["frame_mbs_only"] = r.u(1)
    s["height"] = height_units * 16 * (2 - s["frame_mbs_only"])
    return s


def annexb_nals(es: bytes) -> list[bytes]:
    starts = []
    i = 0
    while True:
        j = es.find(b"\x00\x00\x01", i)
        if j < 0:
            break
        starts.append(j + 3)
        i = j + 3
    nals = []
    for k, s in enumerate(starts):
        e = (starts[k + 1] - 3) if k + 1 < len(starts) else len(es)
        nal = es[s:e].rstrip(b"\x00")
        if nal:
            nals.append(nal)
    return nals


def sei_parts(nal: bytes) -> list[tuple[int, bytes]]:
    r = rbsp_unescape(nal[1:])
    parts = []
    i = 0
    while i < len(r) and not (i == len(r) - 1 and r[i] == 0x80):
        t = 0
        while r[i] == 0xFF:
            t += 255
            i += 1
        t += r[i]
        i += 1
        n = 0
        while r[i] == 0xFF:
            n += 255
            i += 1
        n += r[i]
        i += 1
        parts.append((t, r[i:i + n]))
        i += n
    return parts


def sei_encode(header: int, parts: list[tuple[int, bytes]]) -> bytes:
    body = bytearray()
    for t, p in parts:
        for v in (t, len(p)):
            while v >= 255:
                body.append(255)
                v -= 255
            body.append(v)
        body += p
    body.append(0x80)
    # emulation-prevention bytes
    out = bytearray([header])
    zeros = 0
    for b in body:
        if zeros >= 2 and b <= 3:
            out.append(3)
            zeros = 0
        out.append(b)
        zeros = zeros + 1 if b == 0 else 0
    return bytes(out)


def slice_is_b(nal: bytes) -> bool:
    r = rbsp_unescape(nal[1:8])
    b = BitReader(r)
    b.ue()
    return b.ue() % 5 == 1


def build_access_units(es: bytes) -> tuple[list[bytes], dict]:
    nals = annexb_nals(es)
    if not nals:
        raise ValueError("encoder produced no NAL units")
    # x264 with aud=1 emits an AUD before every access unit; split there.
    aus: list[list[bytes]] = []
    for nal in nals:
        t = nal[0] & 0x1F
        if t == 9:
            aus.append([])
        if not aus:
            raise ValueError("H.264 stream does not start with an access unit delimiter")
        if t == 6:
            # drop x264's user-data SEI (encoder settings), keep other SEI
            kept = [(pt, p) for pt, p in sei_parts(nal) if pt != 5]
            if not kept:
                continue
            if len(kept) != len(sei_parts(nal)):
                nal = sei_encode(nal[0], kept)
        aus[-1].append(nal)
    sps = None
    out: list[bytes] = []
    rec_nal = bytes.fromhex("060601c480")  # recovery point SEI (recovery_frame_cnt 0)
    for idx, nals in enumerate(aus):
        vcl = [n for n in nals if (n[0] & 0x1F) in (1, 5)]
        if len(vcl) != 1 or (vcl[0][0] & 0xC0) == 0:
            raise ValueError(f"access unit {idx}: expected one reference picture")
        if vcl[0][0] & 0x1F == 5:
            types = [n[0] & 0x1F for n in nals]
            if 7 not in types or 8 not in types:
                raise ValueError(f"IDR access unit {idx} lacks SPS/PPS")
            sp = parse_sps(next(n for n in nals if n[0] & 0x1F == 7))
            if sps is None:
                sps = sp
            if not any(n[0] & 0x1F == 6 and any(pt == 6 for pt, _ in sei_parts(n)) for n in nals):
                pos = next(i for i, n in enumerate(nals) if (n[0] & 0x1F) in (1, 5))
                nals.insert(pos, rec_nal)
        if slice_is_b(vcl[0]):
            raise ValueError(f"access unit {idx} uses B slices; encode with bframes=0")
        data = bytearray()
        for n in nals:
            t = n[0] & 0x1F
            data += b"\x00\x00\x00\x01" if t in (7, 8, 9) else b"\x00\x00\x01"
            data += n
        if len(data) > 0xFFFF:
            raise ValueError(f"access unit {idx} is {len(data)} bytes; lower VBV")
        out.append(bytes(data))
    if not aus or not any((n[0] & 0x1F) == 5 for n in aus[0]):
        raise ValueError("first access unit is not IDR")
    if sps is None:
        raise ValueError("no SPS found")
    if sps["width"] > 480 or sps["height"] > 272 or sps["width"] % 16 or sps["height"] % 16:
        raise ValueError(f"bad picture size {sps['width']}x{sps['height']}")
    if not sps["frame_mbs_only"]:
        raise ValueError("interlaced H.264 is not supported")
    return out, sps


def ts5(prefix: int, ticks: int) -> bytes:
    return bytes([
        (prefix << 4) | (((ticks >> 30) & 7) << 1) | 1,
        (ticks >> 22) & 0xFF,
        (((ticks >> 15) & 0x7F) << 1) | 1,
        (ticks >> 7) & 0xFF,
        ((ticks & 0x7F) << 1) | 1,
    ])


def pack_header(scr27: int) -> bytes:
    base, ext = divmod(scr27, 300)
    b = bytearray(b"\x00\x00\x01\xba")
    b.append(0x40 | (((base >> 30) & 7) << 3) | 0x04 | ((base >> 28) & 3))
    b.append((base >> 20) & 0xFF)
    b.append(((((base >> 15) & 0x1F) << 3) | 0x04 | ((base >> 13) & 3)) & 0xFF)
    b.append((base >> 5) & 0xFF)
    b.append((((base & 0x1F) << 3) | 0x04 | ((ext >> 7) & 3)) & 0xFF)
    b.append((((ext & 0x7F) << 1) | 1) & 0xFF)
    b += bytes([(MUX_RATE >> 14) & 0xFF, (MUX_RATE >> 6) & 0xFF,
                ((MUX_RATE & 0x3F) << 2) | 3, 0xF8])
    return bytes(b)


def system_header(pstd_kb: int) -> bytes:
    rate = MUX_RATE
    body = bytes([
        0x80 | ((rate >> 15) & 0x7F), (rate >> 7) & 0xFF, ((rate & 0x7F) << 1) | 1,
        0x80, 0xF0, 0x7F,
        0xB9, 0xE0 | ((pstd_kb >> 8) & 0x1F), pstd_kb & 0xFF,
        0xBD, 0xE3, 0x08,
    ])
    return b"\x00\x00\x01\xbb" + struct.pack(">H", len(body)) + body


def pes_packet(sid: int, payload: bytes, pts=None, dts=None, pstd_kb=None, stuffing: int = 0) -> bytes:
    opt = bytearray()
    flags = 0
    if pts is not None:
        flags |= 0xC0
        opt += ts5(3, pts) + ts5(1, dts)
    if pstd_kb is not None:
        flags |= 0x01
        opt += bytes([0x1E, 0x60 | ((pstd_kb >> 8) & 0x1F), pstd_kb & 0xFF])
    opt += b"\xff" * stuffing
    if len(opt) > 255:
        raise ValueError("PES header too long")
    body = bytes([0x81, flags, len(opt)]) + bytes(opt) + payload
    return b"\x00\x00\x01" + bytes([sid]) + struct.pack(">H", len(body)) + body


def padding_packet(n: int) -> bytes:
    if n < 6 or n > 65541:
        raise ValueError("bad padding packet")
    return b"\x00\x00\x01\xbe" + struct.pack(">H", n - 6) + b"\xff" * (n - 6)


def rap_record(sid: int, pack_offsets: list[int], sizes: list[int]) -> bytes:
    body = bytearray([1, sid])
    body += struct.pack(">4H", *pack_offsets)
    body += b"\0\0\0\0"
    body += struct.pack(">HH", 2 + 4 * len(sizes), len(sizes))
    for sz in sizes:
        body += struct.pack(">HH", 0x0080, sz)
    return b"\x00\x00\x01\xbf" + struct.pack(">H", len(body)) + bytes(body)


def finish_pack(prefix: bytes, pes: bytes) -> tuple[bytes, int]:
    """Pad one pack to 2048 bytes; return (pack bytes without pack header, leftover padding bytes)."""
    used = len(prefix) + len(pes)
    free = PACK - used
    if free < 0:
        raise ValueError("pack overflow")
    if free >= 6:
        return prefix + pes + padding_packet(free), free
    if free > 0:
        # tiny remainder: add stuffing bytes to the PES header instead
        raise ValueError("use stuffing path for leftover %d" % free)
    return prefix + pes, 0


def mux_psmf(es: bytes, version: bytes = b"0014", sid: int = 0xE0, first_pts: int = 90000) -> bytes:
    aus, sps = build_access_units(es)
    if len(version) != 4 or not version.isdigit():
        raise ValueError("PSMF version must be four digits")
    pstd_kb = int(math.ceil(VBV_KBIT * 1000 / 8 / 1024.0)) + 6
    if pstd_kb > 0x1FFF:
        raise ValueError("VBV too large")
    # IDR detection: look for an IDR slice NAL (type 5) in each access unit
    gop_starts = []
    for i, au in enumerate(aus):
        nals = annexb_nals(au)
        if any(n[0] & 0x1F == 5 for n in nals):
            gop_starts.append(i)
    gop_starts.append(len(aus))
    pack_ticks = int(math.ceil(PACK * 27_000_000 / (MUX_RATE * 50)))

    # Build packs. Every access unit starts a fresh PES (and pack); a large access unit can
    # continue in further packs. The first pack of each GOP carries the system header and a
    # random-access-point record whose offsets point at the packs holding the last byte of
    # the first four reference pictures.
    packs: list[dict] = []
    for g in range(len(gop_starts) - 1):
        a, b = gop_starts[g], gop_starts[g + 1]
        if b - a > 490:
            raise ValueError("GOP longer than 490 pictures")
        rap_index = len(packs)
        last_pack: dict[int, int] = {}
        for k in range(a, b):
            au_bytes = aus[k]
            pts = first_pts + FRAME_TICKS * k
            dts = pts - FRAME_TICKS
            rap_len = 24 + 4 * (b - a) if k == a else 0
            sys_hdr = system_header(pstd_kb) if k == a else b""
            pos = 0
            while pos < len(au_bytes):
                is_new_au = pos == 0
                is_rap = k == a and is_new_au
                # PES header: 9 bytes fixed + 10 bytes PTS/DTS (+ 3 bytes P-STD on RAP)
                opt = 10 + (3 if is_rap else 0)
                body_prefix = (len(sys_hdr) + rap_len) if is_rap else 0
                room = PACK - 14 - body_prefix - 9 - (opt if is_new_au else 0)
                take = min(len(au_bytes) - pos, room)
                free = room - take
                stuffing = 0
                if 0 < free < 6:
                    stuffing = free
                payload = au_bytes[pos:pos + take]
                if is_new_au:
                    pes = pes_packet(sid, payload, pts=pts, dts=dts,
                                     pstd_kb=(pstd_kb if is_rap else None), stuffing=stuffing)
                else:
                    pes = pes_packet(sid, payload, stuffing=stuffing)
                used = 14 + body_prefix + len(pes)
                rem = PACK - used
                if rem >= 6:
                    pes += padding_packet(rem)
                elif rem != 0:
                    raise ValueError("internal pack remainder %d" % rem)
                packs.append({"scr_dts": dts, "system_header": sys_hdr if is_rap else b"",
                              "rap": (b"\0" * rap_len) if is_rap else None, "pes": pes})
                last_pack[k] = len(packs) - 1
                pos += take
        idx = [last_pack[a + j] - rap_index if j < min(4, b - a) else 0xFFFF for j in range(4)]
        rap = rap_record(sid, idx, [len(aus[k]) for k in range(a, b)])
        if len(rap) != 24 + 4 * (b - a) or len(rap) != len(packs[rap_index]["rap"]):
            raise ValueError("internal RAP record size mismatch")
        packs[rap_index]["rap"] = rap

    # header
    n_frames = len(aus)
    last_ts = first_pts + FRAME_TICKS * n_frames
    out = bytearray()
    scr = None
    for pk in packs:
        want = (pk["scr_dts"] - SCR_LEAD) * 300
        scr = max(want, 0) if scr is None else max(scr + pack_ticks, want)
        body = pk["system_header"] + (pk["rap"] or b"") + pk["pes"]
        pack = pack_header(scr) + body
        if len(pack) != PACK:
            raise ValueError(f"internal pack size {len(pack)}")
        out += pack
    hdr = bytearray(HEADER)
    hdr[0:8] = b"PSMF" + version
    struct.pack_into(">II", hdr, 8, HEADER, len(out))
    n = 1
    struct.pack_into(">I", hdr, 0x50, 46 + 16 * n)
    hdr[0x54:0x5A] = first_pts.to_bytes(6, "big")
    hdr[0x5A:0x60] = last_ts.to_bytes(6, "big")
    struct.pack_into(">II", hdr, 0x60, MUX_RATE, 90000)
    hdr[0x68], hdr[0x69] = n, 1
    struct.pack_into(">I", hdr, 0x6A, 20 + 16 * n)
    hdr[0x6E:0x74] = first_pts.to_bytes(6, "big")
    hdr[0x74:0x7A] = last_ts.to_bytes(6, "big")
    struct.pack_into(">HIH", hdr, 0x7A, 1, 2 + 16 * n, n)
    e = bytearray(16)
    e[0], e[1] = sid, 0
    struct.pack_into(">H", e, 2, 0x2000 | pstd_kb)
    e[12], e[13] = sps["width"] // 16, sps["height"] // 16
    hdr[0x82:0x92] = e
    return bytes(hdr) + bytes(out)


def check_psmf(data: bytes, source_es: bytes) -> None:
    """Structural self-check: header, 2 KB packs, PES extraction and access-unit round-trip."""
    if len(data) < HEADER or data[:4] != b"PSMF" or (len(data) - HEADER) % PACK:
        raise ValueError("bad PSMF size/magic")
    off, size = struct.unpack_from(">II", data, 8)
    if off != HEADER or size != len(data) - HEADER:
        raise ValueError("bad PSMF stream offset/size")
    nstreams = struct.unpack_from(">H", data, 0x80)[0]
    if nstreams != 1 or data[0x82] != 0xE0:
        raise ValueError("expected one AVC stream")
    if data[0x8E] != ICON_W // 16 or data[0x8F] != ICON_H // 16:
        raise ValueError("bad PSMF dimensions")
    es = bytearray()
    for p in range(HEADER, len(data), PACK):
        pk = data[p:p + PACK]
        if pk[:4] != b"\x00\x00\x01\xba" or (pk[4] >> 6) != 1:
            raise ValueError("bad pack header")
        i = 14 + (pk[13] & 7)
        while i < PACK:
            if pk[i:i + 3] != b"\x00\x00\x01":
                raise ValueError(f"garbage at pack +{i}")
            sid = pk[i + 3]
            ln = (pk[i + 4] << 8) | pk[i + 5]
            end = i + 6 + ln
            if end > PACK:
                raise ValueError("packet crosses pack boundary")
            if 0xE0 <= sid <= 0xEF:
                f2 = pk[i + 7]
                hl = pk[i + 8]
                body = pk[i + 9 + hl:end]
                if f2 & 0x80:
                    # verify timestamp marker bits
                    for t in pk[i + 9:i + 14],:
                        if not (t[0] & 1 and t[2] & 1 and t[4] & 1):
                            raise ValueError("bad PTS/DTS marker")
                es += body
            i = end
    src_aus, _ = build_access_units(source_es)
    if bytes(es) != b"".join(src_aus):
        raise ValueError("PES payload does not round-trip to the normalized H.264 access units")
    # verify random-access records exist for every IDR
    idr_count = sum(1 for a in src_aus if any((n[0] & 0x1F) == 5 for n in annexb_nals(a)))
    raps = 0
    for p in range(HEADER, len(data), PACK):
        pk = data[p:p + PACK]
        i = 14 + (pk[13] & 7)
        while i < PACK:
            sid = pk[i + 3]
            ln = (pk[i + 4] << 8) | pk[i + 5]
            if sid == 0xBF:
                raps += 1
            i += 6 + ln
    if raps != idr_count:
        raise ValueError(f"RAP record count {raps} != IDR count {idr_count}")


def make_icon1() -> Path:
    frames = np.stack([np.frombuffer(f, dtype=np.uint8).reshape(ICON_H, ICON_W, 3) for f in animation_frames()])
    es = encode_h264_es(frames)
    pmf = mux_psmf(es, b"0014")
    check_psmf(pmf, es)
    # ffmpeg decode cross-check of the elementary stream: expected frame count
    done = subprocess.run(
        ["ffmpeg", "-hide_banner", "-loglevel", "error", "-f", "h264", "-i", "pipe:0",
         "-f", "framemd5", "pipe:1"], input=es, capture_output=True)
    if done.returncode != 0:
        raise SystemExit("ffmpeg failed to decode the H.264 elementary stream: " +
                         done.stderr.decode("utf-8", "replace"))
    decoded = sum(1 for ln in done.stdout.decode().splitlines() if ln.startswith("0,"))
    if decoded != FRAMES:
        raise SystemExit(f"H.264 decode check: got {decoded} frames, expected {FRAMES}")
    path = OUT / "icon1.pmf"
    path.write_bytes(pmf)
    return path


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--only", choices=("icon0", "icon1", "pic1"), action="append")
    args = ap.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    only = set(args.only or ("icon0", "icon1", "pic1"))
    if "icon0" in only:
        print("wrote", make_icon0().relative_to(ROOT))
    if "pic1" in only:
        print("wrote", make_pic1().relative_to(ROOT))
    if "icon1" in only:
        p = make_icon1()
        print(f"wrote {p.relative_to(ROOT)} ({p.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
