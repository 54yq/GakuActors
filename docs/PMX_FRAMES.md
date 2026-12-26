# MMDExport 逐帧对照

本机开发测试使用 Windows x64、MMD 9.32 英文界面、MSVC C++20、Windows SDK、Python 和 pywin32。用单独的测试目录，不要替换已有的动作捕捉插件。所有工程和导出文件留在本机。

## 准备

使用全新的输出目录。将自己安装的 MMD 主程序、Data 和空 UserFile 目录放在输出目录下的 MMD 里。验证 Data 中没有其他 DxOpenNI.dll，再使用 VS x64 开发环境从项目目录运行以下命令。输出目录放一份本机 ExternalReference.json。示例使用 PowerShell 7 并在输出目录构建。

```powershell
$repo = $PWD.Path
Set-Location $out
New-Item -ItemType Directory MMD/Frames -ErrorAction Stop
if (Test-Path MMD/Data/DxOpenNI.dll) { throw '请选择新的 MMD 测试副本' }
$flags = @('/nologo','/std:c++20','/utf-8','/EHsc','/MT','/O2','/bigobj','/DNOMINMAX',"/I$repo/src","/I$repo/vendor")
cl @flags /LD "$repo/tests/mmd_export.cpp" MMD/Data/MMDExport.lib /FeMMD/Data/DxOpenNI.dll /link "/DEF:$repo/tests/mmd_export.def" /IMPLIB:provider.lib
if ($LASTEXITCODE) { throw 'provider build failed' }
(Get-FileHash MMD/Data/DxOpenNI.dll).Hash | Set-Content MMD/Frames/provider.sha256 -Encoding ascii
cl @flags /c "$repo/src/ExternalRig.cpp" "$repo/src/ExternalFbx.cpp"
if ($LASTEXITCODE) { throw 'rig build failed' }
foreach ($tool in 'pmx_adaptation','pmx_frames') {
    cl @flags "$repo/tests/$tool.cpp" ExternalRig.obj ExternalFbx.obj "/Fe$tool.exe"
    if ($LASTEXITCODE) { throw 'test build failed' }
}
```

## 采样

每次只开一个测试实例。用绝对路径指定可信 PMX，避免 MMD 旧版路径限制。输出子目录必须不存在。测试插件通过 MMD 的动作捕捉提供程序接口在宿主回调里读取导出函数，始终报告没有跟踪对象，不访问传感器。MMD 物理关闭，测试脚本只操作本次进程。出现未知对话框或超时要检查该测试窗口，避免误用上一轮请求或残留样本。

```powershell
$tools = "$repo/tools/ExternalModel"
./pmx_adaptation.exe ExternalReference.json --source-tables $model | Set-Content source.json -Encoding utf8
python -B "$tools/mmd_frames.py" MMD $model sample source.json
if ($LASTEXITCODE) { throw 'capture failed' }
./pmx_frames.exe ExternalReference.json $model sample
if ($LASTEXITCODE) { throw 'comparison failed' }
python -B "$tools/mmd_frame_report.py" . sample
```

查看 index.html。可向报告脚本依次传入多个样本目录名。保留每个样本的工程、动作、键值、帧数据、图片和 comparison.json。模型未提供通道时跳过该表情，不以合成数据补齐。

## 数据边界

- 0 至 8 帧为固定的单关节和组合测试。动作按语义角色和源索引解析，每帧均写入 VMD 键。Actors 离线侧直接读同一份键值，使用真实 PMX 拟合与载体绑定矩阵。用手臂、手指和头发等分组传播三条受控旋转，不求解任意 VMD、IK、次级物理或游戏动画图。
- 每帧文本首行为秒数、骨骼数、表情数和材质数。随后每骨一行原生世界矩阵，使用行向量。下一行为表情权重。末尾每材质一行，依次为漫反射、环境、镜面、自发光的四分量和高光指数。按原始索引关联，保留空名和重名。
- shared 只比较能唯一对应的人形角色。先剔除静止矩阵和坐标轴差异，再比较旋转分量与原点位移。原始数据来自 MMDExport。Actors 世界矩阵由离线回放求值。
- motionMm 比较三角形角点相对静止帧的位移，单位为毫米。sameRestMm 将拟合权重作用于同一份源顶点和源旋转中心，用来隔离体型和初始姿态差异。每个角点参与一次统计，共享顶点会重复计数。只支持 BDEF 和直接顶点表情。单独运行 pmx_frames 会重建源顶点，独立的绘制缓冲验证见下文。
- diffuseMaxDelta 只核对可见材质分区的漫反射 RGBA。静帧采用 MMD 自带的图片输出和 Actors 人物卡渲染，后者沿用静态法线并自动取景。实机光照、材质球、透明排序和 BakeMesh 需另验。

## 直接读取 MMD 绘制网格

准备一份独立的 [MMDBridge 1.3.0](https://github.com/rintrint/mmdbridge/releases/tag/v1.3.0) 测试副本，使用其中的 MMD 9.32 x64 英文界面，保持 out 为空。检查程序与首轮 MMD 版本一致。将项目的 `tools/ExternalModel/pmx_mesh.py` 放到它的 mmdbridge_scripts 目录。在插件设置中选择该脚本，起止 0 至 9，30 fps，AVI 导出调用模式 ScriptCallSetting=1。避免同时启用 MME。原始参考程序和游戏安装均无需安装 MMDBridge。

1. 用上面的 MMDExport 流程得到 sample 目录。在另一个空目录 draw 中，用同一个模型与 source.json 运行绘制采集。脚本只向该副本的 out 写入测量数据，主控将文件转移到新建的 draw。核对两份 keys.vmd 完全相同。
2. 用游戏当前载体的绑定表运行全网格回放。若当前使用原生裙摆，在 sample 后、--full-grid 前追加对应 .skin 文件。核实载体、PMX、附件一致。只有实际场景中已暂停的 PMX 独立角色才能用于 BakeMesh 读回。
3. 在能导入 GakuAutoTools 客户端的 Python 3.10 或更新环境执行实机读取。`$library` 是含有 External/Audit 和 NativeSkirt 的 Actors 根目录。校验场景中的模型摘要、实际绑定表和裙摆来源。用安装 NumPy 的 Python 执行独立核验。没有实机数据时省略 --live，不会把离线结果标为实测。

```powershell
python -B "$tools/mmd_frames.py" $bridge $model draw source.json --draw
if ($LASTEXITCODE) { throw 'draw capture failed' }
if ((Get-FileHash draw/keys.vmd).Hash -ne (Get-FileHash sample/keys.vmd).Hash) { throw 'different motion' }
./pmx_frames.exe sample/bind.json $model sample --full-grid
if ($LASTEXITCODE) { throw 'grid evaluation failed' }
python -B "$tools/pmx_full_bake.py" sample $instance --library $library
if ($LASTEXITCODE) { throw 'BakeMesh failed' }
python -B "$tools/pmx_grid.py" draw sample --live sample
```

9.32 的这条 AVI 路径先绘制再更新动作。固定用绘制包 1 至 9 对照动作 0 至 8，检查首帧重复、末帧复位、逐帧索引、表情和姿态匹配。时序不符即拒绝。MMDBridge 的索引从 1 开始。源网格按原始索引统计，含初始透明材质。拟合和预览只统计有渲染分区的原始角点，附加翅膀、底座及反面不重复计入。报告分别列出源坐标差、预览坐标差、拟合绝对位置和相对首帧的位移差。只要有任一坐标不同就计入非零，不用容差置零。

`PmxBdef.hpp` 用导出骨骼矩阵和原始权重重建源姿态，按父子顺序求值，保持单精度运算顺序。只有旋转相同且复投影后的关节位置也一致时才继承父级蒙皮矩阵。独立平移仅凭舍入后的世界坐标可能有多解，需要再对照绘制顶点。源重建不读取绘制顶点。

默认 solved 包含防穿模，另可选 `--layer skinOnly` 和 `--layer pmxSource` 供诊断，网格报告只接收 solved。旧接口自动分段，保留每页的实际 Unity 帧号。一组姿态可跨多个 Unity 渲染帧。对照包括单姿态接触求解，未覆盖连续物理模拟、任意动作、SDEF、QDEF 和最终着色像素。

## 原始骨架和游戏驱动

PMX 的初始坐标、法线、骨长和表情位移来自原文件。载体拟合只负责识别动作关节、摆动骨和接触区域。舞台在外部角色根节点下创建私有骨架，读取游戏旋转与髋部运动，在源关节上重新求姿态。按 PMX 数字索引解算父子关系和付与。BDEF 在作者单位下按原始顺序计算，最后转到游戏坐标。眼动和摆动只叠加相对位移，衣料与发束仍使用实时接触求解。

角色状态中的 `pmxStage` 记录私有骨架的更新帧、异常和眼骨数量。`pmxBdef` 表示完整 BDEF 通道可用，`pmxBdefParts` 记录使用它的部件数。原始顶点在 CPU 上变形，实际渲染器使用本地单位骨避免重复蒙皮。材质、表情通道、阴影与渲染器保留。带 SDEF、QDEF 或不满足 BDEF 权重要求的模型继续走 Unity 权重路径。审计表中 `sourceSkeleton.offset` 前为原生绑定，后为与 mesh.bin 对齐的私有骨架。

### 检查

1. 用与 pmx_frames 相同的 MSVC 参数和依赖构建 `tests/pmx_stage.cpp`、`tests/pmx_rest_contact.cpp`、`tests/pmx_motion.cpp`。前两项验证骨长、混合权重和静止、相交、回位三种情况。执行 `./pmx_motion.exe $model sample draw`，只从模型、动作键和表情键求值，完成后才核对 MMDExport 矩阵和 MMDBridge 绘制数据。
2. 固定相同载体和姿态做全量回放。核对每一项的 `pmxBdef`、`contact`、原始文件哈希及各材质面角数量。比较 `position` 和 `frameDelta` 时，先将每帧原生顶点独立转换为 Unity 的单精度米制坐标。另保留先用原单位做差再换算的 `motion`，可观察换算顺序本身造成的差异。三项都不设误差容限。
3. 实际场景使用 `actors.external_status` 的 `inspect`、`offset`、`mesh_id`、`bake_indices` 和 `bake_pose={"liveFull":true}`。只允许本角色已登记的 PMX 网格。插件在渲染前直接调用当前渲染器的 BakeMesh。检查 `phase=pre_render`、`space=rendererLocal` 及起止帧相同，读取小端 float32 的 `positionsF32LE`。各网格可以在不同 Unity 帧返回，不能把它们拼成某一帧的同步快照。
4. 区分纯蒙皮、接触求解后的同姿态回放和实际场景数据。若源动作穿过碰撞面，保留并报告防穿模位移。零误差验收必须包含该位移。

给上面的 `pmx_full_bake.py` 命令加上 `--live-full` 可以在回放前检查真实渲染器。每次运行写入 `liveFull.json`，同时追加 `liveFull.jsonl` 日志。该项从完整的顶点数组计算边界与哈希，记录各自的帧号。另执行一次 `--layer skinOnly` 可独立保留纯蒙皮对照。两个回放层均保留完整的浮点数组。

### 开启 MMD 物理的对照

在独立的 MMD 副本中重置物理，核实菜单 269 选中、272 未选中。用同一模型与 VMD 连续采集第 0 至 8 帧，保留第 9 次回调。MMDExport 第 n 帧对应 MMDBridge 第 n+1 个绘制包。物理步进后，起始和末尾姿势相同也可能得到不同的顶点。不可逐帧挑选误差最小的绘制包。

```powershell
python -B tools/ExternalModel/pmx_grid.py $draw $grid --live $baked --physics $verification
```

提供物理采集的验证清单时，工具检查设置、模型和 VMD 哈希、逐帧时间、骨矩阵文件与顶点和索引文件哈希，以及相对关闭物理时的动作、表情与材质输入。关闭物理的用例仍需检查首尾完全重合。分别查看三个结果。

- `source` 使用导出的原生矩阵重建，包括隐藏面。浮点枢轴平移的逆运算可能有多个解。
- `unity.position` 将同动作和表情键的独立 BakeMesh 与开启物理的原生最终顶点比较，范围是游戏实际导入的可见面角。保留防穿模位移。此回放没有同步步进游戏的 Swing。
- `unityVsFitted` 验证游戏回放与离线求解一致性。此项为零仍需检查上一项。

在 Motion 实际播放期间，用同一实例的 `diag.burst`、`diag.physics` 和 `actors.external_status` 核对原生后端、求解次数、成功写入和失败次数。查看 `pmxStage.swingHairBones` 和 `swingHairSamples`，再检查 `swingHairDeltaMm`。探针在头部局部坐标中测量有权重的发束点，不能用角色整体移动证明发束在动。无独立发束绑定时，单凭物理桥成功不能判定发束已接管。动态袖骨仅在 PMX 刚体表、手臂祖先和目标袖链匹配时参与映射。

```powershell
python -B tools/ExternalModel/audit_swing.py --seconds 5 --slots 0 --out "$out/swing.json"
python -B tools/ExternalModel/audit_swing.py --slots 0 --replay "$out/swing.json"
```

采集命令只读，先开始播放再运行。输出文件不能已存在。默认检查全部已绑定槽位。`continuous` 要求至少三个样本，相邻采样间实例和代次不变，求解、写入序列和帧号均推进。它不保证两次采样之间每一帧均有写入。`hair.observed` 单独记录有无相对头部的运动。`peakStepMs` 是采样中的最大物理步长，不能把查询间隔当成物理步长。
