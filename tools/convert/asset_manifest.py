"""Versioned profile metadata for converted game-data directories."""
import json
from pathlib import Path


MANIFEST_NAME = "manifest.json"
MANIFEST_MAGIC = "MWPSP"
MANIFEST_VERSION = 1


def manifest(profile, max_texture_edge):
    if profile != "psp":
        return None
    if not 1 <= max_texture_edge <= 512:
        raise ValueError("PSP maximum texture edge must be between 1 and 512")
    return {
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


def write_manifest(output_dir, profile, max_texture_edge):
    path = Path(output_dir) / MANIFEST_NAME
    data = manifest(profile, max_texture_edge)
    if data is None:
        if path.exists():
            path.unlink()
        return None
    path.write_text(json.dumps(data, sort_keys=True, separators=(",", ":")) + "\n", encoding="utf-8")
    return data
