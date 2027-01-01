# 连续接触回放

用同一份实采骨架分别跑 FBX 和 PMX，比较裙面在相邻帧穿进、退出、再次穿进大腿的情况。测试不需要启动游戏。脚本在指定的新目录生成两份带观测代码的测试副本，原测试、插件和模型都保持原样。

## 运行

在配置好 x64 MSVC 和 Windows SDK 的 PowerShell 7 里，从仓库根目录运行。先把 `$rig`、`$frames` 设为配对的 rig.json 和 frames.bin 路径，把 `$fbx`、`$pmx` 设为相应的本机模型路径。使用新输出目录。

```powershell
$out = Join-Path $PWD 'build/contact-replay'
$tool = Join-Path $PWD 'tests/contact_windows'
python -B "$tool/test_contact_windows.py"
& "$tool/build_observers.ps1" -Repo $PWD -OutputDirectory $out -Python python
python -B "$tool/contact_windows.py" "$out/contact_fbx.exe" $rig $frames $fbx "$out/fbx.json.gz" --mode fbx
python -B "$tool/contact_windows.py" "$out/contact_pmx.exe" $rig $frames $pmx "$out/pmx.json.gz" --mode production
```

PMX 的 `labels`、`surface` 和 `bend` 是 [裙摆研究](../../docs/research/pmx-skirt-replay.md) 的对照模式。每次指定独立的输出文件，避免覆盖已有证据。原回放源码若有变化，构建脚本会核对插桩位置，无法唯一匹配时中止。

## 判读

- `windows` 按帧号和时间戳分段。漏帧、重复帧、倒序或相隔超过 100 毫秒时重新启动求解器。只剩一帧的片段无法判断连续性，会明确报错。
- 每帧同一片裙面即使碰到多片大腿面也只计一次。`hits` 为累计面帧数。`oneFrameHit` 表示只持续一帧，`oneFrameGap` 表示只断开一帧，`repeatEntry` 表示本段内又进入。首尾不推断丢失的状态。
- `stepMm` 记录相邻帧网格局部修正向量变化的最大长度，`rateMmPerSecond` 还考虑采样间隔。两者不能代表世界空间速度或接触力。画面是否能看到穿插仍需结合相机和遮挡复核。
- 核对 `modelSha256`、`rigSha256`、`framesSha256` 及原测试的 `originalExit`。退出码 4 表示无可测面，6 表示原回放未通过，二者均不能算作零穿插。退出码 0 仍需查残留相交、过伸和折角。输出中的帧号与面计数会和原测试结果交叉核对。
