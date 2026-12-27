#!/usr/bin/env python3
"""Build TLR Mod against a pinned nxnative checkout and the player's own local files."""
import argparse
import fcntl
import os
from pathlib import Path
import platform
import re
import shutil
import struct
import subprocess
import sys
import tempfile

from prepare import ROOT, BUILD, run, update, compile_guest, generate_data, test
from ensure_tlr_startup_skip import ensure

ENGINE = BUILD / "nxnative"
WORK = BUILD / "work"
TITLE = "0100AC800D022000"
PROFILE = WORK / "profile" / TITLE
UPSTREAM = "https://github.com/seedds/nxnative.git"
REVISION = "ab20f4af54c1ca706ce86643200c67c45dfa0163"
# Both entries in this revision's dm/gfx/tools/dmsh_chain.lock use this toolchain.
METAL = "Apple metal version 32023.922 (metalfe-32023.922.4)"
IDS = {
    "main": "3a8d0f8ee79cf08a48e975dbcb8de5ff",
    "sdk": "b2872a7bcc589969fb7afb8e372414e4",
    "subsdk0": "b9c00c0216af9b5b7f958ddbd25271c8",
}
MARKER = "TLR/Content/Paks/TLR-Switch.pak"


def engine():
    if not ENGINE.exists():
        print("首次编译，下载固定版本的 nxnative …", flush=True)
        with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
            dest = Path(tmp) / "checkout"
            run("git", "init", "-q", dest)
            run("git", "-C", dest, "config", "core.autocrlf", "false")
            run("git", "-C", dest, "fetch", "--depth=1", "--no-tags", UPSTREAM, REVISION)
            run("git", "-C", dest, "checkout", "-q", "--detach", REVISION)
            dest.rename(ENGINE)
    sha = subprocess.check_output(["git", "-C", ENGINE, "rev-parse", "HEAD"], text=True).strip()
    if sha != REVISION:
        raise ValueError("nxnative 版本错误，请移走 .build/nxnative 再构建。")
    # This tree is disposable. The sources to edit live under runtime/ and profile/.
    for f in (ROOT / "runtime").rglob("*"):
        if f.is_file() and not f.name.startswith(".") and "__pycache__" not in f.parts:
            dst = ENGINE / f.relative_to(ROOT / "runtime")
            update(dst, f.read_bytes())
            dst.chmod(0o755 if f.stat().st_mode & 0o111 else 0o644)


def check_image(image):
    """Check nxnative's unencrypted DMROMFS1 index without loading the game into RAM."""
    header = struct.Struct("<8sQQQ")
    entry = struct.Struct("<QQIHBB")
    with image.open("rb") as stream:
        raw = stream.read(header.size)
        if len(raw) != header.size:
            raise ValueError("RomFS.img 头不完整")
        magic, index, size, count = header.unpack(raw)
        if (magic != b"DMROMFS1" or not count or index < header.size or count * entry.size > size
                or index + size != os.fstat(stream.fileno()).st_size):
            raise ValueError("RomFS.img 不是完整的 nxnative DMROMFS1 镜像，请重新检查来源或改用 romfs 目录")
        def record(i):
            if i >= count:
                raise ValueError("RomFS.img 索引越界")
            stream.seek(index + i * entry.size)
            a, b, offset, length, kind, flags = entry.unpack(stream.read(entry.size))
            if count * entry.size + offset + length > size:
                raise ValueError("RomFS.img 的文件名索引越界")
            stream.seek(index + count * entry.size + offset)
            return stream.read(length), a, b, kind, flags
        _, first, length, kind, flags = record(0)
        for part in MARKER.split("/"):
            if kind != 0 or first + length > count:
                raise ValueError("RomFS.img 的目录索引无效")
            for i in range(first, first + length):
                name, a, b, t, f = record(i)
                if name == part.encode():
                    first, length, kind, flags = a, b, t, f
                    break
            else:
                raise ValueError(f"RomFS.img 中缺少 {MARKER}")
        if kind != 1 or flags or not length or first < header.size or first + length > index:
            raise ValueError("RomFS.img 中目标资源缺失或已损坏")


def validate_game(folder):
    exefs = folder / "ExeFS"
    if not exefs.is_dir():
        exefs = folder / "exefs"
    if not (exefs / "main.npdm").is_file():
        raise ValueError("缺少 ExeFS/main.npdm。请指定含 ExeFS 和 RomFS.img 或 romfs 的 1.0.1 目录。")
    meta = (exefs / "main.npdm").read_bytes()
    if len(meta) < 0x78 or meta[:4] != b"META":
        raise ValueError("main.npdm 不是有效的游戏元数据")
    offset, size = struct.unpack_from("<II", meta, 0x70)
    if (size < 0x18 or offset + size > len(meta) or meta[offset:offset + 4] != b"ACI0"
            or struct.unpack_from("<Q", meta, offset + 0x10)[0] != int(TITLE, 16)):
        raise ValueError(f"游戏标识不匹配，需要 {TITLE}")
    for name, expected in IDS.items():
        if not (exefs / name).is_file():
            raise ValueError(f"缺少 ExeFS/{name}")
        with (exefs / name).open("rb") as f:
            header = f.read(80)
        if header[:4] != b"NSO0" or header[64:80].hex() != expected:
            raise ValueError(f"{name} 版本不符，仅支持 Switch 1.0.1 (v65536)，未应用补丁。")
    image = folder / "RomFS.img"
    tree = folder / "romfs"
    if not tree.is_dir():
        tree = folder / "RomFS"
    if image.is_file() and tree.is_dir():
        raise ValueError("请只提供 RomFS.img 或 romfs 其中之一。")
    if image.is_file():
        check_image(image)
    elif not (tree / MARKER).is_file() or not (tree / MARKER).stat().st_size:
        raise ValueError(f"找不到 RomFS.img 或有效的 romfs/{MARKER}。")
    return exefs, image, tree


def local_icon(folder):
    """Find the player's extracted game icon, including unrenamed Control files."""
    for root in (folder, folder / "control", folder / "Control"):
        if not root.is_dir():
            continue
        for name in ("icon.jpg", "icon.jpeg", "icon_AmericanEnglish.dat", "icon_Japanese.dat"):
            icon = root / name
            if icon.is_file() and icon.stat().st_size:
                return icon
        for icon in sorted(root.glob("icon_*.dat")):
            if icon.is_file() and icon.stat().st_size:
                return icon
    return None


def check_icon(folder):
    icon = local_icon(folder)
    if icon is None:
        print("未找到本地游戏图标。可将原版 icon.jpg 放在 ExeFS 同级目录，缺少时不设置自定义图标。")
        return None
    result = subprocess.run(["sips", "-g", "pixelWidth", "-g", "pixelHeight", str(icon)],
                            text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.returncode or not all(re.search(rf"{field}:\s*[1-9]\d*", result.stdout)
                                    for field in ("pixelWidth", "pixelHeight")):
        raise ValueError(f"无法读取本地游戏图标 {icon.name}，请检查文件或将它移出游戏目录后重试。")
    print("使用本地游戏原图标", icon.relative_to(folder))
    return icon


def stage_icon(source, target):
    """Only the private build cache gets a copy. Never reuse a previous game's icon."""
    if source is None:
        target.unlink(missing_ok=True)
    else:
        update(target, source.read_bytes())


def doctor(game, ios=False):
    print(platform.machine(), "macOS", platform.mac_ver()[0], "Python", platform.python_version())
    errors = []
    other_metal = False
    required = ["git", "make", "zstd", "glslangValidator", "dotnet"]
    if ios:
        required.append("xcodegen")
    for tool in required:
        path = shutil.which(tool)
        print(tool, path or "未找到")
        if not path:
            errors.append(tool)
    sdk = "iphoneos" if ios else "macosx"
    for command in (["xcodebuild", "-version"], ["xcrun", "--find", "clang"],
                    ["xcrun", "--sdk", sdk, "--show-sdk-version"],
                    ["xcrun", "--sdk", sdk, "metal", "--version"],
                    ["dotnet", "--list-sdks"], ["dotnet", "--list-runtimes"]):
        if not shutil.which(command[0]):
            errors.append(command[0])
            continue
        result = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        lines = result.stdout.strip().splitlines()
        print(" ".join(command), "→", " / ".join(lines[:2]))
        if result.returncode or not lines:
            errors.append(" ".join(command))
        elif "metal" in command and METAL not in lines:
            other_metal = True
        elif command[-1] == "--list-runtimes" and not any(
                line.startswith("Microsoft.NETCore.App 10.") for line in lines):
            errors.append("Microsoft.NETCore.App 10.x（着色器转换器所需）")
        elif command[-1] == "--list-sdks" and not any(line.startswith("10.") for line in lines):
            print("提示：参考构建使用 .NET SDK 10，请确认当前 SDK 可编译 net10.0。")
    if game:
        _, image, _ = validate_game(game.resolve())
        print("游戏标识与三个模块的 Build ID 通过，资源类型", "RomFS.img" if image.is_file() else "romfs")
        check_icon(game.resolve())
    free = shutil.disk_usage(ROOT).free / 2**30
    print(f"本卷可用空间 {free:.1f} GiB")
    if errors:
        raise ValueError("请按 README 补齐工具：" + "、".join(dict.fromkeys(errors)))
    if other_metal:
        print("注意：工具已安装，但 Metal 与上游固定版本不一致，默认构建将停止。")
        print("推荐切换至 Xcode 27.2 的 Metal 编译器，要求", METAL)
        target = 'xcode --bundle-id "$BUNDLE"' if ios else "mac"
        print(f'若接受兼容性风险，可在设置好 README 中的变量后执行 ./build.sh {target} --game "$GAME" --allow-other-metal')
    else:
        print("环境检查通过。")
    print("未下载依赖，未执行编译。")


def python_env():
    venv = BUILD / "venv"
    python = venv / "bin/python3"
    if not python.is_file():
        run(sys.executable, "-m", "venv", venv)
    requirements = ROOT / "requirements.txt"
    stamp = venv / "requirements.installed"
    if not stamp.is_file() or stamp.read_bytes() != requirements.read_bytes():
        run(python, "-m", "pip", "install", "--disable-pip-version-check", "-r", requirements)
        update(stamp, requirements.read_bytes())
    return python


def ui_test(simulator):
    """Build and test the real iOS front end with a synthetic host and no game."""
    if not re.fullmatch(r"[\da-fA-F]{8}-(?:[\da-fA-F]{4}-){3}[\da-fA-F]{12}", simulator):
        raise ValueError("请从 xcrun simctl list devices available 选择 iOS 模拟器 UDID")
    engine()
    generate_data(ENGINE / "dm/host", BUILD / "tests/profile")
    harness = ENGINE / "dm/ios/tests/duo"
    run("xcodegen", "generate", "--spec", "project.yml", cwd=harness)
    run("xcodebuild", "test", "-project", "DuoHarness.xcodeproj", "-scheme", "DuoHarness",
        "-destination", "platform=iOS Simulator,id=" + simulator,
        "-derivedDataPath", BUILD / "ui-tests", "-parallel-testing-enabled", "NO",
        "-jobs", "2", "CODE_SIGNING_ALLOWED=NO", cwd=harness)


def package(args):
    folder = args.game.resolve()
    exefs, image, tree = validate_game(folder)
    icon = check_icon(folder)
    python = python_env()
    engine()
    compile_guest(ENGINE / "dm/host", PROFILE)
    # Both packagers read icon.jpg beside the prepared RomFS.
    stage_icon(icon, WORK / "extract/v65536/icon.jpg")
    apple = args.target == "mac"
    out = ROOT / "dist"
    out.mkdir(exist_ok=True)
    artifact = out / ("TLR-Mod.app" if apple else "TLR-Mod.ipa")
    env = dict(os.environ, DM_TLR_CHEST_INDEX=str(ROOT / "data/chests.json"), DM_APP_BUILD="1",
               J=os.getenv("J", "4"), DM_REWRITE_J=os.getenv("DM_REWRITE_J", "4"))
    env["PATH"] = str(python.parent) + os.pathsep + env["PATH"]
    for v in ("DM_GAMES_DIR", "DM_GAMES_FIRST", "DM_GAME", "DM_ICON"):
        env.pop(v, None)
    # Create a private view of one version. Do not write to the source game folder.
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        dump = Path(tmp)
        src = dump / "updates/65536"
        src.mkdir(parents=True)
        (src / "exefs").symlink_to(exefs, target_is_directory=True)
        if image.is_file():
            (src / "romfs").mkdir()
            (src / "RomFS.img").symlink_to(image)
        else:
            (src / "romfs").symlink_to(tree, target_is_directory=True)
        if args.target == "xcode":
            options = ["--prepare-xcode", "--xcode-workspace", out / "TLR-Mod.xcworkspace"]
        else:
            options = ["-o", artifact]
        if not apple:
            options += ["--romfs", "separate"]
        if args.allow_other_metal:
            options.append("--allow-other-metal")
        run(python, ENGINE / "scripts/build_ipa_from_nsp.py", dump,
            "--title-id", TITLE, "--package", "v65536", "--platform", "mac-app" if apple else "ios",
            "--work-dir", WORK, "--keep-extracted", "--provisional", "--no-heap-check",
            "--language", "en-US", "--app-name", "TLR Mod", "--bundle-id", args.bundle_id,
            "--progress", "lines", *options, env=env)
    ensure(WORK / "patched_v65536")
    if apple:
        resources = artifact / "Contents/Resources"
        ensure(resources / "dm")
        if (resources / "tlr_chest_index.json").read_bytes() != (ROOT / "data/chests.json").read_bytes():
            raise ValueError("Mac 包内宝箱索引不一致。")
        if (resources / "AppIcon.icns").is_file() != (icon is not None):
            raise ValueError("Mac 应用图标与本地游戏输入不一致。")
        run("codesign", "--verify", "--deep", "--strict", artifact)
    print("输出", out / "TLR-Mod.xcworkspace" if args.target == "xcode" else artifact)
    if not apple:
        print("设备另需本地文件", WORK / "extract/v65536/RomFS.img")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("target", choices=["check", "doctor", "ui-test", "mac", "ios", "xcode"])
    cli.add_argument("--simulator", help="ui-test 使用的 iOS 模拟器 UDID")
    cli.add_argument("--ios", action="store_true", help="doctor 检查 iOS SDK、Metal 和 XcodeGen")
    cli.add_argument("--game", type=Path, help="包含 ExeFS 和 RomFS.img 或 romfs 的本地目录")
    cli.add_argument("--bundle-id", default="org.example.TLRMod", help="本地签名使用的 App 标识")
    cli.add_argument("--allow-other-metal", action="store_true", help="使用本机其他版本的 Metal 编译器")
    args = cli.parse_args()
    if platform.system() != "Darwin" or platform.machine() != "arm64" or sys.version_info < (3, 12):
        cli.error("需要 Apple Silicon Mac、原生 Python 3.12 或更新版本和完整 Xcode。")
    if args.target == "doctor":
        doctor(args.game, args.ios)
        return
    if not re.fullmatch(r"[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)+", args.bundle_id):
        cli.error("请使用反向域名形式的 Bundle ID，如 org.example.TLRMod")
    if args.target == "ui-test" and not args.simulator:
        cli.error("ui-test 需要 --simulator，运行 xcrun simctl list devices available 查看模拟器 UDID")
    if args.target in ("mac", "ios", "xcode") and not args.game:
        cli.error("构建游戏需要 --game，离线自检请用 ./build.sh check")
    BUILD.mkdir(exist_ok=True)
    with (BUILD / "build.lock").open("w") as guard:
        try:
            fcntl.flock(guard, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            cli.error("该目录中已有另一个构建在运行。")
        if args.target == "check":
            run(sys.executable, ROOT / "tests/test_inputs.py")
            test()
        elif args.target == "ui-test":
            ui_test(args.simulator)
        else:
            package(args)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        sys.exit(f"构建未完成：{exc}")
