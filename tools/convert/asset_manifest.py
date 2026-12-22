"""Versioned profile metadata for converted game-data directories."""
import json
from pathlib import Path


MANIFEST_NAME = "manifest.json"
MANIFEST_MAGIC = "MWPSP"
MANIFEST_VERSION = 1


def record_store_entry():
    """Optional P0-A record-store block (ADR 0001); absence keeps JSON loading unchanged."""
    return {
        "version": 1,
        "profile": "psp",
        "objects": "records_objects.mwrs",
        "actors": "records_actors.mwrs",
        "firstperson_items": "records_fp_items.mwrs",
        "enchantments": "records_enchantments.mwrs",
        "leveled": "records_leveled.mwrs",
    }


def manifest(profile, max_texture_edge, record_store=None):
    if profile != "psp":
        return None
    if not 1 <= max_texture_edge <= 512:
        raise ValueError("PSP maximum texture edge must be between 1 and 512")
    data = {
        "magic": MANIFEST_MAGIC,
        "manifest_version": MANIFEST_VERSION,
        "profile": "psp",
        "cell_format": "MWC1",
        "cell_versions": [10, 11],
        "texture_format": "PTX1",
        "texture_version": 3,
        "max_texture_edge": max_texture_edge,
        "audio_format": "SND1-PCM16",
    }
    if record_store is not None:
        if record_store.get("version") != 1 or record_store.get("profile") != "psp":
            raise ValueError("unsupported PSP record store manifest entry")
        for key in ("objects", "actors", "firstperson_items", "enchantments", "leveled"):
            name = record_store.get(key, "")
            if (not isinstance(name, str) or not name.endswith(".mwrs") or "/" in name or "\\" in name
                    or ".." in name):
                raise ValueError(f"invalid PSP record store {key} file name")
        data["record_store"] = dict(record_store)
    return data


def write_manifest(output_dir, profile, max_texture_edge, record_store=None):
    path = Path(output_dir) / MANIFEST_NAME
    data = manifest(profile, max_texture_edge, record_store)
    if data is None:
        if path.exists():
            path.unlink()
        return None
    path.write_text(json.dumps(data, sort_keys=True, separators=(",", ":")) + "\n", encoding="utf-8")
    return data
