#!/usr/bin/env python3
"""Check the committed PSP XMB art and optionally the built EBOOT.PBP menu members.

Run directly (no game data, ffmpeg or toolchain needed):
    python3 tools/test/psp_art_test.py
    python3 tools/test/psp_art_test.py --check-eboot build/psp/EBOOT.PBP
"""
from __future__ import annotations

import argparse
import struct
import sys
import unittest
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
ART = ROOT / "tools" / "build" / "psp"
ICON0 = ART / "icon0.png"
ICON1 = ART / "icon1.pmf"
PIC1 = ART / "pic1.png"
PACK = 2048


def pbp_members(path: Path) -> dict[str, bytes]:
    data = path.read_bytes()
    if len(data) < 40 or data[:4] != b"\0PBP":
        raise AssertionError("not a PBP file")
    offsets = struct.unpack_from("<8I", data, 8)
    names = ["PARAM.SFO", "ICON0.PNG", "ICON1.PMF", "PIC0.PNG", "PIC1.PNG", "SND0.AT3", "DATA.PSP", "DATA.PSAR"]
    out = {}
    for i, name in enumerate(names):
        start = offsets[i]
        end = offsets[i + 1] if i + 1 < len(offsets) else len(data)
        if start > end or end > len(data):
            raise AssertionError(f"bad PBP offset for {name}")
        out[name] = data[start:end]
    return out


def sfo_values(data: bytes) -> dict[str, object]:
    if len(data) < 20 or data[:4] != b"\0PSF":
        raise AssertionError("not a PARAM.SFO")
    key_off, data_off, count = struct.unpack_from("<III", data, 8)
    out = {}
    for i in range(count):
        koff, fmt, used, _total, doff = struct.unpack_from("<HHIII", data, 20 + i * 16)
        key = data[key_off + koff:data.index(b"\0", key_off + koff)].decode("utf-8")
        raw = data[data_off + doff:data_off + doff + used]
        if fmt == 0x0204:
            out[key] = raw.rstrip(b"\0").decode("utf-8")
        elif fmt == 0x0404:
            out[key] = struct.unpack("<I", raw)[0]
    return out


def check_pmf(data: bytes) -> None:
    if len(data) < 0x800 or data[:4] != b"PSMF":
        raise AssertionError("not a PSMF")
    if data[4:8] != b"0014":
        raise AssertionError(f"unexpected PSMF version {data[4:8]!r}")
    off, size = struct.unpack_from(">II", data, 8)
    if off != 0x800 or size != len(data) - 0x800 or size % PACK:
        raise AssertionError("bad PSMF stream offset/size")
    nstreams = struct.unpack_from(">H", data, 0x80)[0]
    if nstreams != 1:
        raise AssertionError(f"expected one stream, got {nstreams}")
    e = data[0x82:0x92]
    if e[0] != 0xE0 or e[12] != 144 // 16 or e[13] != 80 // 16:
        raise AssertionError("bad PSMF video stream entry")
    first_ts = int.from_bytes(data[0x54:0x5A], "big")
    last_ts = int.from_bytes(data[0x5A:0x60], "big")
    if first_ts != 90000 or last_ts <= first_ts:
        raise AssertionError("bad PSMF presentation timestamps")
    es = bytearray()
    raps = 0
    packs = 0
    for p in range(0x800, len(data), PACK):
        packs += 1
        pk = data[p:p + PACK]
        if pk[:4] != b"\x00\x00\x01\xba" or (pk[4] >> 6) != 1:
            raise AssertionError(f"bad MPEG-2 pack header in pack {packs - 1}")
        i = 14 + (pk[13] & 7)
        while i < PACK:
            if pk[i:i + 3] != b"\x00\x00\x01":
                raise AssertionError(f"garbage at pack {packs - 1}+{i}")
            sid = pk[i + 3]
            length = (pk[i + 4] << 8) | pk[i + 5]
            end = i + 6 + length
            if end > PACK:
                raise AssertionError("packet crosses pack boundary")
            if 0xE0 <= sid <= 0xEF:
                f2 = pk[i + 7]
                hl = pk[i + 8]
                if f2 & 0x80:
                    pts = pk[i + 9:i + 14]
                    if not (pts[0] & 1 and pts[2] & 1 and pts[4] & 1):
                        raise AssertionError("bad PES timestamp marker")
                es += pk[i + 9 + hl:end]
            elif sid == 0xBF:
                raps += 1
            i = end
    aus = es.count(b"\x00\x00\x00\x01\x09")
    idrs = es.count(b"\x00\x00\x00\x01\x65") + es.count(b"\x00\x00\x01\x65")
    if aus != 75 or idrs != 3 or raps != 3:
        raise AssertionError(f"unexpected AUs/IDRs/RAPs: {aus}/{idrs}/{raps}")
    if first_ts + 3003 * aus > last_ts + 3003:
        raise AssertionError("PSMF end timestamp too short for 75 frames")


class MenuArtTest(unittest.TestCase):
    def test_icon0(self):
        im = Image.open(ICON0)
        self.assertEqual(im.size, (144, 80))
        self.assertEqual(im.mode, "RGB")
        self.assertLess(ICON0.stat().st_size, 100_000)

    def test_pic1(self):
        im = Image.open(PIC1)
        self.assertEqual(im.size, (480, 272))
        self.assertEqual(im.mode, "RGB")

    def test_icon1(self):
        data = ICON1.read_bytes()
        check_pmf(data)
        self.assertLessEqual(len(data) + ICON0.stat().st_size, 500_000)

    def test_eboot(self):
        if not OPTIONS.check_eboot:
            self.skipTest("no --check-eboot given")
        path = Path(OPTIONS.check_eboot)
        if not path.exists():
            self.skipTest(f"{path} not built")
        m = pbp_members(path)
        self.assertEqual(m["ICON0.PNG"], ICON0.read_bytes())
        self.assertEqual(m["ICON1.PMF"], ICON1.read_bytes())
        self.assertEqual(m["PIC1.PNG"], PIC1.read_bytes())
        self.assertEqual(m["PIC0.PNG"], b"")
        self.assertEqual(m["SND0.AT3"], b"")
        sfo = sfo_values(m["PARAM.SFO"])
        self.assertEqual(sfo.get("TITLE"), "MWPSP")
        self.assertEqual(sfo.get("DISC_ID"), "MWPSP0001")
        self.assertEqual(sfo.get("CATEGORY"), "MG")
        self.assertEqual(sfo.get("BOOTABLE"), 1)
        self.assertIn("MEMSIZE", sfo)


def main() -> int:
    global OPTIONS
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check-eboot", metavar="PBP", default="", help="also validate the built EBOOT.PBP")
    OPTIONS = ap.parse_args()
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(MenuArtTest)
    result = unittest.TextTestRunner(verbosity=1).run(suite)
    print("PASS psp_art_test" if result.wasSuccessful() else "FAIL psp_art_test")
    return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    sys.exit(main())
