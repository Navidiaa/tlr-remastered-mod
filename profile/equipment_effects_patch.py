"""Install hidden effect labels in the three native equipment detail builders."""

from pathlib import Path
import struct

from nso_asm import B


def equipment_effects(ctx):
    directory = Path(__file__).parent
    hooks = (
        (0x2A8F120, "a40af697", 0, "Shield effect text"),
        (0x2AD7DC0, "7ce7f497", 0, "Weapon effect text"),
        (0x2AD7E34, "5fe7f497", 0, "Weapon effect text with native override"),
        (0x295BAF8, "2ed8fa97", 12, "Accessory effect text"),
        (0x295BA68, "203c0012", 24, "Remember selected accessory"),
    )
    base = ctx.here()
    stubs = (directory / "equipment_effects.bin").read_bytes()
    index = (directory / "equipment_effects_index.bin").read_bytes()
    text = (directory / "equipment_effects_text.bin").read_bytes()
    index += bytes(-len(index) % 4)
    targets = {
        0xDEAD5101: (0x2811BB0, True),
        0xDEAD5102: (base + len(stubs) + len(index), True),
        0xDEAD5103: (0x113390, False),
    }
    for site, expected, offset, description in hooks:
        ctx.site(site, expected)
        ctx.put(site, [B(site, base + offset) | 0x80000000], description)
    for (word,) in struct.iter_unpack("<I", stubs):
        if word in targets:
            target, link = targets[word]
            word = B(ctx.here(), target) | (0x80000000 if link else 0)
        ctx.emit(word)
    for (word,) in struct.iter_unpack("<I", index + text):
        ctx.emit(word)
