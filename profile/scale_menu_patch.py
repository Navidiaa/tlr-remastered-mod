from pathlib import Path
import struct
from nso_asm import B

def install_scale_menu(ctx):
    site = 0x2bf9e64
    gap_site = 0x2c00280
    ctx.site(site, "7fea02b9")
    ctx.site(gap_site, "4f292f1e")
    entry = ctx.here()
    gap_entry = None
    targets = {0xdead0101: (0x16370, True), 0xdead0102: (0x43040, True),
               0xdead0103: (site + 4, False), 0xdead0104: (gap_site + 4, False)}
    for (word,) in struct.iter_unpack("<I", Path(__file__).with_name("scale_menu.bin").read_bytes()):
        if word in targets:
            if word == 0xdead0103:
                gap_entry = ctx.here() + 4
            target, link = targets[word]
            word = B(ctx.here(), target) | (0x80000000 if link else 0)
        ctx.emit(word)
    assert gap_entry is not None
    ctx.put(site, [B(site, entry)], "Main menu: insert custom commands before Save")
    ctx.put(gap_site, [B(gap_site, gap_entry)], "Main menu: add spacing between custom commands")
