#!/usr/bin/env python3
"""Read omitted effects from the Switch 1.0.1 equipment and passive tables."""

import argparse
from collections import Counter
from pathlib import Path
import re
import struct

from parse_tlr_drops import Tables


COLOR = "\ue01b\u99c7\uffff"  # RGBA C7 99 FF FF
COLOR_END = "\ue01c"

STATS = (
    ("HP上限", "hp"), ("AP上限", "max ap"), ("初始AP", "initial ap"),
    ("力量", "str"), ("智力", "int"), ("速度", "spd"), ("毅力", "unique stat"),
)

# Name fragments identify the mechanic that the stock effect line already
# describes. Read the quantities from the game fields, not the display tiers.
PASSIVES = (
    (0x1a, "武器伤害", r"\[weapon\]", "%"),
    (0x1b, "物理追加攻击", r"\[phys(?:ical)?\]\s*extra hit", "次"),
    (0x1c, "术法追加攻击", r"\[mys(?:tic)?\]\s*extra hit", "次"),
    (0x1d, "物理减伤", r"\[phys(?:ical)?\][^/]*resist", "%"),
    (0x1e, "术法减伤", r"\[mys(?:tic)?\][^/]*resist", "%"),
    (0x1f, "物理闪避", r"evasion|\[phys(?:ical)?\]\s*eva", "%"),
    (0x20, "术法闪避", r"evasion|\[mys(?:tic)?\]\s*eva", "%"),
    (0x21, "武技威力", r"combat arts", "%"),
    (0x22, "术法威力", r"mystic arts", "%"),
    (0x23, "道具技威力", r"item arts", "%"),
    (0x24, "武器技威力", r"weapon arts", "%"),
    (0x25, "固有技威力", r"unique arts", "%"),
    (0x26, "AP消耗", r"ap cost cut", ""),
    (0x27, "增益持续", r"buff duration|status control", "回合"),
    (0x28, "减益持续", r"debuff duration|status control", "回合"),
    (0x60, "士气提升量", r"morale up|morale control", "%"),
    (0x61, "士气削减量", r"morale down|morale control", "%"),
    (0x62, "暴击触发率", r"trigger rate", "%"),
    (0x63, "暴击进攻成功率", r"(critical offense|c\.offense)[^/]*success", "%"),
    (0x64, "暴击防御成功率", r"(critical defense|c\.defense)[^/]*success", "%"),
    (0x65, "附加状态触发率", r"added effect.*occurrence", "%"),
    (0x66, "中毒减伤", r"poison resist", "%"),
    (0x67, "强击效果", r"mighty bludgeon|power play", "%"),
    (0x68, "减速效果", r"slowdown", "%"),
    (0x80, "受伤时回复AP", r"on damage", ""),
    (0x81, "击倒时回复AP", r"on termination", ""),
)

FAMILIES = (
    (0x0d, "持法", (("单手", "one-handed"), ("双手握持", "power grip"),
                        ("双持", "dual wield"), ("双手", "two-handed"),
                        ("四臂持握", "sovani wield"), ("四臂单手", "sovani wield"),
                        ("四臂双手", "sovani wield"))),
    (0x14, "武器", (("剑", "sword"), ("刀", "katana"), ("斧", "axe"),
                      ("锤", "hammer"), ("枪", "spear"), ("杖", "staff"))),
    (0x31, "攻", (("斩", "slash"), ("打", "bludgeon"), ("冲", "maul"), ("贯", "pierce"))),
    (0x35, "防", (("斩", "slash"), ("打", "bludgeon"), ("冲", "maul"), ("贯", "pierce"))),
    (0x39, "攻", (("火", "flame"), ("雷", "thund(?:er|r)"), ("冰", "frost"),
                    ("酸", "lytic"), ("毒", "venom"))),
    (0x3e, "防", (("火", "flame"), ("雷", "thund(?:er|r)"), ("冰", "frost"),
                    ("酸", "lytic"), ("毒", "venom"))),
    (0x46, "威力", (("突击", "invo"), ("狙击", "evo"), ("工作", "hex"),
                       ("救助", "remed"), ("战术", "psionic"), ("战略", "ward"),
                       ("禁忌", "arcana"))),
    (0x4d, "抵抗", (("突击", "invo"), ("狙击", "evo"), ("工作", "hex"),
                       ("救助", "remed"), ("战术", "psionic"), ("战略", "ward"),
                       ("禁忌", "arcana"))),
    (0x54, "威力", (("药草", "herbs"), ("药水", "lotions"), ("药剂", "potions"),
                       ("爆弹", "explosives"), ("碎片", "shards"), ("陷阱", "traps"))),
    (0x5a, "抵抗", (("药草", "herbs"), ("药水", "lotions"), ("药剂", "potions"),
                       ("爆弹", "explosives"), ("碎片", "shards"), ("陷阱", "traps"))),
)

EXPERIENCE = (
    ((0x46, 0x47, 0x48, 0x49), "全类别经验",
     ("持法经验", "武器种类经验", "术法类别经验", "道具类别经验")),
    ((0x4a, 0x4d, 0x4e), "全招式经验", ("武技经验", "术法经验", "道具技经验")),
)

BREEDS = (
    "米特拉", "雅玛", "迦南", "索瓦尼", "兽人", "术法怪", "禽类怪", "地行虫类",
    "飞虫类", "翼虫类", "妖精类", "植物类", "陆龙类", "战龙类", "飞龙类",
    "暗魔类", "大魔类", "迦南族", "人造人", "迅猛龙", "魔狼", "奇美拉", "九头蛇",
    "小恶魔", "邪恶蜥蜴", "阿兹达哈", "恶魔", "蝎狮", "蟹", "巨蜘蛛", "大陆虫",
    "大甲壳飞虫", "跳蛙", "带鱼", "蝴蝶", "阿米巴", "飞虫", "秃鹰", "飞龙",
    "魔人", "卑劣植物", "树人", "眼魔", "龙", "巨人", "白化迦南族", "幽魂", "神祖", "偶像", "未知种族",
)
BREED_TEXT_ALIASES = {44: "giant", 49: "unknown"}

IMMUNITIES = {
    0x55: {6: ("沉默", "silence"), 7: ("中毒", "poison"), 11: ("诅咒", "curse"),
           13: ("魅惑", "enthrall"), 44: ("初始AP下降", "charge down"),
           46: ("力量下降", "str down"), 48: ("智力下降", "int down")},
    0x57: {5: ("即死", "blackout|ko"), 8: ("石化", "petrif"), 9: ("灼伤", "burn"),
           10: ("感电", "shock"), 11: ("冻结", "freez|frozen"), 12: ("酸蚀", "acid")},
}
EXTRA_IMMUNITIES = (
    (0x69, "免疫强击", r"mighty bludgeon|power play"),
    (0x6a, "免疫减速", r"slowdown"),
)
WEAPON_DISPLAY_OVERRIDES = {1492: 1027, 1493: 1027, 1494: 1027}


def s16(row, offset):
    return struct.unpack_from("<h", row, offset)[0]


def experience_effects(equipment, kind):
    # A main weapon's stock coefficient of 1 supplies the base award.
    # Shields and accessories can add experience to that award.
    if kind == "weapon":
        return []
    entries = []
    for offsets, all_label, labels in EXPERIENCE:
        values = [equipment[offset] for offset in offsets]
        if values[0] and len(set(values)) == 1:
            entries.append(f"{all_label}+{values[0] * 100}%")
        else:
            entries.extend(f"{label}+{value * 100}%" for label, value in zip(labels, values) if value)
    bias = equipment[0x4c] - equipment[0x4b]
    if bias:
        direction = "力量" if bias > 0 else "速度"
        entries.append(f"{direction}派生经验+{abs(bias) * 100}%")
    return entries


def hidden_effects(tables, equipment, kind, display_effect=None):
    effect = s16(equipment, 0x28)
    if not 0 <= effect < tables.schema[0x54]["count"]:
        return []
    passive = tables.row(0x54, effect)
    display = passive if display_effect is None else tables.row(0x54, display_effect)
    stock = tables.text(0x21, s16(display, 0)).lower()
    entries = experience_effects(equipment, kind)

    attack_success, guard_success = equipment[0x40], equipment[0x42]
    success = [f"{label}{rate}%" for label, rate in (("攻", attack_success), ("防", guard_success))
               if rate and rate != 80]
    if success:
        entries.append(f"暴击成功{'·'.join(success)}")

    for index, (label, english) in enumerate(STATS):
        value = passive[4 + index]
        # The accessory panel already draws the first six bonuses as stats.
        if value and (kind != "accessory" or index == 6):
            if not re.search(rf"\b{english}\b\s*\+", stock):
                entries.append(f"{label}+{value}%")

    for offset, label, shown, unit in PASSIVES:
        if passive[offset] and not re.search(shown, stock):
            sign = "-" if offset in (0x26, 0x28) else "+"
            entries.append(f"{label}{sign}{passive[offset]}{unit}")

    for start, mode, labels in FAMILIES:
        for offset, (label, english) in enumerate(labels, start):
            if not passive[offset]:
                continue
            shown = (
                rf"\b{english}[^/]*\b(?:def|defense|resist)\b" if mode in ("防", "抵抗")
                else rf"\b{english}[^/]*\+" if mode in ("持法", "武器") else rf"\[{english}[^\]]*\]"
            )
            if not re.search(shown, stock):
                effect_name = f"{label}威力" if mode in ("持法", "武器") else label + mode
                entries.append(f"{effect_name}+{passive[offset]}%")

    for id_offset, value_offset in ((0x2a, 0x2c), (0x2e, 0x30)):
        target = s16(passive, id_offset)
        value = passive[value_offset]
        if value and 0 <= target < len(BREEDS):
            name = tables.text(0x3b, s16(tables.row(0x105, target), 0))
            shown_names = (name.lower(), BREED_TEXT_ALIASES.get(target))
            if name and not any(label and f"[{label}]" in stock for label in shown_names):
                entries.append(f"对{BREEDS[target]}伤害+{value}%")
    for offset, table in ((0x6c, 0x57), (0x6e, 0x55)):
        status = IMMUNITIES[table].get(s16(passive, offset))
        if status:
            label, english = status
            if not re.search(rf"immunity:[^/]*(?:{english})", stock):
                entries.append(f"免疫{label}")
    for offset, label, english in EXTRA_IMMUNITIES:
        if passive[offset] and not re.search(rf"(?=[^/]*immunity)(?=[^/]*(?:{english}))", stock):
            entries.append(label)
    return entries


def encode(entries):
    # Keep native wrapping opportunities and color the complete suffix.
    return (COLOR + " / ".join(entries) + COLOR_END).encode("utf-16-le")


def visible_equipment(tables):
    for index in range(tables.schema[0x7f]["count"]):
        row = tables.row(0x7f, index)
        category_id = s16(row, 0x24)
        if row[0x22] or not 0 <= category_id < tables.schema[0x7e]["count"]:
            continue
        category = tables.row(0x7e, category_id)
        if not any(category[6:14]):
            continue
        kind = "accessory" if category[13] else "shield" if category[12] else "weapon"
        yield index, row, kind


def build(tables):
    count = tables.schema[0x7f]["count"]
    offsets = [0] * count
    payload = bytearray()
    counts = Counter()
    records = {}
    for index, row, kind in visible_equipment(tables):
        entries = hidden_effects(tables, row, kind, WEAPON_DISPLAY_OVERRIDES.get(index))
        if not entries:
            continue
        encoded = encode(entries)
        if encoded not in records:
            records[encoded] = 4 * (count + 1) + len(payload)
            payload += struct.pack("<H", len(encoded) // 2) + encoded
        offsets[index] = records[encoded]
        counts[kind] += 1
    return struct.pack(f"<{count + 1}I", count, *offsets) + payload, counts


def experience_name_header(tables):
    suffix_ids = {}
    row_tags = {}
    for index, row, kind in visible_equipment(tables):
        entries = experience_effects(row, kind)
        if not entries:
            continue
        suffix = COLOR + " · " + " · ".join(entries) + COLOR_END
        row_tags[index] = suffix_ids.setdefault(suffix, len(suffix_ids) + 1)
    # Native name tags reserve 0 for no suffix and 31 for conflicting rows.
    assert len(suffix_ids) < 31
    lines = ["// Generated by mod_tools/build_tlr_hidden_equipment_effects.py."]
    for suffix, tag in suffix_ids.items():
        units = struct.iter_unpack("<H", suffix.encode("utf-16-le"))
        literals = ", ".join(f"0x{unit:04x}" for (unit,) in units)
        lines.append(f"static const uint16_t tlr_equipment_xp_suffix_{tag}[] = {{{literals}, 0}};")
    lines.extend(("", "static const uint16_t *const tlr_equipment_xp_suffixes[] = {", "    NULL,"))
    lines.extend(f"    tlr_equipment_xp_suffix_{tag}," for tag in suffix_ids.values())
    lines.extend(("};", "", "static const uint8_t tlr_equipment_xp_rows[] = {"))
    lines.extend(f"    [{item}] = {tag}," for item, tag in row_tags.items())
    lines.extend(("};", ""))
    return "\n".join(lines)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("resources", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--name-header", type=Path)
    args = parser.parse_args()
    tables = Tables(args.resources)
    blob, counts = build(tables)
    args.output.write_bytes(blob)
    if args.name_header:
        header = experience_name_header(tables)
        if not args.name_header.is_file() or args.name_header.read_text() != header:
            args.name_header.write_text(header)
    print(f"Hidden equipment effects: {dict(counts)} ({len(blob)} bytes)")
