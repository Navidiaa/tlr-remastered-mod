#!/usr/bin/env python3
"""Build a small UE4 v5 addon pak from exact-length replacements in owned game assets."""

import hashlib
import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "runtime/dm/gfx/tools"))
import uepak  # noqa: E402


def fstring(value: str) -> bytes:
    encoded = value.encode("utf-8") + b"\0"
    return struct.pack("<i", len(encoded)) + encoded


def entry(offset: int, data: bytes) -> bytes:
    return (
        struct.pack("<qqqi", offset, len(data), len(data), 0)
        + hashlib.sha1(data).digest()
        + struct.pack("<BI", 0, 0)
    )


def build(manifest_path: Path, output: Path) -> None:
    manifest = json.loads(manifest_path.read_text())
    source = uepak.Pak(str(Path(manifest["source_pak"])))
    if source.version != 5 or source.key or source.mount != manifest["mount"]:
        raise ValueError("source pak is not the expected unencrypted UE4 v5 pak")
    files = {}
    for patch in manifest["patches"]:
        name = patch["path"]
        data = source.read(name)
        before, after = patch["before"].encode("utf-16le"), patch["after"].encode("utf-16le")
        if len(before) != len(after) or data.count(before) != patch["count"]:
            raise ValueError(f"{name}: replacement length or occurrence count differs")
        files[name] = data.replace(before, after)
    if not files:
        raise ValueError("no patches")

    write_pak(source.mount, files, output)


def write_pak(mount: str, files: dict[str, bytes], output: Path) -> None:
    body = bytearray()
    index = bytearray(fstring(mount) + struct.pack("<i", len(files)))
    for name, data in sorted(files.items()):
        offset = len(body)
        body += entry(offset, data) + data
        index += fstring(name) + entry(offset, data)
    footer = (
        struct.pack("<BIIQQ", 0, uepak.PAK_MAGIC, 5, len(body), len(index))
        + hashlib.sha1(index).digest()
    )
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(body + index + footer)
    check = uepak.Pak(str(output))
    if check.mount != mount or set(check.files) != set(files):
        raise ValueError("addon pak index verification failed")
    for name, data in files.items():
        if check.read(name) != data:
            raise ValueError(f"addon pak did not round-trip {name}")
    print(f"built {output}: {len(files)} files, {output.stat().st_size} bytes")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("usage: build_addon_pak.py MANIFEST_JSON OUTPUT_PAK")
    build(Path(sys.argv[1]), Path(sys.argv[2]))
