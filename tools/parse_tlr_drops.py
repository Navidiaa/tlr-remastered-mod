#!/usr/bin/env python3
"""Export Switch 1.0.1 monster drops from decoded PLAN_BTL_DT game resources.

For advanced use with your own decoded tables. No game data is bundled.
Each slot stays separate: different slots can award the same item independently.
"""
import argparse
import csv
import hashlib
import json
import struct
from collections import Counter
from pathlib import Path

PROJECT = Path(__file__).resolve().parents[1]
WORK = PROJECT / 'local/drop-tables'
SLOTS = (
    ('surely', '必掉', 0x90), ('normal1', '普通1', 0x98),
    ('normal2', '普通2', 0xA0), ('rare', '稀有', 0xA8),
    ('veryrare', '极稀有', 0xB0), ('tuika1', '追加1', 0xB8),
    ('tuika2', '追加2', 0xC4),
)
WORDS = {0x7F: 0x25, 0x88: 0x2C, 0x89: 0x2D, 0x8A: 0x2E, 0x8B: 0x2F}


def clean_text(text):
    result, i = [], 0
    while i < len(text):
        c = ord(text[i])
        if c == 0xE00B:
            break
        if c == 0xE01B:
            i += 3
            continue
        if c == 0xE003:
            result.append('\n')
        elif c and c != 0xFFFF and not 0xE000 <= c <= 0xE0FF:
            result.append(text[i])
        i += 1
    return ''.join(result).strip()


class Tables:
    def __init__(self, root):
        self.schema = json.loads((root / 'table_schema.json').read_text())
        self.index = json.loads((root / 'strings_index.json').read_text())
        self.strings = (root / 'strings.bin').read_bytes()
        self.data, self.labels = {}, {}
        for t in self.schema:
            prefix = root / 'tables' / f'{t["id"]:03x}_{t["name"]}'
            self.data[t['id']] = prefix.with_suffix('.bin').read_bytes()
            self.labels[t['id']] = json.loads(prefix.with_suffix('.rows.json').read_text())
            assert len(self.data[t['id']]) == t['stride'] * t['count']

    def row(self, table, index):
        t = self.schema[table]
        if index < 0 or index >= t['count']:
            raise ValueError(f'Invalid table {table:#x} row {index}')
        return self.data[table][index * t['stride']:(index + 1) * t['stride']]

    def text(self, word_table, row):
        if row < 0:
            return ''
        sid, = struct.unpack_from('<I', self.row(word_table, row))
        if sid == 0xFFFFFFFF:
            return ''
        offset, length = self.index[sid]
        return clean_text(self.strings[offset:offset + length].decode('utf-16le'))

    def item(self, composite):
        table, index = composite >> 16, composite & 0xFFFF
        name_index, = struct.unpack_from('<h', self.row(table, index))
        return dict(id=composite, table=table, row=index,
                    name=self.text(WORDS[table], name_index))


def probability_row(rows, defeat_counter, before_award=True):
    """Native 26B8B30 uses counter+1; end-of-battle bonus uses counter itself."""
    value = defeat_counter + int(before_award)
    for i, row in enumerate(rows):
        if i == len(rows) - 1 or value < row['defeat_threshold']:
            return i
    raise AssertionError('No probability row')


def export(root, out):
    t = Tables(root)
    assert t.schema[0x103]['stride'] == 208
    assert t.schema[0x62]['stride'] == 16
    out.mkdir(parents=True, exist_ok=True)
    odds = []
    for i in range(t.schema[0x62]['count']):
        r = t.row(0x62, i)
        chain, exp, defeat = struct.unpack_from('<HHH', r)
        odds.append(dict(row=i, chain_threshold_metadata=chain, experience_metadata=exp,
                         defeat_threshold=defeat,
                         normal1=r[6], normal2=r[7], rare=r[8], veryrare=r[9],
                         bonus_items=r[10], bonus_per_item_max=r[11],
                         money_percent=struct.unpack_from('<H', r, 12)[0]))
    monsters, reverse, counts = [], {}, Counter()
    for i in range(t.schema[0x103]['count']):
        r = t.row(0x103, i)
        chara, = struct.unpack_from('<h', r)
        name = ''
        if 0 <= chara < t.schema[0x106]['count']:
            name_id, = struct.unpack_from('<h', t.row(0x106, chara))
            name = t.text(0x24, name_id)
        monster = dict(row=i, name=name, character_row=chara, rare=bool(r[4]),
                       boss=bool(r[5]), base_money=struct.unpack_from('<H', r, 0x8C)[0], drops=[])
        for key, label, off in SLOTS:
            composite, = struct.unpack_from('<I', r, off)
            if composite == 0xFFFFFFFF:
                continue
            item = t.item(composite)
            drop = dict(slot=key, category=label, item=item,
                        equipment_level=struct.unpack_from('<b', r, off + 4)[0],
                        base_quantity=r[off + 5])
            if key == 'surely':
                drop['probability'] = dict(kind='guaranteed', percent=100)
            elif key.startswith('tuika'):
                condition_id, = struct.unpack_from('<h', r, off + 8)
                drop['probability'] = dict(kind='conditional', percent=r[off + 6])
                drop['required_item'] = t.item((0x88 << 16) | condition_id) if condition_id >= 0 else None
            else:
                values = [row[key] for row in odds]
                drop['probability'] = dict(kind='battle_defeat_counter', minimum=min(values),
                                           maximum=max(values), column=key)
            monster['drops'].append(drop)
            counts[key] += 1
            entry = reverse.setdefault(str(composite), dict(item=item, sources=[]))
            entry['sources'].append(dict(monster_row=i, monster_name=name, **drop))
        monsters.append(monster)
    metadata = dict(build_id='3a8d0f8ee79cf08a48e975dbcb8de5ff',
                    table=0x103, stride=208, monster_records=len(monsters),
                    monsters_with_drops=sum(bool(m['drops']) for m in monsters),
                    drop_slots=sum(counts.values()), unique_items=len(reverse), slots=dict(counts),
                    source='Base PLAN_BTL_DT_US.uasset + patch PLAN_BTL_DT_US.uexp',
                    monster_table_sha256=hashlib.sha256(t.data[0x103]).hexdigest(),
                    actual_battle_results_observed=False)
    for filename, data in (
        ('monster_drops.json', dict(metadata=metadata, monsters=monsters)),
        ('item_sources.json', list(reverse.values())),
        ('drop_probabilities.json', odds),
    ):
        (out / filename).write_text(json.dumps(data, ensure_ascii=False, indent=2))
    with (out / 'monster_drops.csv').open('w', encoding='utf-8-sig', newline='') as f:
        writer = csv.writer(f)
        writer.writerow(['怪物名称', '掉落物品', '类别', '基础数量', '概率', '需要持有', '装备等级', '配置编号'])
        for m in monsters:
            for d in m['drops']:
                p = d['probability']
                rate = (f'{p["minimum"]}–{p["maximum"]}%（本场击破档位）'
                        if p['kind'] == 'battle_defeat_counter' else f'{p["percent"]}%')
                required = d.get('required_item')
                writer.writerow([m['name'], d['item']['name'], d['category'], d['base_quantity'],
                                 rate, required['name'] if required else '', d['equipment_level'], m['row']])
    print(json.dumps(metadata, ensure_ascii=False, indent=2))
    return metadata


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--resources', type=Path, default=WORK / 'resources_patched')
    parser.add_argument('--out', type=Path, default=WORK / 'export')
    args = parser.parse_args()
    export(args.resources, args.out)
