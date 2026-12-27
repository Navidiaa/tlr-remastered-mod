#!/usr/bin/env python3
"""Repair the localized QE0320 pub dialogue and build its UE4 overlay."""

import argparse
import hashlib
import re
from pathlib import Path

from build_addon_pak import write_pak, uepak


ASSET = "PLAN/QUEST/QE0320/US/QE0320_1_QE0_MSG_US.uexp"
SOURCE_SHA256 = "a072b107818a90beced26dfb22bf6436966f07b2ae1dd8ce424dcd478e3142fc"
OVERLAY_FILE = Path("TLR/Content/Paks/TLR-RainbowBond_99_P.pak")


def build(source_pak: Path, overlay: Path) -> Path:
    source = uepak.Pak(str(source_pak))
    if source.version != 5 or source.key or source.mount != "../../../TLR/Content/":
        raise ValueError("expected the unencrypted Switch 1.0.1 localization pak")
    data = source.read(ASSET)
    if hashlib.sha256(data).hexdigest() != SOURCE_SHA256:
        raise ValueError("QE0320 localization does not match the affected version")

    # The English record has E002 0001 E00B with no intervening padding.
    # Keep the serialized asset and message offsets the same length.
    suffix = "传说的一部分……\ue002".encode("utf-16le")
    end = "\x01\ue00b".encode("utf-16le")
    broken_end = re.compile(re.escape(suffix) + rb"((?:\x00\x00)+)" + re.escape(end))
    fixed, changes = broken_end.subn(lambda m: suffix + end + m[1], data)
    if changes != 1 or len(fixed) != len(data):
        raise ValueError("QE0320 dialogue terminator was not uniquely repaired")

    output = overlay / OVERLAY_FILE
    write_pak(source.mount, {ASSET: fixed}, output)
    return output


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source_pak", type=Path)
    parser.add_argument("overlay", type=Path)
    args = parser.parse_args()
    build(args.source_pak, args.overlay)
