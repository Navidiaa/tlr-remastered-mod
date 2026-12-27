from pathlib import Path
import struct
from nso_asm import B


def install_awakening_talk(ctx):
    site = 0x2d559b0
    ctx.site(site, "08a45b29")
    entry = ctx.here()
    for (word,) in struct.iter_unpack("<I", Path(__file__).with_name("awakening_talk.bin").read_bytes()):
        if word == 0xdead0201:
            word = B(ctx.here(), site + 4) | 0x80000000
        ctx.emit(word)
    ctx.put(site, [B(site, entry)], "AwakeningTalk: restore original wait threshold after native comparison")
