<img src="docs/mod-icon.jpg" width="116" align="right" alt="原创 Mod 图标">

# 最后的神迹 Remastered · 游戏 Mod

面向 Apple Silicon Mac、iPhone 和 iPad 的非官方改版源码。包含游戏内的怪物与任务手册、素材反查和追踪、地图标记、敌人血量、转职信息、难度与技能经验倍率，以及键盘、手柄和触控适配。

[下载源码 ZIP](https://github.com/Navidiaa/tlr-remastered-mod/archive/refs/heads/main.zip) · [功能与按键](docs/controls.md) · [修改模组](docs/editing.md) · [配套 App 遗迹图鉴](https://github.com/Navidiaa/remnant-wiki)

**仓库只提供模组和构建工具。** 编辑源码和离线自检无需游戏。运行游戏须自行准备合法持有的 Switch 版 `1.0.1`（`v65536`）文件。这里不提供游戏本体、ROM、密钥、汉化资源、个人存档或包含原作内容的安装包。PC 版、原生移动版和其他游戏版本不适用。

## 先试改或检查源码

解压 ZIP 并进入含 `build.sh` 的目录，或用 Git 克隆。以下命令在 Apple Silicon Mac 的终端执行。

```bash
git clone https://github.com/Navidiaa/tlr-remastered-mod.git
cd tlr-remastered-mod
brew install python@3.12
./build.sh check
```

安装完整 Xcode 并至少打开一次，完成初始组件安装。`check` 在本地生成索引、编译 ARM64 补丁，运行 4 项输入检查和 10 项原生测试，不下载游戏或上游框架。第一次修改可以从 [装备效果文字](data/equipment_effects.json) 入手，保存后再执行 `./build.sh check`。查看 [编辑指南](docs/editing.md) 了解哪些修改需要重新打包。若只改手柄或布局，可以直接运行[无游戏文件的 iOS 界面测试](docs/editing.md#不带游戏测试-ios-界面)。

## 准备构建环境

参考环境为 Apple Silicon、macOS 26.6 或更新版本、原生 Python 3.12、.NET SDK 10 和完整 Xcode。上游固定使用 Xcode 27.2 的 Metal 编译器。为 iPhone 构建时还需在 Xcode → Settings → Components 安装 iOS 平台。首次构建需要网络下载 [固定版本的 nxnative](https://github.com/seedds/nxnative/tree/ab20f4af54c1ca706ce86643200c67c45dfa0163) 和 Python 依赖。建议预留至少 40 GB 空间，两个平台都构建时再多留一些。

```bash
brew install python@3.12 xcodegen zstd glslang
brew install --cask dotnet-sdk
xcodebuild -downloadComponent MetalToolchain
./build.sh doctor
```

已有 .NET 10 SDK 可以跳过第二行。Homebrew 提供的默认版本可能变化，运行 `dotnet --list-runtimes` 确认存在 `Microsoft.NETCore.App 10.x`。如果缺少，请安装 [.NET 10 的 macOS Arm64 SDK](https://dotnet.microsoft.com/download/dotnet/10.0)。

若 `xcodebuild -version` 显示的不是所选 Xcode，请在 Xcode → Settings → Locations 选择 Command Line Tools。使用其他版本的 Metal 时，先查看上游给出的兼容性提示。确实要继续，可在 `mac`、`xcode` 或 `ios` 命令末尾加 `--allow-other-metal`。本项目的本地构建使用 Xcode 27.1 和该选项。

## 准备游戏文件

把自己的完整游戏文件放在仓库外。例如 `$HOME/Games/TLR/v65536` 下应有以下内容。

```text
v65536/
├── ExeFS/
│   ├── main.npdm
│   ├── main
│   ├── rtld
│   ├── sdk
│   └── subsdk0
└── RomFS.img
```

`RomFS.img` 指 nxnative 已生成的 `DMROMFS1` 格式。也可用完整、已合并更新的 `romfs/` 目录代替它，里面应有 `TLR/Content/Paks/TLR-Switch.pak` 及其他配套文件。两种资源格式只保留一种。不要把压缩包、卡带文件或单独的更新文件直接改名。

```bash
GAME="$HOME/Games/TLR/v65536"
./build.sh doctor --game "$GAME"
```

将 `GAME` 改成自己的路径。检查命令会核对游戏标识 `0100AC800D022000`、三个模块的 Build ID 以及资源目录或镜像索引。它不能证明全部资源完好。以下命令在同一个终端执行，另开窗口时要重新设置 `GAME`。

## 安装到 Mac

```bash
./build.sh mac --game "$GAME"
open dist/TLR-Mod.app
```

构建完成后，脚本会检查补丁、宝箱索引、原创应用图标和本机临时签名。要长期使用，可以把 `dist/TLR-Mod.app` 拖到「应用程序」。请从应用图标或上面的 `open` 命令启动。直接无窗口运行包内的 `dmhost` 会跳过前端初始化，可能在首帧前退出。

首次需编译大量着色器，之后在同一目录构建可以复用缓存。不要在同一份仓库同时启动两个构建。

Mac 默认存档目录为 `~/Library/Application Support/TLR-Mod/0100AC800D022000/save`。首次用模组测试旧档时，完全退出游戏，先备份整个原存档目录 **包括隐藏的 `.tlr-mod`**，在副本上验证。使用图鉴联动请看[存档与局域网同步](https://github.com/Navidiaa/remnant-wiki/blob/main/docs/local-data.md)。

## 安装到 iPhone 或 iPad

需要真机。上游建议 iOS / iPadOS 26 或更新版本、A17 Pro 或更新的 iPhone，或 M1 或更新的 iPad。准备自己的签名账号和唯一的 App 标识，把下方示例标识改成自己的。

```bash
BUNDLE="org.example.myTLRMod"
./build.sh doctor --ios --game "$GAME"
./build.sh xcode --game "$GAME" --bundle-id "$BUNDLE"
open dist/TLR-Mod.xcworkspace
```

1. 在 Xcode 中打开游戏目标的 Signing & Capabilities，选择自己的 Team，检查 Bundle Identifier 与 `BUNDLE` 一致。两种 iOS 构建都请求 Increased Memory Limit，签名时请保留此能力并使用支持它的描述文件。
2. 连接设备，按提示信任 Mac、启用开发者模式，选择真机并按 ⌘R。首次安装后先停止运行，继续复制资源。
3. 两种 iOS 构建都将大体积游戏数据独立存放。用 `xcrun devicectl list devices` 查找自己的设备标识，然后执行下方命令。也可用 Finder 文件共享将构建出的 `RomFS.img` 复制到该 App 的文稿根目录。

```bash
DEVICE="替换成设备标识"
bash .build/nxnative/scripts/push_romfs.sh "$DEVICE" "$BUNDLE" \
  .build/work/extract/v65536/RomFS.img
```

复制完成再打开游戏。资源变化、卸载重装或更换 Bundle ID 后需要重新复制。请保留 `.build/`，Xcode 工程会引用其中的源码、着色器和游戏文件。

已有签名流程的用户也可用 `./build.sh ios --game "$GAME" --bundle-id "$BUNDLE"` 生成 `dist/TLR-Mod.ipa`。这是供本机自行签名的包，仍需上面的资源复制步骤。请勿将这些构建产物上传到公开仓库。

## 遇到问题

| 现象 | 检查方式 |
| --- | --- |
| `Permission denied` | 在仓库根目录用 `bash build.sh check` 运行，或执行 `chmod +x build.sh` |
| 缺少 Python 或 SDK | 运行 `./build.sh doctor`，可用 `PYTHON=/绝对路径/python3.12 ./build.sh check` 指定解释器 |
| 提示版本不匹配 | 确认是 v65536，`--game` 指向同时包含程序和资源的目录。不要跳过版本检查 |
| 日志中有 `provisional game profile` | 配置位于本地 `profile/`，上游按自定义配置加载。完整成功以脚本退出码 0 和末尾「输出」为准 |
| Mac 能启动，iOS 提示缺少资源 | 检查是否按实际签名的 App 标识复制了本次生成的镜像 |
| 文字与预期语言不同 | 默认使用 `en-US` 语言槽。中文界面取决于自己的配套资源，仓库没有打包翻译资源 |
| 内存紧张 | 可用 `J=2 DM_REWRITE_J=2 ./build.sh mac --game "$GAME"` 降低并发 |

反馈问题时请附系统版本、Xcode 版本、执行命令和脱敏后的报错。请勿上传游戏数据、证书、配对码、存档或包含个人路径的完整日志。

## 许可

原创代码采用 [MIT](LICENSE)。上游代码及其衍生文件保留原声明，详见 [NOTICE](NOTICE.md)。原作名称、商标、游戏文件和第三方资料的权利属于各自权利人，代码许可不涵盖这些内容。本项目与原游戏发行方无关联。
