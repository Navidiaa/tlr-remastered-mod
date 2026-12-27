"""Direct row actions for the 1.0.1 native menu controllers."""
from pathlib import Path
import struct
from nso_asm import B

# Key-query setup, the original accepted action and the ordinary idle path.
# Templates check the original three instructions at every site.
SITES = [
    (1, 0x2BFB54C, 0x2BFB560, 0x2BFB608, "e9031b32a16300d1a9831e38", "Main menu"),
    (2, 0x2AC030C, 0x2AC0320, 0x2AC0338, "e9031b32e1630091e9630039", "Merchant actions"),
    (3, 0x2A55680, 0x2A55694, 0x2A556C8, "e9031b32e1230091e9230039", "Smith actions"),
    (4, 0x2AB2328, 0x2AB233C, 0x2AB2354, "e9031b32e1630091e9630039", "Merchandise"),
    (5, 0x2A1F208, 0x2A1F21C, 0x2A1F23C, "e9031b32a16302d1a9831638", "Create"),
    (5, 0x2A332A8, 0x2A332BC, 0x2A332C8, "e9031b32e1830191e9830139", "Dismantle"),
    (5, 0x2A41A4C, 0x2A41A60, 0x2A41AF0, "e9031b32a16302d1a9831638", "Improve"),
    (13, 0x2A50DD0, 0x2A50DE4, 0x2A50E40, "e9031b32e1830091e9830039", "Equipment to improve"),
    (6, 0x2ABC510, 0x2ABC524, 0x2ABC564, "e9031b32e1430091e9430039", "Merchant choice"),
    (7, 0x2AB7718, 0x2AB772C, 0x2AB7744, "e9031b32e1430091e9430039", "Quantity accept"),
    (8, 0x298ED80, 0x298ED9C, 0x298EE18, "e9031b32e1c30091e9c30039", "Battle command"),
    (9, 0x2AB7678, 0x2AB768C, 0x2AB7694, "e90b1e32a1a300d1a9831d38", "Quantity up"),
    (10, 0x2AB76A0, 0x2AB76B4, 0x2AB76BC, "a9038052e1a30091e9a30039", "Quantity down"),
    (11, 0x2AB76C8, 0x2AB76DC, 0x2AB76E4, "e90f1f32e1830091e9830039", "Quantity left"),
    (12, 0x2AB76F0, 0x2AB7704, 0x2AB770C, "e9130032e1630091e9630039", "Quantity right"),
]

OBSERVATIONS = [(at+4, 58 | kind << 8, code[8:16], name + ": read active touch target")
                for kind, at, action, idle, code, name in SITES]
# OBS expects the instruction word in host notation, ctx.site the original bytes.
OBSERVATIONS = [(at, number, bytes.fromhex(word)[::-1].hex(), reason)
                for at, number, word, reason in OBSERVATIONS]

def install(ctx):
    template = Path(__file__).with_name("direct_touch.bin").read_bytes()
    for kind, at, action, idle, code, name in SITES:
        for offset in (0, 8):
            ctx.site(at + offset, code[offset*2:offset*2+8])
        entry = ctx.here()
        targets = {0xdead0401:action, 0xdead0402:idle, 0xdead0403:at+12}
        for word, in struct.iter_unpack("<I", template):
            if word in targets:
                word = B(ctx.here(), targets[word])
            elif word == 0xdead0400:
                word = int.from_bytes(bytes.fromhex(code[16:24]), "little")
            ctx.emit(word)
        ctx.put(at+8, [B(at+8, entry)], name + ": dispatch a direct touch on the game thread")
