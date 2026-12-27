# 许可与材料来源

## 本项目

Navidiaa 的原创代码和修改采用 [MIT](LICENSE)。发行源码时请保留本文件、项目许可、随附的上游许可和文件内的原有声明。

## 上游代码

| 来源 | 使用范围 | 保留的许可 |
| --- | --- | --- |
| [seedds/nxnative](https://github.com/seedds/nxnative/tree/ab20f4af54c1ca706ce86643200c67c45dfa0163) | `runtime/` 中的宿主、前端、打包脚本和工具包含上游代码及其修改版本。`profile/` 的配置和补丁接口沿用该框架 | [MIT · seedds](licenses/nxnative-MIT.txt) |
| [MacNativeGames](https://github.com/ly05010419/MacNativeGames) | nxnative 的 `runtime/dm/gfx/nvn/nvn_mtl.m` 中保留了上游标注的索引转换与渲染通道清除实现 | [MIT · MacNativeGames contributors](licenses/MacNativeGames-MIT.txt) |

首次完整构建会把指定版本的 nxnative 检出到 `.build/nxnative/`。上游自带的第三方组件按各自的许可使用，其[组件列表和许可路径](https://github.com/seedds/nxnative/blob/ab20f4af54c1ca706ce86643200c67c45dfa0163/dm/third_party/README.md)随上游源码保留。编译工具、Python 依赖和 SDK 沿用各自条款。

## 游戏与社区资料

任务编号和名称参考遥远的天空的 [Steam 社区指南](https://steamcommunity.com/sharedfiles/filedetails/?l=schinese&id=3006469651)。这里只提供任务索引，不附攻略正文或原图。

本项目与原游戏发行方无关联。游戏名称、商标、原作程序、图像、声音、翻译和第三方资料归相应权利人所有。项目的 MIT 许可仅适用于作者有权许可的代码。请保留自己的游戏文件和本地构建产物在本机。
