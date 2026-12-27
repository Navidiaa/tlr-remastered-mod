"""Generate editable TLR catalogs and native menu objects. No game files needed."""
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / ".build"
CATALOGS = ("bestiary", "dig_map", "field_hud", "item_sources", "travel", "monster_targets", "quest")


def run(*args, **kwargs):
    subprocess.run(list(map(str, args)), check=True, **kwargs)


def update(path, contents):
    if isinstance(contents, str):
        contents = contents.encode()
    if not path.exists() or path.read_bytes() != contents:
        path.parent.mkdir(parents=True, exist_ok=True)
        temp = path.with_suffix(path.suffix + ".new")
        temp.write_bytes(contents)
        temp.replace(path)


def read_json(name):
    return json.loads((ROOT / "data" / (name + ".json")).read_text())


def generate_data(host, profile):
    for name in CATALOGS:
        obj = read_json(name)
        if name == "quest" and [e["number"] for e in obj["entries"]] != list(range(1, 71)):
            raise ValueError("quest.json 的任务编号必须从 1 连续到 70")
        body = json.dumps(obj, ensure_ascii=False, separators=(",", ":"), allow_nan=False)
        lines = [json.dumps(body[i:i + 1600], ensure_ascii=False).replace("??", r"\?\?")
                 for i in range(0, len(body), 1600)]
        key = "map_travel" if name == "travel" else name
        update(host / f"tlr_{key}_data.h", f"static const char tlr_{name}_json[] =\n" +
               "\n".join(lines) + ";\n")
    obj = read_json("equipment_effects")
    count = obj["count"]
    offsets = [0] * count
    records, payload = {}, bytearray()
    for row, effects in sorted(obj["effects"].items(), key=lambda e: int(e[0])):
        if not 0 <= int(row) < count or not effects:
            raise ValueError(f"无效装备行 {row}")
        text = ("\ue01b\u99c7\uffff" + effects + "\ue01c").encode("utf-16-le")
        if text not in records:
            records[text] = 4 * (count + 1) + len(payload)
            payload += struct.pack("<H", len(text) // 2) + text
        offsets[int(row)] = records[text]
    update(profile / "equipment_effects_index.bin", struct.pack(f"<{count+1}I", count, *offsets) + payload)
    if not read_json("chests")["maps"]:
        raise ValueError("chests.json 缺少地图")


def elf_text(path):
    blob = path.read_bytes()
    if blob[:6] != b"\x7fELF\x02\x01":
        raise ValueError(f"不是 ELF64 目标文件 {path}")
    table, = struct.unpack_from("<Q", blob, 40)
    size, count, names_index = struct.unpack_from("<HHH", blob, 58)
    entries = [struct.unpack_from("<IIQQQQIIQQ", blob, table + size * i) for i in range(count)]
    names = entries[names_index]
    strings = blob[names[4]:names[4] + names[5]]
    sections = {strings[e[0]:].split(b"\0", 1)[0]: e for e in entries}
    if b".rela.text" in sections or b".rel.text" in sections or b".text" not in sections:
        raise ValueError(f"{path.name} 的 .text 必须自包含，不能有外部重定位")
    text = sections[b".text"]
    return blob[text[4]:text[4] + text[5]]


def compile_guest(host, profile):
    profile.mkdir(parents=True, exist_ok=True)
    generate_data(host, profile)
    for f in sorted((ROOT / "profile").iterdir()):
        if f.suffix in {".py", ".tsv"}:
            update(profile / f.name, f.read_bytes())
        elif f.suffix in {".S", ".c"}:
            flags = ["-O2", "-ffreestanding", "-ffixed-x18", "-fno-stack-protector"] if f.suffix == ".c" else []
            if f.stem == "rare_minimap_draw":
                flags.append("-fno-math-errno")
            obj = profile / (f.stem + ".o")
            run("xcrun", "clang", "-target", "aarch64-none-elf", *flags, "-I", host, "-I", ROOT / "runtime/dm/host", "-c", f, "-o", obj)
            update(obj.with_suffix(".bin"), elf_text(obj))
    # Upstream caches on patches.py. Include all indirectly loaded code and tables.
    digest = hashlib.sha256(os.getenv("DM_TLR_WITH_ENEMY_SCALE", "1").encode())
    for f in sorted(profile.iterdir()):
        if f.suffix in {".py", ".bin"}:
            digest.update(f.name.encode())
            digest.update(f.read_bytes())
    patch = profile / "patches.py"
    update(patch, patch.read_text() + "\n# Mod inputs: " + digest.hexdigest() + "\n")


def test():
    base = BUILD / "tests"
    host = base / "host"
    overlay = ROOT / "runtime/dm/host"
    compile_guest(host, base / "profile")
    tests = sorted((ROOT / "tests").glob("test_tlr_*.[cm]"))
    tests.append(ROOT / "runtime/dm/ios/tests/test_button_latch.c")
    for source in tests:
        print("→", source.name, flush=True)
        flags = ["-fobjc-arc", "-framework", "Foundation"] if source.suffix == ".m" else []
        exe = base / source.stem
        run("xcrun", "clang", "-I", host, "-I", overlay, *flags, source, "-o", exe)
        run(exe, cwd=base)
    print(f"{len(tests)} 项测试通过。ARM64 补丁和离线索引已生成。")
