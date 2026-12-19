# PMX 预览与流式播放接入说明

本分支在 `GakuActors v0.9.1` 基础上接入了源自 [ActorReplacement](https://github.com/crested-ezios/ActorReplacement) 的纯 PMX 网格/材质/流式播放核心，将其挂载到 `GakuActors` 既有的场景人物生命周期与桌面协议之上。

## 架构切分

- **载体由 `GakuActors` 管理**：不再 hook 摄影选角网格或借用特定角色槽位，而是直接通过 `NativeApi::FindActor(instance, scene)` 定位已构建的 `CampusActorController`，捕获其原生 `Renderer` 的 `enabled` 状态并隐藏，在人物 `Transform` 下挂载 `GakuActors PMX preview` 子节点；卸载、移除人物、离场或 `Shutdown` 时自动还原原生 `Renderer` 并销毁预览节点。支持摄影与 Live 场景的多槽位同时挂载。
- **核心模块**：
  - [PmxPreviewStream.hpp](../src/PmxPreviewStream.hpp)：`ARPMX001` / `ARPMX002` / `ARPMX003` 容器解析与 30 fps 顶点/稀疏 UV 插值。
  - [PmxSosArchive.hpp](../src/PmxSosArchive.hpp) & [PmxSosPlayback.hpp](../src/PmxSosPlayback.hpp)：通用化 `YYB4SOS1` 分块流式容器解码（LZ4 raw block + 词平面差分还原 + BCrypt SHA-256 校验 + 双块异步预取），按档案头与内嵌 `ARPMX003` 静态段动态读取顶点数、帧数、材质数与稀疏 UV 通道数。
  - [PmxMaterialStyle.hpp](../src/PmxMaterialStyle.hpp)：针对游戏角色着色器 `Campus/Actor/Default` 的材质属性映射。
  - [PmxPreview.hpp](../src/PmxPreview.hpp)：多槽位 `PmxPreviewManager`（主线程 IL2CPP/Unity 资源构建、帧更新、Seek/暂停与离场清理）。

## 桌面协议扩展（`DesktopProtocol` v1）

所有命令仅在已确认的摄影或 Live 场景且目标人物构建完成（`get_IsBuildSuccess == true`）时执行；若该人物正被 `ResourceControls` 隐藏，需先恢复原生模型显隐。

| Action | 请求字段 | 说明 |
| --- | --- | --- |
| `pmx_attach` | `instance` (int), `path` (string), 可选 `paused` (bool) | 在目标人物挂载 `.arpmx` 或 `YYB4SOS1` 容器；流式容器异步预热首帧后自动接管渲染 |
| `pmx_detach` | `instance` (int) 或 `all: true` | 卸载指定人物或全部 PMX 预览并恢复原生 `Renderer` |
| `pmx_seek` | `instance` (int), `frame` (int >= 0) 或 `seconds` (number >= 0), 可选 `paused` (bool) | 跳转到指定帧/秒数并可选切换暂停状态（`frame` 与 `seconds` 互斥） |
| `pmx_status` | 无额外字段 | 返回顶层 `pmx` 状态及 `snapshot` |

`snapshot` 新增字段：
- `pmx_status`：最近一次 PMX 操作的状态提示。
- `pmx_attachments`：当前挂载列表，每项包含 `instance`、`scene`、`path`、`format`、`state`（`loading`/`playing`/`paused`/`error`）、`error`、`vertex_count`、`frame_count`、`current_frame`、`elapsed`、`paused`。

## 容器格式与着色器映射

### `ARPMX001` / `ARPMX002` / `ARPMX003`（单文件烘焙包，上限 96 MiB / 262,144 顶点）
- **Header（32 bytes）**：`magic[8]`（`ARPMX001`/`002`/`003`）+ `uint32 vertexCount, indexCount, frameCount, fps(=30)`。
- **Appearance header（`002`/`003`）**：`uint32 materialCount (<=512), textureCount (<=256)`。
- **Body**：`int32 triangles[indexCount]` → `float3 positions[frameCount * vertexCount * 3]` →（`002`/`003`）`float2 uvs[vertexCount]` → `PreviewMaterial[materialCount]`（28 bytes：`indexCount, textureIndex, diffuse[4], flags(DoubleSided=1|TextureAlpha=2)`）→ 纹理列表（`uint32 len + PNG/JPEG`）→（`003`）稀疏动态 UV0：`uint32 count` + `uint32 indices[count]` + `float2 values[frameCount * count]`。

### `YYB4SOS1`（大文件流式分块容器，无 96 MiB 限制）
- **Header（76 bytes）**：`magic[8] ("YYB4SOS1")` + `uint32 version(=1), blockWidth(1..64), fps(=30), frameCount, blockCount` + `uint64 staticBytes, directoryOffset` + `uint8 staticSha256[32]`。
- **Static blob**：紧随 Header 之后，内容为无运动帧的 `ARPMX003` 静态外观段（到 `animatedUvIndices` 为止，不含动态帧采样）。
- **Encoded blocks**：每个块按位置（lane 0）和稀疏 UV（lane 1）分别进行行间 XOR 差分 + 4 字节平面拆分的 raw LZ4 block 压缩。
- **Directory + Digest**：位于 `directoryOffset`，含 `blockCount * 2` 个 48 字节目录项（`uint64 offset, uint32 compressed, uint32 raw, uint8 sha256[32]`）及末尾 32 字节目录 SHA-256。

### `Campus/Actor/Default` 属性映射
克隆载体材质后，除了把漫反射贴图填入 `_BaseMap` / `_MainTex` / `_BaseColorMap` / `_BaseTex` 并设置 `_BaseColor` / `_Color`，针对游戏角色 Shader 额外执行：
- `_ShadeMap` ← 原始漫反射贴图（借用载体自身 Ramp 作为光照响应）
- `_DefMap` ← 1x1 中性定义纹理（sRGB `(188, 0, 0, 0)`，消除载体原有衣物粗糙度/金属度纹理图案）
- `_ShadeMultiplyColor` ← `(0.75, 0.79, 0.86, 1.0)`
- `_LayerWeight` ← `0.0`，`_RampAddColor` ← `(0, 0, 0, 0)`
- 双面材质设置 `_Cull = 0.0`

## 离线资产导出

仓库附带 [tools/pmx/build_candidate.py](../tools/pmx/build_candidate.py)，可在安装了 MMD Tools 的 Blender 3.6+ 环境中将 `.pmx` + `.vmd` 烘焙为 `preview.arpmx`（`ARPMX002` / `ARPMX003`）：

```powershell
& '<Blender>/blender.exe' --background --factory-startup --python-exit-code 1 `
    --python tools/pmx/build_candidate.py -- `
    --model '<model>.pmx' --motion '<clip>.vmd' --id my-model --output build/pmx/my-model --game-preview-only
```

## 当前边界与后续二开方向

1. **驱动方式**：当前仅支持离线求值后的顶点位置 + 稀疏 UV 帧驱动（30 fps 线性插值），不包含游戏内实时骨骼重定向、裙摆/头发物理及表情口型驱动。
2. **UI 与资源后端**：本分支仅打通 C++ 运行时与 `DesktopProtocol` v1 控制面；Slint 桌面端文件选择/进度条 UI（`desktop-rust/`）与自动化管线集成（`resource-backend/`）留待后续二开。
3. **资产不含在仓库中**：第三方 PMX/VMD 模型与大型流式容器需由用户或开发者本地生成。
