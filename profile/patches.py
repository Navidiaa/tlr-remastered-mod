"""Mac experiment for the native Unit Info command list."""
from pathlib import Path
import struct
import runpy
import os

from nso_asm import B

BUILD = "3a8d0f8ee79cf08a48e975dbcb8de5ff"
WITH_ENEMY_SCALE = os.environ.get("DM_TLR_WITH_ENEMY_SCALE", "1") != "0"
LINK = 0x80000000
TARGETS = {
    0xDEAD0001: (0x16370, LINK),
    0xDEAD0002: (0x43040, LINK),
    0xDEAD0003: (0x2C691B4, 0),
    0xDEAD0004: (0x2C79F70, 0),
    0xDEAD0005: (0x26628A0, LINK),
    0xDEAD0006: (0x2C7A580, 0),
    0xDEAD0007: (0x2AE9B80, 0),
    0xDEAD0008: (0x2AE9C3C, 0),
    0xDEAD000A: (0x28D2190, 0),
    0xDEAD000B: (0x2C85680, 0),
    0xDEAD000C: (0x2AFDE18, 0),
    0xDEAD000D: (0x28D2190, LINK),
    0xDEAD000F: (0x29EF654, 0),
    0xDEAD0010: (0x29F3A94, 0),
    0xDEAD0012: (0x2A6CEA8, 0),
    0xDEAD0013: (0x26634A4, 0),
    0xDEAD0014: (0x2657ECC, 0),
    0xDEAD0016: (0x25C0690, LINK),
    0xDEAD0017: (0x30704A0, LINK),
    0xDEAD0018: (0x543D20, LINK),   # K2_GetActorRotation's quaternion conversion
    0xDEAD0019: (0x1BB9450, LINK),  # native K2_TeleportTo
    0xDEAD001A: (0x1F0DC10, LINK),  # native IsGamePaused
    0xDEAD001B: (0x28804A0, LINK),  # native map jump used at field exits
    0xDEAD001D: (0x28D10B0, LINK),  # get the native menu coordinator
    0xDEAD001E: (0x27A4D20, LINK),  # open the original load window
    0xDEAD001F: (0x27A4E10, LINK),  # set the load window's return mode
    0xDEAD0022: (0x28D1F30, LINK),  # close the tracked city/world navigation windows
    0xDEAD0023: (0x287A1C0, LINK),  # fade out the current native map BGM
    0xDEAD0026: (0x29D07F4, 0),    # resume drawing the native battle result
    0xDEAD0028: (0x113390, LINK),  # copy bytes into the native string array
    0xDEAD0029: (0x2811C74, 0),    # resume the shared localized name lookup epilogue
    0xDEAD002A: (0x1F0DC10, LINK), # native IsGamePaused for the minimap override
    0xDEAD002B: (0x2A6CC9C, 0),    # draw the original minimap background and icons
    0xDEAD002C: (0x2A6D464, 0),    # original hidden minimap path
    0xDEAD002D: (0x29F427C, 0),    # resume the target-name row after painting AP
}


def menu_test(ctx):
    append_site = 0x2C691B0
    draw_site = 0x2C79F6C
    ctx.site(append_site, "68f242b9")
    ctx.site(draw_site, "1f0d0071")
    panel_site = 0x2AE9B7C
    ctx.site(panel_site, "08060034")
    overlay_site = 0x1F23268
    ctx.site(overlay_site, "cabb2694")
    keyframe_site = 0x2663498
    ctx.site(keyframe_site, "eed12e8b")
    float_keyframe_site = 0x2657EC8
    ctx.site(float_keyframe_site, "737e4093")

    xp_site = 0x2C8567C
    ctx.site(xp_site, "39c343f9")
    chest_site = 0x2AFDE14
    ctx.site(chest_site, "eb2b546d")
    hp_card_site = 0x29EF650
    hp_detail_site = 0x29F3A90
    ap_detail_site = 0x29F4278
    ctx.site(hp_card_site, "88221c9b")
    ctx.site(hp_detail_site, "a80316f8")
    ctx.site(ap_detail_site, "08e140b9")
    br_xp_site = 0x29D07F0
    ctx.site(br_xp_site, "880240f9")
    weapon_name_site = 0x2811C70
    ctx.site(weapon_name_site, "f44f43a9")

    mini_site = 0x2A6CEA4
    ctx.site(mini_site, "1f050071")
    mini_entry = None
    ancient_mini_site = 0x2A6CC98
    ctx.site(ancient_mini_site, "683e0034")
    ancient_mini_entry = None

    body = Path(__file__).with_name("menu_test.bin").read_bytes()
    append_entry = ctx.here()
    draw_entry = panel_entry = overlay_entry = xp_entry = chest_entry = keyframe_entry = float_keyframe_entry = None
    painter = Path(__file__).with_name("class_route_draw.bin").read_bytes()
    painter_entry = append_entry + len(body)
    hp_painter = Path(__file__).with_name("enemy_hp_draw.bin").read_bytes()
    hp_painter_entry = painter_entry + len(painter)
    mini_painter = Path(__file__).with_name("rare_minimap_draw.bin").read_bytes()
    mini_painter_entry = hp_painter_entry + len(hp_painter)
    br_xp_painter = Path(__file__).with_name("battle_br_xp_draw.bin").read_bytes()
    br_xp_painter_entry = mini_painter_entry + len(mini_painter)
    br_xp_entry = None
    weapon_name_entry = None
    hp_entries = []
    for (word,) in struct.iter_unpack("<I", body):
        if word == 0x7100111F:  # first instruction of draw_test
            assert draw_entry is None
            draw_entry = ctx.here()
        if word & 0xFF00001F == 0xB400000E:  # cbz x14 at class_route_panel
            assert panel_entry is None
            panel_entry = ctx.here()
        if word & 0xFF00001F == 0xB500000D:  # cbnz x13 at class_route_after_menu
            assert overlay_entry is None
            overlay_entry = ctx.here()
        if word == 0x37F8008E:  # tbnz w14,#31 at text_keyframe_guard
            assert keyframe_entry is None
            keyframe_entry = ctx.here()
        if word == 0x7100027F and body[ctx.here() - append_entry + 4:ctx.here() - append_entry + 8] == b"\x73\xa2\x9f\x1a":
            assert float_keyframe_entry is None
            float_keyframe_entry = ctx.here()
        if word & 0xFF00001F == 0xB400000D:  # cbz x13 at skill_xp_draw
            assert xp_entry is None
            xp_entry = ctx.here()
        if word == 0xF9402FE1:  # ldr x1, [sp, #0x58] at chest_map_draw
            assert chest_entry is None
            chest_entry = ctx.here()
        if word & 0xFF00001F == 0xB400000B:  # cbz x11 at the HP and AP hooks
            hp_entries.append(ctx.here())
        if word & 0xFF00001F == 0xB4000009:  # cbz x9 at minimap hook
            assert mini_entry is None
            mini_entry = ctx.here()
        if word == 0xDEAD0011:
            word = B(ctx.here(), mini_painter_entry) | LINK
        if word == 0xDEAD0024:
            assert br_xp_entry is None
            br_xp_entry = ctx.here()
            pages = -(ctx.here() >> 12)
            word = 0x90000000 | ((pages & 3) << 29) | (((pages >> 2) & 0x7FFFF) << 5)
        if word == 0xDEAD0025:
            word = B(ctx.here(), br_xp_painter_entry) | LINK
        if word == 0x528829A9:  # movz w9,#0x414d at weapon_name_copy
            assert weapon_name_entry is None
            weapon_name_entry = ctx.here()
        if word == 0x528889A9:  # movz w9,#0x444d at ancient_minimap_visibility
            assert ancient_mini_entry is None
            ancient_mini_entry = ctx.here()
        if word == 0xDEAD0009:
            word = B(ctx.here(), painter_entry) | LINK
        if word == 0xDEAD000E:
            word = B(ctx.here(), hp_painter_entry) | LINK
        if word == 0xDEAD0015:
            pages = (0x6B66000 >> 12) - (ctx.here() >> 12)
            word = 0x90000008 | ((pages & 3) << 29) | (((pages >> 2) & 0x7FFFF) << 5)
        if word == 0xDEAD001C:
            pages = (0x6B69000 >> 12) - (ctx.here() >> 12)
            word = 0x90000013 | ((pages & 3) << 29) | (((pages >> 2) & 0x7FFFF) << 5)
        if word in TARGETS:
            target, link = TARGETS[word]
            word = B(ctx.here(), target) | link
        ctx.emit(word)
    assert None not in (draw_entry, panel_entry, overlay_entry, xp_entry, chest_entry, keyframe_entry, float_keyframe_entry) and ctx.here() == painter_entry
    for (word,) in struct.iter_unpack("<I", painter):
        ctx.emit(word)
    assert len(hp_entries) == 3 and ctx.here() == hp_painter_entry
    for (word,) in struct.iter_unpack("<I", hp_painter):
        ctx.emit(word)
    assert mini_entry is not None and ctx.here() == mini_painter_entry
    for (word,) in struct.iter_unpack("<I", mini_painter):
        ctx.emit(word)
    assert br_xp_entry is not None and ctx.here() == br_xp_painter_entry
    for (word,) in struct.iter_unpack("<I", br_xp_painter):
        ctx.emit(word)
    assert weapon_name_entry is not None
    ctx.put(weapon_name_site, [B(weapon_name_site, weapon_name_entry)], "Equipment names: assign suffixes through the native string array")
    ctx.put(br_xp_site, [B(br_xp_site, br_xp_entry)], "Battle results: draw the native BR experience award beside the rank")
    ctx.put(mini_site, [B(mini_site, mini_entry)], "Minimap: paint live rare monsters with native pan and rotation")
    assert ancient_mini_entry is not None
    ctx.put(ancient_mini_site, [B(ancient_mini_site, ancient_mini_entry)], "Ancient Ruins: draw the unlocked native minimap only during field exploration")
    ctx.put(hp_card_site, [B(hp_card_site, hp_entries[0])], "Battle: paint live HP on each native target card")
    ctx.put(hp_detail_site, [B(hp_detail_site, hp_entries[1])], "Battle: paint live HP on the native target-union bar")
    ctx.put(ap_detail_site, [B(ap_detail_site, hp_entries[2])], "Battle: paint live AP on the target-name row")
    ctx.put(xp_site, [B(xp_site, xp_entry)], "Check Arts: draw experience columns on the existing panel")
    ctx.put(chest_site, [B(chest_site, chest_entry)], "Area map: draw chest markers on the map canvas")
    ctx.put(overlay_site, [B(overlay_site, overlay_entry) | LINK], "Unit Info: draw Class Route on the right after the native menus")
    ctx.put(keyframe_site, [B(keyframe_site, keyframe_entry)], "Text animator: skip the absent final keyframe while drawing save/menu windows")
    ctx.put(float_keyframe_site, [B(float_keyframe_site, float_keyframe_entry)], "Text animator: clamp a negative keyframe count before insertion")
    ctx.put(panel_site, [B(panel_site, panel_entry)], "Unit Info: draw the Class Route page with the game's canvas")
    ctx.put(append_site, [B(append_site, append_entry)], "Unit Info: append the Class Route command after Check Arts")
    ctx.put(draw_site, [B(draw_site, draw_entry)], "Unit Info: render the Class Route command through the game's text widget")
    # The shared shop renderer also handles equipment: keep its 100 slots.
    item_cap_site = 0x2AA3C00
    ctx.site(item_cap_site, "820c8052")
    item_cap_entry = ctx.here()
    for (word,) in struct.iter_unpack("<I", Path(__file__).with_name("item_cap.bin").read_bytes()):
        ctx.emit(word)
    ctx.put(item_cap_site, [B(item_cap_site, item_cap_entry) | LINK], "Inventory 255: per-item maximum display, preserving equipment slots")
    if WITH_ENEMY_SCALE:
        runpy.run_path(str(Path(__file__).with_name("scale_menu_patch.py")))["install_scale_menu"](ctx)
    runpy.run_path(str(Path(__file__).with_name("awakening_talk_patch.py")))["install_awakening_talk"](ctx)
    # Confirm the completed quick load at the original OK branch. The observer
    # supplies x9 immediately before this branch and the normal path reloads it.
    runpy.run_path(str(Path(__file__).with_name("direct_touch_patch.py")))["install"](ctx)
    loaded_ok = 0x2B58A48
    ctx.site(loaded_ok, "605e40f9")
    loaded_ok_entry = ctx.here()
    ctx.emit(0xB4000049)  # cbz x9, +8
    ctx.emit(B(ctx.here(), 0x2B58A88))
    ctx.emit(0xF9405E60)  # ldr x0, [x19, #0xb8]
    ctx.emit(B(ctx.here(), loaded_ok + 4))
    ctx.put(loaded_ok, [B(loaded_ok, loaded_ok_entry)], "Quick load: acknowledge the native completed-load window")
    # The very-rare award caller keeps the composite item ID in w19. Only
    # table 0x8a contains crafting materials. Preserve the native 100% override.
    drop_site = 0x26B8CC8
    ctx.site(drop_site, "2303971a")
    drop_entry = ctx.here()
    ctx.emit(0x53107E68)  # lsr w8, w19, #16
    ctx.emit(0x51022908)  # sub w8, w8, #0x8a (does not alter NZCV)
    ctx.emit(0x35000048)  # cbnz w8, +8
    ctx.emit(0x110052F7)  # add w23, w23, #20
    ctx.emit(0x1A970323)  # csel w3, w25, w23, eq
    ctx.emit(B(ctx.here(), drop_site + 4))
    ctx.put(drop_site, [B(drop_site, drop_entry)], "Drops: add 20 percentage points to very-rare materials only")

    # The additional-drop caller has already checked ownership of the required
    # key item. Rows 226–285 of table 0x88 are 30 dictionaries and 30 encyclopedias.
    for site, native_select, item_reg, requirement in (
        (0x26B8D80, 0x1A940103, 19, 0xC0),
        (0x26B8DF0, 0x1A950103, 20, 0xCC),
    ):
        ctx.site(site, struct.pack("<I", native_select).hex())
        entry = ctx.here()
        ctx.emit(native_select)                          # csel w3, w8, native_rate, eq
        ctx.emit(0x54000140)                            # b.eq resume: preserve forced 100%
        ctx.emit(0x53107C08 | (item_reg << 5))            # lsr w8, item_id, #16
        ctx.emit(0x51022908)                            # sub w8, w8, #0x8a
        ctx.emit(0x350000E8)                            # cbnz w8, resume: materials only
        ctx.emit(0x794002C8 | ((requirement // 2) << 10))  # ldrh w8, [x22, #requirement]
        ctx.emit(0x51038908)                            # sub w8, w8, #226
        ctx.emit(0x7100ED1F)                            # cmp w8, #59
        ctx.emit(0x52800648)                            # mov w8, #50
        ctx.emit(0x1A839103)                            # csel w3, w8, w3, ls
        ctx.emit(0x7100041F)                            # cmp w0, #1: restore native NZCV
        ctx.emit(B(ctx.here(), site + 4))
        ctx.put(site, [B(site, entry)], "Drops: use 50% for materials gated by a dictionary or encyclopedia")

    # All randomized slots pass through the award function with w19 holding
    # the item ID. Only table 0x8b is capture loot. The empty-slot comparison
    # resets NZCV before the function branches.
    capture_site = 0x26B9128
    ctx.site(capture_site, "f703032a")
    capture_entry = ctx.here()
    ctx.emit(0x2A0303F7)  # mov w23, w3
    ctx.emit(0x53107E68)  # lsr w8, w19, #16
    ctx.emit(0x71022D1F)  # cmp w8, #0x8b
    ctx.emit(0x54000081)  # b.ne resume
    ctx.emit(0x7100CAFF)  # cmp w23, #50
    ctx.emit(0x52800648)  # mov w8, #50
    ctx.emit(0x1A973117)  # csel w23, w8, w23, lo
    ctx.emit(B(ctx.here(), capture_site + 4))
    ctx.put(capture_site, [B(capture_site, capture_entry)], "Drops: use a 50% floor for captured monster items")


def player_union_limits(ctx):
    # The native ally-only clamps cover initialization, member totals,
    # formation recalculation and setters. HP needs two ARM64 instructions.
    hp_sites = (0x26D0030, 0x26D07CC, 0x26D0ACC, 0x26D0BD8,
                0x26D1C24, 0x26E0918, 0x26E0A98, 0x26E2F60)
    ap_sites = (0x26D00B0, 0x26D011C, 0x26D0820, 0x26D0860, 0x26D0B20,
                0x26D0B60, 0x26D0C98, 0x26D0CF8, 0x26D1CF8, 0x26D1D98,
                0x26D35DC, 0x26E0978, 0x26E09D8, 0x26E0AF8, 0x26E0B58,
                0x26E2FA4, 0x26E2FE0)
    for site in hp_sites:
        ctx.site(site, "e2e18452")  # mov w2, #9999
        entry = ctx.here()
        ctx.emit(0x52800002 | ((99999 & 0xFFFF) << 5))  # movz w2, low 16
        ctx.emit(0x72A00002 | ((99999 >> 16) << 5))   # movk w2, high 16
        ctx.emit(B(ctx.here(), site + 4))
        ctx.put(site, [B(site, entry)], "Player union HP: raise the native cap to 99999")
    for site in ap_sites:
        ctx.site(site, "e27c8052")  # mov w2, #999
        ctx.put(site, [0x52800002 | (9999 << 5)], "Player union AP: raise the native cap to 9999")

    # t_union_param feeds the menu and seeds t_union_battle. This work table
    # holds halfwords, and its sum of up to five member HP values fits unsigned.
    ctx.site(0x274CE20, "e2e18452")
    ctx.put(0x274CE20, [0x529FFFE2], "Player union menu: preserve the full member HP sum")
    ctx.site(0x274CE48, "f57c8052")
    ctx.put(0x274CE48, [0x52800015 | (9999 << 5)], "Player union menu: raise AP and AP charge caps")
    for site in (0x26D0004, 0x26D0064):
        ctx.site(site, "2837c079")  # ldrsh w8, [x25, #0x1a]
        ctx.put(site, [0x79403728], "Player union opening: read the unsigned menu HP sum")

    # The sprite renderer normally clamps to the widget's original digit
    # count. Supply an explicit ceiling at the allied HP/AP draw calls.
    number_renderer = 0x2AD0DF0
    hp_draws = (
        (0x2C08BA4, "9320fb97"),  # Main menu
        (0x295997C, "1ddd0594"),  # Battle union status
        (0x2977A54, "e7640594"),  # Battle union detail
        (0x2A03670, "e0350394"),  # Battle command panels
        (0x2A071F8, "fe260394"),
    )
    menu_ap_capacity_draw = 0x2C082C4
    ap_draws = (
        (menu_ap_capacity_draw, "cb22fb97"),
        (0x2C08734, "af21fb97"),  # Main menu AP charge
        (0x2977EFC, "bd630594"),  # Battle union detail AP
    )
    for draws, ceiling, name in ((hp_draws, 99999, "HP"), (ap_draws, 9999, "AP")):
        for site, original in draws:
            ctx.site(site, original)
            entry = ctx.here()
            ctx.emit(0x52800004 | ((ceiling & 0xFFFF) << 5))  # movz w4, low 16
            if ceiling > 0xFFFF:
                ctx.emit(0x72A00004 | ((ceiling >> 16) << 5))  # movk w4, high 16
            if site == menu_ap_capacity_draw:
                # Move the four-digit capacity clear of the native slash.
                ctx.emit(0x710FA05F)  # cmp w2, #1000
                ctx.emit(0x54000063)  # b.lo draw
                ctx.emit(0x1E245010)  # fmov s16, #9.0
                ctx.emit(0x1E302800)  # fadd s0, s0, s16
            ctx.emit(B(ctx.here(), number_renderer))
            ctx.put(site, [B(site, entry) | 0x80000000], f"Player union {name}: draw the full value")

    ctx.site(0x2C08B58, "6233c079")
    ctx.put(0x2C08B58, [0x79403362], "Player union menu HP: read the unsigned display value")


# Reuse the existing per-build stub assembler for the isolated prototype.
def frame_step(ctx):
    menu_test(ctx)
    patch = Path(__file__).with_name("equipment_effects_patch.py")
    runpy.run_path(str(patch))["equipment_effects"](ctx)
    player_union_limits(ctx)


FRAME_STEP = {BUILD: frame_step}

# After the controller accepts the confirm press, w8 is the selected command.
OBS = {BUILD: [
    (0x2934D78, 52, "aa1503e0", "Field HUD: add estimated first-union HP to the focused enemy name"),
    (0x2934F38, 52, "aa1403e0", "Field HUD: retain estimated HP when the enemy has no action prompt"),
    (0x2934EE0, 52 | (1 << 8), "aa1303e0", "Field HUD: add estimated HP after the focused enemy's native action prompt"),
    (0x2CB6428, 50, "bd42ae60", "Quick load: request the native Load Game transition from the active title menu"),
    (0x2B55C90, 50 | (1 << 8), "aa1303f4", "Quick load: select a valid slot and request the native load state"),
    (0x2B58A40, 50 | (2 << 8), "7100081f", "Quick load: verify the successful load window is ready before acknowledging it"),
    (0x2B58A88, 51, "394aaa68", "Field quick load: native completion dispatch"),
    (0x2674288, 49, "1b09aa96", "City restock: snapshot the member's material before the purchase writes"),
    (0x2674308, 49 | (1 << 8), "b900f516", "City restock: observe the actual material increase on the success path"),
    (0x266DA70, 56, "2a1403e0", "Teammate weapons: snapshot both hands before the native city update"),
    (0x266DEBC, 56 | (1 << 8), "1a9f07fc", "Teammate weapons: capture the successful weapon recipe flags"),
    (0x266DA78, 56 | (2 << 8), "7100041f", "Teammate weapons: observe equipped results after the native city update"),
    (0x2A1D1A4, 46, "f9405e60", "Manufacture: active recipe-list input"),
    (0x2A408E0, 46, "f9405e60", "Improve: active recipe-list input"),
    (0x26B1344, 44 | (5 << 8), "39405908", "Bestiary kills: commit scripted victory only when ctrl_win bypasses ordinary rewards"),
    (0x26AFEAC, 44 | (0 << 8), "b900467f", "Bestiary kills: begin a new native battle transaction"),
    (0x273F078, 44 | (1 << 8), "2a1303e1", "Bestiary kills: observe exact enemy config before native kill-count registration"),
    (0x26B139C, 44 | (2 << 8), "f94002a8", "Bestiary kills: commit after native victorious rewards before result panel"),
    (0x26B050C, 44 | (3 << 8), "b900029f", "Bestiary kills: discard uncommitted battle on native cleanup"),
    (0x26B0F18, 44 | (3 << 8), "b90002c8", "Bestiary kills: discard pending records on native loss branch"),
    (0x26EE2B4, 44 | (4 << 8), "528023a0", "Bestiary kills: clear records with native new-game progress reset"),
    (0x27662E0, 43 | (0 << 8), "0b150115", "Skill experience: scale new award before native accumulation and level checks, path 0"),
    (0x276E510, 43 | (1 << 8), "0b150115", "Skill experience: scale new award before native accumulation and level checks, path 1"),
    (0x2772030, 43 | (2 << 8), "0b150115", "Skill experience: scale new award before native accumulation and level checks, path 2"),
    (0x2768CC4, 43 | (3 << 8), "0b150102", "Skill experience: scale new award before native accumulation and level checks, path 3"),
    (0x2768F7C, 43 | (4 << 8), "0b130102", "Skill experience: scale new award before native accumulation and level checks, path 4"),
    (0x276B0C8, 43 | (5 << 8), "0b150102", "Skill experience: scale new award before native accumulation and level checks, path 5"),
    (0x276B5AC, 43 | (6 << 8), "0b130102", "Skill experience: scale new award before native accumulation and level checks, path 6"),
    (0x276F610, 43 | (7 << 8), "0b150102", "Skill experience: scale new award before native accumulation and level checks, path 7"),
    (0x276FC98, 43 | (8 << 8), "0b140102", "Skill experience: scale new award before native accumulation and level checks, path 8"),
    (0x2775C64, 43 | (9 << 8), "0b150102", "Skill experience: scale new award before native accumulation and level checks, path 9"),
    (0x27763CC, 43 | (10 << 8), "0b140102", "Skill experience: scale new award before native accumulation and level checks, path 10"),
    (0x2765B64, 43 | (11 << 8), "0b160156", "Skill experience: scale the signed weapon variant award before native accumulation"),
    (0x27675E4, 43 | (12 << 8), "0b130153", "Skill experience: scale the signed weapon variant award in the additive helper"),
    (0x2CFDA24, 42, "b94046a8", "Tracking: restore per-slot targets after validated full save deserialization"),
    (0x2D559B4, 41, "6b09011f", "AwakeningTalk: only character-specific town-entry wait thresholds"),
    (0x2BFB5A4, 39, "7100251f", "Main menu: open Enemy Multipliers for the added command"),
    (0x2C0029C, 40 | (1 << 8), "f9400268", "Main menu: capture the native row positions after layout"),
    (0x26DE198, 36, "2a1303e0", "Enemy scaling: effective maximum HP from unscaled attributes"),
    (0x26DBBFC, 36 | (2 << 8), "b9001ad4", "Enemy scaling: initialize full current HP from scaled attributes"),
    (0x26DFBCC, 36 | (2 << 8), "b9001ad4", "Enemy scaling: initialize percentage current HP from scaled attributes"),
    (0x26D05A0, 36 | (1 << 8), "d10143ff", "Enemy scaling: reconcile member HP before native union totals"),
    (0x278C2A0, 37, "2a1503e0", "Enemy scaling: damage and healing before action application"),
    (0x267FD08, 37 | (1 << 8), "6b0a013f", "Enemy scaling: permit the original enemy healing range"),
    (0x28D28F8, 34, "f9403a88", "Shop: observe the native shop menu owner"),
    (0x2AB3CD0, 35, "39408328", "Trade: inspect generic item row draw"),
    (0x2A6CEA0, 32, "b9455a68", "Minimap: supply live rare-monster world positions after the native map background"),
    (0x2A6CC94, 55, "39538268", "Ancient Ruins: check the current floor before overriding the minimap draw branch"),
    (0x29199BC, 57, "31000aff", "Ancient Ruins: allow the native Y-key area map without a map fragment"),
    (0x29EF64C, 31, "f9415668", "Battle: supply native enemy HP text handles for a target card"),
    (0x29F3A8C, 31 | (1 << 8), "f9401a88", "Battle: supply native enemy HP text handles for target-union details"),
    (0x29F4274, 31 | (1 << 8), "f9412288", "Battle: supply the enemy AP painter frame at the target name"),
    (0x2C632C0, 27, "71000d1f", "Unit Info: open the Class Route viewer for command 4"),
    (0x2AE9B78, 28, "aa0003f3", "Unit Info: supply the Class Route model before the game draws"),
    (0x2C80498, 29, "b9022a68", "Check Arts: reset the row identity list when the game rebuilds it"),
    (0x2C805F0, 29 | (1 << 8), "b94002c0", "Check Arts: capture the native category ID"),
    (0x2C81978, 29 | (2 << 8), "2a1a03e0", "Check Arts: capture the native individual art ID"),
    (0x2C83F78, 29 | (3 << 8), "2a1703e2", "Check Arts: collect a visible row from the first text column"),
    (0x2C84860, 29 | (3 << 8), "2a1703e2", "Check Arts: collect a visible row from the second text column"),
    (0x2C85678, 29 | (4 << 8), "394fa2a8", "Check Arts: publish the visible experience rows"),
    (0x1F23264, 48 | (4 << 8), "aa1703e1", "Game frame: supply overlays, title return, position records and area jumps"),
    (0x2C61B8C, 33, "394aa269", "Unit Info: observe the native equipment overview and selected unit"),
    (0x2C986EC, 59, "2a1703e1", "Unit Info: append the selected teammate's growth focus to the native race text"),
    (0x2AFDE10, 30, "6d5523e9", "Area map: prepare chest markers for the current pan and zoom"),
    (0x27150A0, 53 | (4 << 8), "2a1303e0", "Inventory: successful strict item grant"),
    (0x2715358, 53 | (1 << 8), "39001337", "Inventory: store the clamped quantity of a saturating grant"),
    (0x27153A4, 53, "39001338", "Inventory: store the full quantity of a saturating grant"),
    (0x271376C, 53 | (2 << 8), "2a1403e0", "Inventory: successful accessory grant"),
    (0x2713BB8, 53 | (3 << 8), "7100001f", "Inventory: weapon grant result"),
    (0x2713D2C, 53 | (3 << 8), "7100001f", "Inventory: alternate weapon grant result"),
    (0x2811C6C, 54, "a9447bfd", "Equipment names: look up suffixes after native text resolution"),
]}
OBS[BUILD] += runpy.run_path(str(Path(__file__).with_name("battle_skill_xp_patch.py")))["OBSERVATIONS"]

OBS[BUILD] += runpy.run_path(str(Path(__file__).with_name("direct_touch_patch.py")))["OBSERVATIONS"]

if not WITH_ENEMY_SCALE:
    OBS[BUILD] = [entry for entry in OBS[BUILD] if (entry[1] & 255) not in (36, 37, 39, 40)]

# Player shared inventory uses an unsigned byte at t_party_item +4.
# Keep +5 acquisition history, NPC upgrade bags and +/-100 UI steps unchanged.
CUTS = {BUILD: [
    # Keep title initialization and fade cleanup; use its normal returning-title
    # destination (2) instead of the first boot-branding state (17).
    (0x2CB54B8, "28028052", "48008052", "Startup: bypass branding panels after native title initialization"),
    # Switch retains the PC bExSettingUseAllMemberEquip path. Enable its
    # command gate and keep the native party membership and equipment checks.
    (0x2C68E9C, "0ae14239", "2a008052", "Unit menu: enable native equipment changes for party members"),
    (0x2714288, "820c8052", "e21f8052", "Inventory 255: Grant notification quantity bound"),
    (0x2714F80, "e203152a", "e21f8052", "Inventory 255: Strict grant input bound"),
    (0x2714FD4, "3f8d0171", "3ff90371", "Inventory 255: Strict grant resulting stack bound"),
    (0x27150BC, "820c8052", "e21f8052", "Inventory 255: Shared grant quantity validation"),
    (0x27152D4, "970c8052", "f71f8052", "Inventory 255: Saturating grant input and stack cap"),
    (0x2715330, "1f970171", "1f030471", "Inventory 255: Saturating grant overflow threshold"),
    (0x2719FBC, "820c8052", "e21f8052", "Inventory 255: Remove quantity input bound"),
    (0x271A014, "5f8d0171", "5ff90371", "Inventory 255: Remove resulting stack bound"),
    (0x2705408, "820c8052", "e21f8052", "Inventory 255: Recipe consumption quantity validation"),
    (0x2AB761C, "890c8052", "e91f8052", "Inventory 255: Shop purchase remaining capacity"),
    (0x2AB89B4, "840c8052", "e41f8052", "Inventory 255: Quantity selector maximum"),
    (0x2AB89EC, "890c8052", "e91f8052", "Inventory 255: Shop quantity selector remaining capacity"),
    (0x2AAE320, "1f900171", "1ffc0371", "Inventory 255: Shop refuses further buying only at 255"),
]}
