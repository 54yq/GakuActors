<div align="center">

# GakuActors

在《学园偶像大师》里搭配造型、导入外部人物，为摄影和 Live 安排站位。

[![Windows x64](https://img.shields.io/badge/Windows-x64-0078D4)](https://github.com/54yq/GakuActors/releases/latest)
[![Release](https://img.shields.io/github/v/release/54yq/GakuActors)](https://github.com/54yq/GakuActors/releases)
[![License](https://img.shields.io/badge/License-AGPL--3.0-555555)](LICENSE)

[下载最新版](https://github.com/54yq/GakuActors/releases/latest) · [造型拼装指南](docs/外部人物造型拼装.md) · [反馈问题](https://github.com/54yq/GakuActors/issues)

</div>

![摄影模式实机画面：舞台灯光下的人物近景与拍摄控件](docs/images/photography.png)

## 从服装库到舞台

> [!IMPORTANT]
> 外部人物和换衣间目前仍是**实验性测试版**，还有很多人物尚未完成匹配。遇到服饰错位、穿模或无法应用时，欢迎[提交 Issue](https://github.com/54yq/GakuActors/issues/new)，帮助我们复现和修复。

**1. 选择人物和服装。** 打开「人物与舞台 → 外部人物」。首次使用时点「＋ 导入」。导入后，在左侧选择樋口圆香，在中间的服装库选中「服装 0024」，再点右侧的「进入换衣间」。

![GakuActors 1.1.0 外部人物页，左侧选中樋口圆香，中间显示四套服装，右侧预览 0024](docs/images/external-cards.png)

**2. 在换衣间调整造型。** 图中是圆香的 0024 原套装。先在「服装造型」里确认当前套装，再按需更换头部、服饰和发型。切到「配件」调整头饰，点左下方的「头部特写」检查位置。满意后点「保存为预设」。

![换衣间左侧显示圆香的全身 3D 预览，右侧可调整套装和核心部件](docs/images/try-on.png)

**3. 加入舞台。** 进入摄影或 Live，确认「人物加载」已开启。选好「入场参考站位」，点「加入当前舞台」。如果两人重叠，在「现场舞台导播台」选中新人物，调整 X 坐标。页首实机图展示的是另一套造型。

想让游戏里的原生角色穿上这套衣服？选中服装后点「给原生试穿」，详见[原生角色试穿实例](docs/外部人物造型拼装.md#用内部人物试穿外部服饰)。

## 从哪里开始

| 我想做什么 | 打开这里 | 何时需要游戏 |
| --- | --- | --- |
| 保存服装、头部和发型组合 | 人物与预设 | 有本地目录即可离线整理 |
| 导入 FBX、PMX 或新版下载器任务 | 外部人物 | 导入时可离线 |
| 让原生人物试穿外部服饰 | 外部人物 → 给原生试穿 | 预览需要本地资源，应用时需要连接游戏 |
| 增加人物、移动、转向和隐藏 | 场景人物 | 进入摄影或 Live 后操作 |
| 隐藏道具或人物部件 | 场景与道具 | 需要连接游戏 |
| 试听歌曲、导出音轨和封面 | 乐库 | 已有音源可离线使用 |

## 安装和升级

1. 准备 Windows x64 版游戏和兼容的 [GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader)。关闭游戏、桌面端和乐库。
2. 从 [Releases](https://github.com/54yq/GakuActors/releases/latest) 下载 **GakuActors-v1.1.0-win-x64.zip**。插件、桌面端、转换器和预览组件在同一个包里。不要下载 GitHub 自动生成的 Source code 来安装。
3. 将压缩包里的两个文件夹解压到包含 `gakumas.exe` 的目录，合并同名目录。保留已有 Loader 和其他插件，确认没有多套一层文件夹。
4. 双击 `GakuActors/GakuActors.Desktop.exe`。只想打开乐库时，可在该目录运行 `./GakuActors.Desktop.exe --music-only`。也可以在 PowerShell 中运行 `./Repair-Shortcuts.ps1 -Desktop` 创建两个快捷方式。

```text
游戏根目录/
├─ gakumas.exe
├─ GakuActors/
│  ├─ GakuActors.Desktop.exe
│  ├─ GakuActors.Convert.exe
│  ├─ Import/
│  ├─ ModelPreview/
│  ├─ ResourceBackend/
│  └─ runtime/
└─ GakuLoader/
   └─ plugins/
      └─ GakuActors.dll
```

**从旧版本升级** 请先备份整个 `GakuActors`、`GakuLoader/Configs/gakuactors` 及原插件 DLL。保留原路径、人物卡、模型和搭配记录。若你自己部署过完整资源库后端，请先将它独立保存，避免混合两套 Python 环境。便携包中的 `ResourceBackend` 只提供导入器启动环境，不含完整资源库服务。按上图安装时 `game-root.txt` 的内容为 `..`。

## 第一次把人物加入场景

1. 进入 **人物与预设**，点 **读取人物目录**，选一位人物，新建并命名预设。选择身体和头部，确认缩略图与资源状态，再保存。
2. 若缺少原生模型，使用 **下载所选模型** 补齐依赖。仅有预览图时还不能加载对应模型。
3. 进入摄影或 Live，等场景人物出现。打开 **场景人物**，刷新人物，按需启用人物加载。
4. 回到预设，在 **加入场景** 中选择参考人物。新人物可能和参考人物重叠。先在场景人物列表确认是否已经加入，再调整 X 坐标把两人分开。
5. 用位置和朝向调整构图。只想暂时移开人物时使用隐藏。**移除人物** 仅用于插件新增的人物，不会删除预设。

## 导入外部人物

打开 **外部人物**，点「＋ 导入」，按模型类型选择 **导入 FBX 文件夹** 或 **导入 PMX 文件夹**。独立 FBX、PMX 请保留相对目录和配套贴图。使用新版下载器时，选包含 `model.json` 的完整人物任务目录，避免只复制合并后的 FBX。

| 来源 | 任务中需要保留的内容 |
| --- | --- |
| SCSP、MLTD | `model.json`、`media/`、`source/`，以及下载器生成的清单和依赖 |
| CGSS、UMA | `model.json`、`media/`、`parts.json`、`source-unity/`，以及下载器生成的其他文件 |

转换器读取源网格、骨骼、表情和贴图，生成材质并检查绑定与口型。等待人物卡出现后，再选择整模或进入换衣间。**无需安装 Unity、Blender 或 Python。** 如果提示缺少源部件，请用新版下载器重新完整导出。只保留合并 FBX 的旧任务无法恢复缺失的源数据。

人物卡在 `External/`，自动生成的模型在 `ExternalModels/`。卡片会记录文件路径，建议先确定安装位置再导入。删除卡片会将记录移至 `External/Removed/`，不会删除模型、共用部件或场景人物。

## 换衣间与混搭

- **保留原生人物的脸和头发**　选择原生角色，保留原生脸型和发型，再选外部套装。试穿会一起替换身体和服饰。只想试戴饰品时取消服饰勾选。
- **组合外部人物**　选择外部人物卡，按可用范围选择身体、发型和配饰。SCSP 新组合先生成角色卡再加入场景。无法可靠拆分的模型继续使用整模，PMX 使用整模方式。
- **看细节**　左拖旋转，右拖平移，滚轮缩放。点「头部特写」检查眼镜、发饰和头发的相对位置。保存搭配会写入 `WardrobeLooks.json`，请保留原卡和部件。
- **应用和还原**　暂停播放后选择参考人物。新建人物会使用预览中选中的原生基底。覆盖已有角色时，未替换的部件沿用该角色的原生造型。换下一套前可以先还原。

不同来源的体型、权重和头发长度存在差异。建议在近景检查肩颈、袖口和配饰，再播放动作检查穿插。详见[造型拼装指南](docs/外部人物造型拼装.md)。

## 道具、镜头与乐库

在 **场景与道具** 中搜索人物或道具，先检查所属对象，再切换显示状态。标有只读或受保护的对象无法在这里修改。摄影模式下可使用自由视角。其他插件正在控制镜头时，按界面提示交接。

在 **乐库** 中选择歌曲和演唱版本，点击播放。需要离线文件时使用「提前编译」或「导出歌曲」。批量导出前展开当前版本音轨，取消不需要的轨道。已有同名文件会保留。封面来自本地 GakuStage 封面目录，缺少封面不影响试听。

## 遇到问题

| 现象 | 先检查 |
| --- | --- |
| 桌面端显示离线 | 确认目录层级、游戏路径、Loader 日志及插件版本。更新后重启游戏 |
| 转换器缺少模块或无法启动 | 完整解压同一版本，检查 `runtime`、`ResourceBackend/.venv` 和 `Import` 是否齐全 |
| 旧任务提示缺少源数据 | 重新导出完整任务。不要手动创建空目录或空清单 |
| 列表里有卡片但看不到人物 | 检查源文件是否移动、参考人物是否可用、两人是否重叠 |
| 部件不能单独替换 | 尝试整模，或换用有完整源部件的卡片 |

提交 [Issue](https://github.com/54yq/GakuActors/issues) 时，请提供版本、模型来源、操作步骤和错误信息。日志中请先遮盖用户名和本机路径，不要上传游戏资源或未获授权的模型。

## 构建和许可

参阅[Windows 构建与打包](release/构建说明.md)、[第三方来源](release/第三方来源.md)和[许可声明](THIRD_PARTY_NOTICES.md)。项目采用 [AGPL-3.0-only](LICENSE)，早期代码保留 [MIT 许可](Original-MIT.txt)，集成相机和桌面端含 [GPL-3.0 组件](camera-core/LICENSE)。

本项目是非官方工具。发布包不包含游戏、Loader、人物模型、歌曲或下载器。请仅使用有权使用的资源。
