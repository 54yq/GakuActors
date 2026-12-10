# GakuActors

GakuActors 适用于《学园偶像大师》Windows x64 版。用桌面端浏览服装、发型和配件，搭配并保存人物预设。连接 GakuLoader 插件后，可在支持的摄影或 Live 场景中加载人物、调整站位、管理道具和控制镜头。

[下载 v0.7.0 Windows x64 更新包](https://github.com/54yq/GakuActors/releases/tag/v0.7.0) · [所有版本](https://github.com/54yq/GakuActors/releases)

## 安装与升级

1. 安装兼容的 [GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader)，退出游戏和 GakuActors。
2. 下载同一版本的桌面端和插件 ZIP，备份旧版 EXE 与 DLL。将桌面包完整解压到游戏根目录下的 GakuActors 文件夹，再将插件 DLL 放到下表的位置。
3. 启动桌面端，或在游戏的 GakuLoader 面板中打开 GakuActors。已有的预设、配置、缓存和辅助组件可以继续使用。

| 下载包 | 游戏根目录下的安装位置 |
| --- | --- |
| `desktop-win-x64` | `GakuActors/GakuActors.Desktop.exe` |
| `plugin-win-x64` | `GakuLoader/plugins/GakuActors.dll` |

游戏根目录是包含 `gakumas.exe` 的目录。标准布局下，桌面 EXE 同目录的 `game-root.txt` 可填 `..`，也可以填写游戏根目录的完整路径。需要回退时，退出游戏和桌面端，再恢复备份的 EXE 与 DLL。

乐库随包提供 Python 运行时和 AWB 解码器。资源库后端单独配置，可查阅配置说明。 [资源库配置](RESOURCE-LIBRARY.md) · [桌面端依赖](docs/SLINT_DESKTOP.md)

## 人物与预设

- 游戏关闭时也可以打开「人物与预设」，读取安装目录中的人物、服装和头部组合，预览本地图片并保存自定义预设。
- 游戏资源更新后，点「读取人物目录」即可检查最新的本地清单，并刷新部件和缩略图。已有本地图片继续复用，缺少源资源的条目会显示占位图。可用「检查图片」定位缺失或读取失败的条目。
- 在人物预设编辑器勾选「跨人物部件」后，可从身体服装和头部组合右上角分别筛选人物，独立挑选两边的部件。
- 切换到「原始身体 / 脸 / 头发」可直接选择模型资源。括号内显示能从目录或文件名识别的人物、部件类别和名称。保存的预设使用原始资源标识。
- 侧栏可检查新版本，也可直接打开项目仓库。

## 游戏内操作

- **场景人物**可加载预设、换装、调整位置与朝向，或按参考人物的位置加入。进入支持的场景后，人物加载默认开启，也可以手动关闭。
- **场景与道具**可读取当前场景的对象列表，控制可编辑资源的显隐。枚举当前场景需要游戏运行并连接插件。
- **舞台导入与自由视角**支持在摄影模式中选择舞台、调整视角，并与兼容的 GakuStage、GakuMotion 协作。界面会提示需要交接的控制权。
- **资源库与乐库**可在游戏关闭时使用。资源库可查询清单及导出受支持的资产，乐库可从本地资源试听、导出歌曲。

## 乐库

- 在乐库中选择 MP3 或 WAV 播放。WAV 可由 AWB 或 Live 原始音频编译。
- 歌曲列表分别显示 AWB 缓存、WAV 编译和 MP3 缓存，三个筛选条件可以组合使用。
- 游戏关闭时，乐库可以按本地清单下载并校验音频。游戏开启时，下载由游戏原生缓存接口处理。删除 MP3 需要游戏进入主页。
- 新编译的 WAV 用演唱者、曲名和版本命名，可在乐库中打开编译目录、导出或批量清理。

## 源码构建

在 Windows x64 上准备 MSVC、Windows SDK、CMake、Conan 和 Rust。用 `camera-core/hosted/conanfile.py` 生成 Conan 工具链后运行：

```powershell
./build.ps1 -Target All -ConanToolchain <conan_toolchain.cmake>
./build-desktop.ps1 -PythonRuntime <随包Python目录> -VgmstreamDirectory <vgmstream目录>
```

插件输出到 `build/GakuActors.dll`，桌面端输出到 `build/slint-desktop/`。两个组件共用 `desktop-rust/Cargo.toml` 的版本号。 [构建和打包说明](release/构建说明.md)

## 反馈与许可

提交问题时请附上游戏、GakuActors 和 GakuLoader 版本，说明所在页面或场景，以及能重复触发问题的操作。如果涉及游戏内插件，可附上相关的 `GakuLoader/Logs/gakuloader.log` 日志。 [提交问题](https://github.com/54yq/GakuActors/issues) · [Live 诊断说明](docs/LIVE_DIAGNOSTICS.md)

GakuActors 原有代码采用 MIT 许可，集成相机的插件与 Slint 桌面端包含 GPL-3.0 组件。 [MIT](LICENSE) · [GPL-3.0](camera-core/LICENSE) · [第三方声明](THIRD_PARTY_NOTICES.md)
