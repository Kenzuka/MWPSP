"""Versioned random-access record store for P0-A full-world object/actor streaming.

Format (little-endian, all offsets relative to file start):

    header:  "MWRS" (4 bytes), u32 version=1, u32 record_count, u32 index_offset, u32 payload_offset
    index:   record_count entries, sorted by lowercase id:
             u32 id_len, id bytes, u32 payload_offset, u32 payload_len, u32 crc32(payload), u32 raw_len
    payload: per-record zlib-compressed UTF-8 JSON objects (separators=(',', ':'), sort_keys=True)

The converter can write this in addition to the existing JSON sections; the PSP runtime can later read one
object/actor record without holding the full 11 MB tables. This module is intentionally independent of the
current manifest/JSON contract until the P0-A architecture is approved.
"""
import json
import struct
import zlib
from pathlib import Path

MAGIC = b"MWRS"
VERSION = 1
HEADER = struct.Struct("<4sIIII")
ENTRY_FIXED = struct.Struct("<I")  # id_len prefix; offsets/lengths/crc follow


def encode_record(record):
    """Deterministic (raw_bytes, compressed_bytes) for one JSON-compatible record."""
    raw = json.dumps(record, separators=(",", ":"), sort_keys=True, ensure_ascii=False).encode("utf-8")
    return raw, zlib.compress(raw, 6)


def decode_record(payload, raw_len=None):
    raw = zlib.decompress(payload)
    if raw_len is not None and len(raw) != raw_len:
        raise ValueError("record raw length mismatch")
    return json.loads(raw.decode("utf-8"))


def write_record_store(path, records):
    """Write {id: json_record} deterministically; returns (count, file_bytes)."""
    items = sorted(((str(k).lower(), str(k), v) for k, v in records.items()), key=lambda x: x[0])
    seen = set()
    blobs = []
    for key, original_id, record in items:
        if not key or key in seen:
            raise ValueError(f"duplicate or empty record id: {original_id!r}")
        seen.add(key)
        blobs.append((original_id,) + encode_record(record))
    payload_offset = HEADER.size + sum(4 + 4 + 4 + 4 + 4 + 4 + len(original_id.encode("utf-8")) for original_id, _, _ in blobs)
    index = bytearray()
    payload = bytearray()
    for original_id, raw, blob in blobs:
        rid = original_id.encode("utf-8")
        crc = zlib.crc32(blob) & 0xFFFFFFFF
        index += struct.pack("<I", len(rid)) + rid
        index += struct.pack("<IIIII", payload_offset + len(payload), len(blob), crc, len(raw), 0)
        payload += blob
    data = HEADER.pack(MAGIC, VERSION, len(blobs), HEADER.size, payload_offset) + bytes(index) + bytes(payload)
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    return len(blobs), len(data)


def read_index(path):
    """Validate header/index bounds; return (payload_offset, {lower_id: (id, offset, length, crc, raw_len)})."""
    data = Path(path).read_bytes()
    if len(data) < HEADER.size:
        raise ValueError("record store too short")
    magic, version, count, index_offset, payload_offset = HEADER.unpack_from(data, 0)
    if magic != MAGIC or version != VERSION:
        raise ValueError("unsupported record store header")
    if index_offset != HEADER.size or payload_offset < index_offset or payload_offset > len(data):
        raise ValueError("record store section bounds invalid")
    if count > 10_000_000:
        raise ValueError("record store count invalid")
    pos = index_offset
    out = {}
    for _ in range(count):
        if pos + 4 > payload_offset:
            raise ValueError("record store index truncated")
        id_len = struct.unpack_from("<I", data, pos)[0]
        pos += 4
        if id_len == 0 or pos + id_len + 20 > payload_offset:
            raise ValueError("record store index entry invalid")
        rid = data[pos:pos + id_len].decode("utf-8")
        pos += id_len
        offset, length, crc, raw_len, reserved = struct.unpack_from("<IIIII", data, pos)
        pos += 20
        if reserved != 0 or raw_len > (64 << 20) or offset < payload_offset or offset + length > len(data):
            raise ValueError("record store payload bounds invalid")
        lower = rid.lower()
        if lower in out or (out and lower <= next(reversed(out))):
            raise ValueError("record store ids are duplicate or unsorted")
        out[lower] = (rid, offset, length, crc, raw_len)
    if pos != payload_offset:
        raise ValueError("record store index size mismatch")
    return payload_offset, out


def read_record(path, record_id):
    """Return the decoded record for id (case-insensitive), or None when absent/corrupt."""
    payload_offset, index = read_index(path)
    entry = index.get(str(record_id).lower())
    if entry is None:
        return None
    _rid, offset, length, crc, raw_len = entry
    data = Path(path).read_bytes()
    blob = data[offset:offset + length]
    if zlib.crc32(blob) & 0xFFFFFFFF != crc:
        raise ValueError(f"record checksum mismatch for {record_id!r}")
    return decode_record(blob, raw_len)
