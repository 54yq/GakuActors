# 来源与许可

- 直接网格对照使用 Kazuma Hatta 的 [MMDBridge v1.3.0](https://github.com/rintrint/mmdbridge/releases/tag/v1.3.0) 本机测试包。核对该版 README、`docs/how_to_use.md` 和 `mmdbridge_scripts/other_scripts/mmdbridge_obj_general.py` 的公开接口用法。项目独立实现 `tools/ExternalModel/pmx_mesh.py`，只读取绘制时的顶点、索引、分区和帧号。未移植上游实现，未修改或分发测试包。MMDBridge 代码采用 [MIT 许可](https://github.com/rintrint/mmdbridge/blob/v1.3.0/LICENSE)，MMD 和其他组件按各自许可处理。验证包 SHA-256 为 `4eb8947520d652aa2b39e1a2122b0991732dc3d8943c85390aa72cfcc64f1502`。网格核验脚本在本机使用 [NumPy 2.0.2](https://github.com/numpy/numpy/tree/v2.0.2)，仅供开发验证。

- 动态对照工具 `tests/mmd_export.cpp` 与 `tests/mmd_export.def` 在独立的 MMD 9.32 x64 开发副本中使用本机 `Data/MMDExport.lib`、`MMDExport.h` 0.07 描述的公开导出接口以及动作捕捉提供程序接口。参考 [Heresy 的 DxOpenNI2](https://github.com/KHeresy/DxOpenNI2) 中 `DxOpenNI2.cpp`（Git blob `843138c641fd9eb0087278fc21410b54c36bd628`，MIT）的函数签名核对 ABI。仅独立实现接口，没有复制或移植其实现。测试不使用 Kinect、OpenNI 或 NiTE。MMD、导入库、测试 DLL 和测试资产均不打入发行包。`mmd_frames.py` 与下述静态工具使用相同的本机 pywin32。

- 离线测试工具 `tools/ExternalModel/mmd_reference.py` 调用本机单独安装的 [MikuMikuDance 9.32 x64](https://sites.google.com/view/vpvp/)（樋口優）。查阅随附的 `readme.txt`、`Data/MMDExport.h` 0.07 以确认接口范围。通过应用自身保存的单模型 PMM 2 工程和静帧独立实现比对，未复制或链接 MMD 代码、头文件及库。Windows 窗口操作使用开发环境的 [pywin32 312](https://github.com/mhammond/pywin32)（Mark Hammond 等，发行元数据标注 PSF）的 win32gui 和 win32process。两者均未修改，产品运行无需安装，不随包分发。测试模型、工程和图片仅保留在本地。

- 乐库在内存中解码 AWB 音轨时使用 vgmstream r2117 的 clHCA，源码与授权文本保留在 `vendor/clhca/`。16 位采样的缩放系数与同版 vgmstream 的 WAV 导出保持一致。桌面包中的授权文本位于 `GakuActors.Vgmstream/COPYING`。

- 乐库清单解码和资源头掩码格式参考 [gkmasToolkit](https://github.com/kishidanatsumi/gkmasToolkit) 的 `ManifestDecryptor.py`、`octodb.proto` 和 `MaskedHeaderStream.py`。Live 音频导出使用 [UnityPy](https://github.com/K0lb3/UnityPy) 及其依赖；安装目录中的 `runtime/Lib/site-packages` 保留各发行包的许可与元数据。通用音频解码使用 [vgmstream](https://github.com/vgmstream/vgmstream)；安装目录 `GakuActors.Vgmstream` 保留发布包的许可证和随附文件。

- `include/GakuPlugin.h`、`include/GakuPaths.h`：复制自本地 `source-clock-fix/include`，基线 Git 提交 `5ecedd0`。为 GakuLoader C ABI v1 消费者头文件，未改动；随附来源仓的 MIT 许可于 `vendor/GakuMotion-LICENSE.txt`。不声称这些文件为本项目原创。
- `include/GakuMotionControlV1.h` 基于 GakuMotion Contributors 的 [GakuMotion 公开接口](https://github.com/crested-ezios/GakuMotion/blob/773883c4af27fe8d01011795e66cc07f3b6b53ff/include/GakuMotionControlV1.h)。与 2026-12-26 的 Motion Beta 开发版同步，增加 FormationAssignTrack 枚举并扩展命令掩码。Actors 仅读取播放和编队状态。MIT 许可全文见 `vendor/GakuMotion-LICENSE.txt`。
- `include/GakuActorsModelScale.h` 是本项目与 [GakuStage 2.2.0](https://github.com/54yq/GakuStage/tree/v2.2.0) 共用的只读接口，版本为 `gakuactors.model-scale/v1`。由 Actors 提供模型基准倍率，Stage 可选读取。
- `vendor/imgui/`：复制自同一基线的 Dear ImGui 源码，保持文件内容及 `LICENSE.txt`；MIT 许可，Copyright (c) 2014-2023 Omar Cornut。
- `vendor/nlohmann/json.hpp`：复制自本地 `source/GakuLocalify-hosted/src/deps/nlohmann/json.hpp`，未改动。其头部保留 Niels Lohmann 的版权和 MIT 许可说明。
- `camera-core/` 基于本地 GakuLocalify hosted 源码及其相机、输入屏蔽实现，基线提交 `cd5db7bda8009bdd52aed43309c7b827f681fbb3`，包含当地后续修改。该代码遵循 GPL-3.0，文本见 `camera-core/LICENSE`；相机组件保留 GPLv3 许可。构建保留了部分未启用的 Localify 源码以满足编译依赖；运行时不启用其汉化界面和翻译钩子。
- `vendor/localify-camera/` 是早期整理的相机源文件快照，不参与构建。
- 人物／服装目录读取参考了本地 `gakumas-mod-runtime/manager/src/CampusUiProbe.cpp` 中的 Master 枚举方式和 `GakuLocalify-hosted/src/GakumasLocalify/Hook.cpp` 中的身体、头部关系。新实现独立编写，没有嵌入这些项目的运行时。
- 特殊人物工厂、原生角色管理器和摄影场景方法名称，通过当前安装游戏的离线 IL2CPP metadata 检查。名称和参数数量属于接口线索；不构成可调用性或实机成功证据。

本项目不包含游戏 metadata、人物模型、服装、贴图、头像或其他游戏资源；设计稿使用文字占位与示例数据。

- `src/NativeResources.inl` 中的道具名称保护规则改编自 GakuMotion 的 `src/GkLiveActorPropPolicy.hpp`，场景视觉节点名称分类参考 `src/GkStageManager.hpp`，基线提交 `1757f8e`。其 MIT 许可及版权声明保存在 `vendor/GakuMotion-LICENSE.txt`。
- 摄影背景载入钩子的接口定位和预设名称参考同一提交中的 `src/GkStageLoadOverride.hpp`、`src/GkStageLoadPolicy.hpp`；纯色相机操作及场景保护名单参考 `src/GkStageManager.hpp` 和 `src/GkStageRuntime.hpp`。本项目的实现及生命周期保护仍需单独验证。
- Rust 窗口使用的运行时依赖由 `desktop-rust/Cargo.lock` 锁定；所选 MIT 许可文本和各库版权声明保存在 `desktop-rust/licenses/`。窗口程序发布时应一并提供这些许可文件。
- 资源管理窗口使用 Slint 1.19.0，选择 GPL-3.0 许可；其 software renderer 和 Winit 后端通过显式特性启用。Slint 保留 GPLv3 许可。`build-desktop.ps1` 收集 Cargo 依赖许可及版本清单；锁定源码依赖见 `desktop-rust/Cargo.lock`。乐库的原有 Win32 入口保留在同一程序的独立启动分支中。

模型实体问题的排查另参考了用户提供的 `https://github.com/chihya72/gakumas-modding` 文档及其链接的 `gakumas-mod-runtime` 项目，核对了实际资产加载、网格／材质／骨骼和初始化的边界。未复制该 GPL 项目的加载／替换源代码；本插件使用独立实现的元数据调用桥接与游戏原生角色加载入口，不将替换现有网格冒充新增完整角色。

`compat/gakumotion-visual-handoff.patch` 针对 GakuMotion 基线 `1757f8e` 增加资源控制交接服务；补丁涉及的 GakuMotion 源码继续遵循其 MIT 许可，版权和许可文本见 `vendor/GakuMotion-LICENSE.txt`。

## ufbx 0.17.1

External FBX parsing uses ufbx (Copyright © 2020 Samuli Raivio) under the MIT license. See [license text](vendor/ufbx/LICENSE) and [upstream](https://github.com/ufbx/ufbx/tree/v0.17.1).

## 独立包的许可文件

项目代码采用 AGPL-3.0-only，旧 MIT 授权继续有效。GPLv3 组件按 GPLv3 与 AGPLv3 第 13 条组合。对应源码、构建脚本见 https://github.com/54yq/GakuActors/releases 的同版本标签。
插件与桌面包均保留 GakuActors.licenses 目录，按仓库相对路径存放声明。资源后端来源见 resource-backend/THIRD_PARTY_NOTICES.md；相机依赖 UnityResolve、ImGui 和接口头文件见 camera-core/src 下各自许可。vendor 下保留 GakuMotion、ImGui、Localify、nlohmann/json、clhca 及实际使用的 ufbx 的原始文本。收录许可不代表每个程序均链接全部组件。

## ActorReplacement PMX preview

Port by crested-ezios from https://github.com/crested-ezios/ActorReplacement (experiment/yyb-sos-native-return), integrated via https://github.com/54yq/GakuActors/pull/6 at b506a471b97037b5c9cc9a381b8794204ae60352. MIT, copyright RinhaReplacement Contributors and GakuMotion Contributors (2026). Full upstream terms in vendor/ActorReplacement/LICENSE and contribution terms in Original-MIT.txt.
Adapted src/PmxPreview.hpp, PmxPreviewStream.hpp, PmxSosArchive.hpp, PmxSosPlayback.hpp, PmxMaterialStyle.hpp and tools/pmx/build_candidate.py for multi-actor preview, generic stream metadata and DesktopProtocol controls. Blender and MMD Tools are external authoring tools. No PMX models, VMD motions or baked archives are supplied.

## External model conversion and preview

The portable release ships the official Windows embeddable CPython 3.13.17 runtime
and the packages pinned in [requirements-windows.txt](release/requirements-windows.txt).
These include [UnityPy 1.25.4](https://github.com/K0lb3/UnityPy) by K0lb3 and contributors,
[Pillow 11.3.0](https://github.com/python-pillow/Pillow) by its contributors and
[NumPy 2.3.5](https://github.com/numpy/numpy) by NumPy Developers. Package metadata
and licenses are in runtime/Lib/site-packages. See [source links](release/第三方来源.md).
The independent material writer uses UnityPy object APIs and our blank shader
templates built with Unity 6000.0.77f1. The offline mannequin and test sequences
are generated by release/public_inputs.py. No editor, artist model, user card,
game capture or recorded performance is included.

## 裙摆约束的原理参考

- Magica Soft 的 Magica Cloth 2 在线手册 [Shape Restoration](https://magicasoft.jp/en/mc2_magicacloth_shaperestoration/) 和 [BoneCloth advanced settings](https://magicasoft.jp/en/mc2_bonecloth_mesh/) 介绍了相邻三角形的形状恢复与骨链之间的连接。查阅日期为 2026-12-27，页面未标明补丁版本。
- `ExternalSkirtBend.hpp`、`ExternalJacketHem.hpp` 及关联测试由本项目独立实现，依赖插件现有的网格、绑定和碰撞接口。未复制或移植 Magica Cloth 或游戏代码，未引入其运行库。用于验证的用户模型、序列化参数与录制数据均不随插件分发。
