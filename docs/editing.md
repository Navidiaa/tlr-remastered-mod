# 修改模组

[安装与运行](../README.md) · [功能与按键](controls.md)

## 第一个修改

1. 打开 [data/equipment_effects.json](../data/equipment_effects.json)。找到 `effects` 内的 `"4": "对巨人伤害+30%"`。把文字改成 `"对巨人增伤30%"`，保留编号及 JSON 结构。
2. 在根目录运行 `./build.sh check`。成功后可以看到 `.build/tests/profile/equipment_effects_index.bin`。这是本机生成的索引，不需要提交。
3. 按 README 重新执行所需平台的构建命令，在游戏内查看对应装备的说明。**这个例子只改显示文字**，不会更改实际伤害计算。
4. 用 `git diff -- data/equipment_effects.json` 确认只改了预期内容。下载 ZIP 的用户可以和原始 ZIP 内的文件对比。

## 修改入口

| 内容 | 数据或代码 |
| --- | --- |
| 任务名称和编号 | [data/quest.json](../data/quest.json)、[tlr_quest_menu.inc](../runtime/dm/host/tlr_quest_menu.inc)、[tlr_quest_auto.inc](../runtime/dm/host/tlr_quest_auto.inc) |
| 怪物手册、击杀与刷新 | [data/bestiary.json](../data/bestiary.json)、`runtime/dm/host/tlr_bestiary*.inc` |
| 物品来源、素材需求、怪物追踪 | `data/item_sources.json`、`data/monster_targets.json`、`runtime/dm/host/tlr_tracking*.inc` |
| 采集点、宝箱、地图跳转和地图提示 | `data/dig_map.json`、`data/chests.json`、`data/travel.json`、`data/field_hud.json` |
| 战斗、技能、难度和队伍数值 | `runtime/dm/host/tlr_enemy*.inc`、`tlr_battle*.inc`、`tlr_skill*.inc`、`tlr_class_route.inc` |
| 游戏端补丁和菜单 | [profile/patches.py](../profile/patches.py)、`profile/*.S`、`profile/*.c`、`profile/*_patch.py` |
| Mac 菜单、键盘和启动设置 | [front_mac.m](../runtime/dm/host/front_mac.m)、[launcher.c](../runtime/dm/mac/launcher.c) |
| iOS 触控和布局 | [runtime/dm/ios/Sources](../runtime/dm/ios/Sources) |
| 生成索引、编译与打包 | [tools/prepare.py](../tools/prepare.py)、[tools/build.py](../tools/build.py) |

任务编号须保持从 1 到 70 连续，并与图鉴一致。修改怪物、装备、地图或物品的引用前，请核对同一个 ID 在其他表中的用途。常规编辑不必修改 Build ID 或程序地址。

## 检查本地游戏目录

本项目不包含游戏源文件，请自行查找。仅适配 Switch 版 1.0.1（`v65536`）。以下是构建脚本读取的本地目录结构，游戏文件应放在仓库外。

```text
v65536/
├── ExeFS/
│   ├── main.npdm
│   ├── main
│   ├── rtld
│   ├── sdk
│   └── subsdk0
├── RomFS.img
└── icon.jpg        # 本地原版图标，可选
```

`RomFS.img` 指 nxnative 已生成的 `DMROMFS1` 格式。也可用完整、已合并更新的 `romfs/` 目录代替它，其中应有 `TLR/Content/Paks/TLR-Switch.pak` 及其他配套文件。两种资源格式只保留一种。更改文件名不能转换格式。

Mac、iOS 工程和 IPA 使用相同的本地图标。脚本先在 `GAME` 根目录查找 `icon.jpg`、`icon.jpeg` 或游戏的 `icon_*.dat`，接着检查 `control/` 和 `Control/`。多语言图标优先使用 `icon_AmericanEnglish.dat`，其次为 `icon_Japanese.dat`。可用 `doctor` 查看选中的文件。图标只复制到本机构建缓存，源文件保持不变。没有找到时会清理旧图标缓存，由系统显示默认图标。补齐图标后重新运行对应的构建命令即可。

`./build.sh doctor --game "$GAME"` 会核对游戏标识、三个模块的 Build ID 以及资源目录或镜像索引。它不能证明全部资源完好。检查通过后，返回 [README](../README.md#安装到-mac) 继续安装。

## 构建流程

- `./build.sh check` 不使用游戏文件。它运行输入校验测试、从 JSON 生成宿主索引、用 Xcode 的 clang 编译自包含的 ARM64 目标，再运行原生测试。测试覆盖手册、追踪、槽位关联、读写回滚、地图提示、战利品和虚拟按键。
- `./build.sh doctor --game "$GAME"` 只检查工具和本地输入。`mac`、`ios`、`xcode` 在安装 Python 依赖前也会验证游戏版本。
- 完整构建在 `.build/venv` 安装依赖，在 `.build/nxnative` 检出固定版本，并把 `runtime/` 中的文件覆盖到对应路径。自定义游戏配置写入 `.build/work/profile/0100AC800D022000/`。原始游戏目录按只读输入使用。
- **编辑仓库中的源文件。** `.build/` 内的源码、生成的头文件和 Xcode 工程可能被下次构建覆盖。修改 `profile/`、`data/` 或 `runtime/` 后要重新运行构建命令。只在 Xcode 点 Run 无法重新生成全部索引。
- 切换分支后若删除过覆盖文件，或移动项目目录后出现旧绝对路径，请关闭 Xcode，把 `.build` 移到仓库外作备份，再构建。恢复之前请先确认原始游戏输入仍然存在。`dist/` 只放个人构建产物。

## 不带游戏测试 iOS 界面

安装 Xcode 的 iOS 模拟器运行时和 XcodeGen 后，挑选一台 iOS 26 或更新的模拟器。

```bash
brew install xcodegen
xcrun simctl list devices available
./build.sh ui-test --simulator "替换为模拟器UDID"
```

首次运行会下载固定版本的 nxnative。测试工程使用实际的 iOS 前端、触控和布局代码，配合模拟的宿主、画面回调和存档接口。它不使用游戏文件、个人签名、真实云存档或手机。测试覆盖横竖屏布局、虚拟按键和输入分配，游戏画面和真机传感器需另行验证。

## 进阶工具

下列脚本仅适用于已有相应本地数据的开发者。日常修改和构建无需运行。

- `tools/parse_tlr_drops.py --resources 目录 --out 目录` 读取已解析的资源表，导出怪物掉落统计。把参数传给 `python3.12` 运行。中间文件可放在 Git 忽略的 `local/`。
- `tools/build_tlr_hidden_equipment_effects.py` 从已解析的装备和被动效果表生成索引。运行 `python3.12 tools/build_tlr_hidden_equipment_effects.py --help` 查看参数。
- `tools/build_addon_pak.py` 与 `tools/build_rainbow_bond_fix.py` 用于本机已有且匹配的未加密 UE4 v5 本地化资源。后者只接受已知问题版本。输出由用户本地管理，默认构建不会自动加载这些资源。
- `tools/ensure_tlr_startup_skip.py` 校验对应版本的启动补丁。常规构建会自动执行校验。

提交改动前执行 `./build.sh check` 和 `git diff --check`。问题报告请附修改的位置、构建目标、复现步骤和已脱敏的报错。不要提交 `.build/`、`dist/`、任何游戏文件或个人资料。
