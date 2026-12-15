# GakuActors

GakuActors 适用于《学园偶像大师》Windows x64 版。用桌面端浏览服装、发型和配件，搭配并保存人物预设。连接 GakuLoader 插件后，可在支持的摄影或 Live 场景中加载人物、调整站位、管理道具和控制镜头。

[下载已发布的 Windows x64 更新包](https://github.com/54yq/GakuActors/releases/latest) · [所有版本](https://github.com/54yq/GakuActors/releases)

## 安装与升级

1. 安装兼容的 [GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader)，退出游戏和 GakuActors。
2. 下载同一版本的桌面端和插件 ZIP，备份旧版 EXE 与 DLL，再将新版文件放到下表的位置。
3. 启动桌面端，或在游戏的 GakuLoader 面板中打开 GakuActors。已有的预设、配置、缓存和辅助组件可以继续使用。

| 下载包 | 游戏根目录下的安装位置 |
| --- | --- |
| `desktop-win-x64` | 将整个 ZIP 解压到 `GakuActors/`，保留 EXE 旁的 `runtime/` 和 `GakuActors.Vgmstream/` |
| `plugin-win-x64` | `GakuLoader/plugins/GakuActors.dll` |

游戏根目录是包含 `gakumas.exe` 的目录。标准布局下，桌面 EXE 同目录的 `game-root.txt` 可填 `..`，也可以填写游戏根目录的完整路径。需要回退时，退出游戏和桌面端，再恢复备份的 EXE 与 DLL。

乐库和官方人物图标读取使用桌面包自带的 Python，乐库解码器同样随包提供。乐库从游戏目录读取资源清单和音频缓存。可从桌面程序打开乐库，也可在安装目录运行 `./Repair-Shortcuts.ps1` 生成乐库快捷方式。网页资源库有独立的后端配置。 [资源库配置](RESOURCE-LIBRARY.md) · [桌面端依赖](docs/SLINT_DESKTOP.md)

乐库可在游戏关闭时扫描和使用已有音频。下载缺失的原始音频时，请先进入游戏主页。乐库会调用游戏的 Octo 下载器，由游戏写入主缓存及元数据；普通歌曲会同时检查配套 ACB。完成后按清单校验文件大小、MD5 和游戏缓存元数据。刷新乐库时，已编译音频的资源哈希发生变化会触发重编，待新版 WAV 校验成功后才清理对应旧 WAV。

乐库直接读取游戏目录下 GakuLoader/plugins/GakuStage/UI/covers 中的封面和背景。封面优先使用对应演唱者的图片，缺少时使用同曲通用封面。全员曲的个人版本只显示对应演唱者的背景。同一演唱版本有多张背景时，点击歌名右侧的左右箭头切换，下载的是当前显示的背景。下载封面保留原始方图，下载背景将 2∶1 贴图按 Stage 的 16∶9 显示比例还原为 PNG。未安装 Stage 或缺图时仍可使用音频功能。

点击「播放」即可在内存中试听。可选 MP3 或 WAV 的歌曲在右侧切换音源。WAV 优先读取已编译文件，缺少时直接在内存中解码。暂停会保留进度，切歌、停止、播完或关闭乐库会释放音频。试听不会新增 WAV 文件，缺失的原始音源仍需下载到游戏缓存。需要保留 WAV 时使用「提前编译」或「导出歌曲」。

用「已编译」筛选和排序查找 WAV，进入多选后可批量导出或清理。勾选一个歌曲版本会选中它的全部已编译音轨。选中该歌曲行并展开「当前版本音轨」即可单独取消音轨。批量导出保留目标目录中已有的同名文件。清理确认窗口会列出 WAV、受影响的版本和预计释放空间。

## 人物与预设

### 0.9.0 服装目录和按需下载

在「新建预设」的「服装与头部」中，可筛选「全部」「最近新增」「预更新」「已下载」「未下载」。最近新增按前后两份游戏清单中的模型 ID 计算，同一版重复扫描会保留标记。首次使用没有对照清单时从当前版开始记录。预更新表示清单有同编号模型和预览图，但人物目录尚无对应正式组合，实际开放情况以游戏为准。

选择身体时，头部留空或仍为上一套的同编号头部，会自动选中对应发型。已有手动混搭会保留。预更新组合优先使用配套脸部，缺少时尝试同角色基础脸，保存时保留三个原始资源 ID。图片缺失可用「检查图片」查看原因。只有图片且没有可确认模型的临时组合不能直接保存。

选好完整组合后点击「下载所选模型」。列表按本地文件位置和大小判断状态，下载时按清单逐项复核 MD5，仅补齐缺少的模型和依赖到游戏 Octo 缓存。已有文件校验失败时停止，不覆盖原文件。游戏已启动时可能需要重新进入场景或重启游戏刷新缓存。下载成功不代表游戏服务器已开放该服装，也不能保证跨人物兼容。


- 游戏关闭时也可以打开「人物与预设」，读取安装目录中的人物、服装和头部组合，预览本地图片并保存自定义预设。
- 启动时优先使用本地缓存，检查清单目录编号、文件大小和修改时间。点击「读取人物目录」会重新解析本地清单，分步检查人物头像、服装缩略图和已下载模型及依赖，手动校验不受时间戳限制。缺少的模型可在预设编辑页按需下载。连接游戏时还会向插件请求当前人物目录，离线时使用上次保存的目录和本地资源。
- 有官方头像但尚无人物记录的条目会标为「仅头像」，可按资源代号搜索。待正式人物记录出现后使用正式名称。头像和服装缩略图分开计数。
- 在人物预设编辑器勾选「跨人物部件」后，可从身体服装和头部组合右上角分别筛选人物，独立挑选两边的部件。
- 切换到「原始身体 / 脸 / 头发」可直接选择模型资源。括号内显示能从目录或文件名识别的人物、部件类别和名称。保存的预设使用原始资源标识。
- 侧栏可检查新版本，也可直接打开项目仓库。

## 游戏内操作

- **场景人物**可加载预设、换装、调整位置与朝向，或按参考人物的位置加入。进入支持的场景后，人物加载默认开启，也可以手动关闭。
- **场景与道具**可读取当前场景的对象列表，控制可编辑资源的显隐。枚举当前场景需要游戏运行并连接插件。
- **自由视角**支持在摄影模式中调整视角。摄影选台统一在 GakuStage 中完成。Actors 保留与 GakuMotion 的控制权交接提示。
- **资源库与乐库**可在游戏关闭时使用。资源库可查询清单及导出受支持的资产，乐库可从本地资源试听、导出歌曲。

## 源码构建

在 Windows x64 上准备 MSVC、Windows SDK、CMake、Conan 和 Rust。用 `camera-core/hosted/conanfile.py` 生成 Conan 工具链后运行：

```powershell
./build.ps1 -Target All -ConanToolchain <conan_toolchain.cmake>
./build-desktop.ps1 -PythonRuntime <嵌入式-Python-目录> -VgmstreamDirectory <vgmstream-目录>
```

插件输出到 `build/GakuActors.dll`，桌面端输出到 `build/slint-desktop/`。两个组件共用 `desktop-rust/Cargo.toml` 的版本号。 [构建和打包说明](release/构建说明.md)

## 反馈与许可

提交问题时请附上游戏、GakuActors 和 GakuLoader 版本，说明所在页面或场景，以及能重复触发问题的操作。如果涉及游戏内插件，可附上相关的 `GakuLoader/Logs/gakuloader.log` 日志。 [提交问题](https://github.com/54yq/GakuActors/issues) · [Live 诊断说明](docs/LIVE_DIAGNOSTICS.md)

GakuActors 原有代码采用 MIT 许可，集成相机的插件与 Slint 桌面端包含 GPL-3.0 组件。 [MIT](LICENSE) · [GPL-3.0](camera-core/LICENSE) · [第三方声明](THIRD_PARTY_NOTICES.md)

### 游戏 MCP 人物导入

已启用 GakuAutoTools 时，GakuActors 会自动注册三个本机工具，无需打开桌面面板：

1. `gaku_actors_list_presets`：按角色 ID 或分页查询预设，核对 `bodyAsset`、`faceAsset`、`hairAsset`。
2. `gaku_actors_scene_status`：在摄影或 Live 场景暂停播放后，读取参考人物的 `instance` 和 `scene`。
3. `gaku_actors_import_preset`：传入 `preset_id`、`reference_actor`、`reference_scene`。返回 `queued` 仅表示已排队；再读 `scene_status`，确认出现新的、`imported=true` 且预设与服装匹配的人物。不会替换或移除原有人物，也不会自动绑定 Stage 轨道。
