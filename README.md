# GakuActors

GakuActors 是《学园偶像大师》的 Windows x64 桌面客户端和 GakuLoader 插件。桌面端用于浏览人物、管理预设和操作场景。游戏内插件负责读取当前场景并执行人物、舞台、道具和相机操作。

[下载 v0.6.2 Windows x64 更新包](https://github.com/54yq/GakuActors/releases/tag/v0.6.2) · [查看全部版本](https://github.com/54yq/GakuActors/releases)

## 安装与升级

1. 确认游戏已安装兼容的 [GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader)，然后退出游戏和 GakuActors。
2. 下载同一版本的 desktop 和 plugin 两个 ZIP。备份现有 EXE 和 DLL，再将压缩包中的程序放到下表所列位置。
3. 保留已有的插件配置、预设、缓存和桌面端辅助目录。启动游戏后，可从 GakuLoader 的 GakuActors 面板打开桌面客户端，也可直接启动 EXE。

| 更新包 | 游戏根目录中的目标路径 |
| --- | --- |
| desktop-win-x64 | `GakuActors/GakuActors.Desktop.exe` |
| plugin-win-x64 | `GakuLoader/plugins/GakuActors.dll` |

游戏根目录是包含 `gakumas.exe` 的目录。若客户端需要手动指定游戏位置，可在 EXE 同目录创建 `game-root.txt`，填入游戏根目录路径。若 EXE 位于游戏目录下的 `GakuActors` 子目录，可填 `..`。回退时退出游戏和客户端，并一同恢复先前备份的 EXE 和 DLL。

两个更新包用于替换对应程序。初次配置资源库或乐库时，另需准备相应的后端、Python 依赖及解码工具。 [资源库配置](RESOURCE-LIBRARY.md) · [桌面端构建及依赖](docs/SLINT_DESKTOP.md)

## 人物与场景

- **人物与预设**支持浏览人物和服装，组合身体、脸部和头发，并保存自定义预设。桌面端可独立读取本地人物目录和已缓存的图片。
- **检查图片**会列出预览图缺失或无法读取的项目，供排查人物、身体和头部预览。检查使用本地缓存与资源清单，按结果提示定位问题。
- **场景人物**在进入支持的摄影或 Live 场景后可加入预设人物，并调整位置与朝向。人物加载在进入新支持场景时默认开启，仍可从界面手动关闭。新增人物初始位置与参考人物重叠，可在加入后调整站位。
- **场景管理、道具管理与舞台导入**提供对象显隐、纯色背景和摄影舞台选择。摄影舞台在进入摄影前的准备页选择。
- **自由视角**提供自由、跟随和第一人称模式。与兼容的 GakuMotion 一起使用时，按照界面提示交接人物、场景和相机控制。

资源库连接本地后端后可浏览、下载并导出支持的资源。乐库使用游戏目录和相应解码工具试听及导出歌曲，游戏关闭时也可使用。

## 构建

在 Windows x64 上使用 MSVC、Windows SDK、CMake、Conan 和 Rust。使用 `camera-core/hosted/conanfile.py` 生成 Conan 工具链文件后，在仓库根目录运行以下命令。版本号取自 `desktop-rust/Cargo.toml`。

```powershell
./build.ps1 -Target All -ConanToolchain <conan_toolchain.cmake>
./build-desktop.ps1
```

插件输出到 `build/GakuActors.dll`，桌面端输出到 `build/slint-desktop/`。 [构建和打包说明](release/构建说明.md)

## 反馈与许可

提交问题时请附上游戏版本、GakuActors 和 GakuLoader 版本、所在场景和复现步骤。如涉及插件，附上 `GakuLoader/Logs/gakuloader.log` 的相关片段。 [提交问题](https://github.com/54yq/GakuActors/issues) · [Live 诊断说明](docs/LIVE_DIAGNOSTICS.md)

GakuActors 原有代码采用 MIT 许可。集成相机的插件与使用 Slint 的桌面端均包含 GPL-3.0 组件。感谢 GakuLoader、GakuMotion、GakumasLocalify 及其他第三方项目的贡献。 [MIT](LICENSE) · [GPL-3.0](camera-core/LICENSE) · [第三方声明](THIRD_PARTY_NOTICES.md)
