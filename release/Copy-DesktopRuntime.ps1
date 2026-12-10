#Requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$OutputRoot,
    [Parameter(Mandatory)][string]$PythonRuntime,
    [Parameter(Mandatory)][string]$VgmstreamDirectory
)
$ErrorActionPreference = 'Stop'
$runtime = (Resolve-Path -LiteralPath $PythonRuntime).Path
$decoder = (Resolve-Path -LiteralPath $VgmstreamDirectory).Path
$output = [IO.Path]::GetFullPath($OutputRoot)

foreach ($path in @(
    (Join-Path $runtime 'python.exe'),
    (Join-Path $runtime 'python313._pth'),
    (Join-Path $runtime 'LICENSE.txt'),
    (Join-Path $decoder 'vgmstream-cli.exe'),
    (Join-Path $decoder 'COPYING')
)) {
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing package dependency: $path" }
}
$pythonPaths = @(Get-Content -LiteralPath (Join-Path $runtime 'python313._pth') |
    ForEach-Object { $_.Trim() } | Where-Object { $_ -and !$_.StartsWith('#') })
if (($pythonPaths -join '|') -ne 'python313.zip|.|Lib/site-packages') {
    throw 'Use the isolated Python 3.13 runtime layout described in the release build instructions.'
}

$targetRuntime = Join-Path $output 'runtime'
$targetDecoder = Join-Path $output 'GakuActors.Vgmstream'
foreach ($target in @($targetRuntime, $targetDecoder)) {
    if (Test-Path -LiteralPath $target) { throw "Use a fresh package output directory: $target already exists." }
}
New-Item -ItemType Directory -Path $output -Force | Out-Null
# Keep runtime modules and license metadata. Drop wheel build products, tests,
# and optional features unused by the desktop's music and PNG workflows.
$sitePackages = 'Lib/site-packages/'
foreach ($file in Get-ChildItem -LiteralPath $runtime -Recurse -File) {
    $relative = $file.FullName.Substring($runtime.Length + 1).Replace('\', '/')
    if ($relative -match '(^|/)__pycache__/|\.(pyc|pyo|pyi|pxd|iobj|ipdb|pdb)$' -or
        $relative -match ('^' + $sitePackages + '(numpy/|numpy\.libs/|numpy-[^/]+\.dist-info/|Crypto/SelfTest/|bin/|PIL/_(avif|webp|imaging(cms|ft|math|morph|tk))\..+\.pyd$)')) {
        continue
    }
    $destination = Join-Path $targetRuntime $relative
    New-Item -ItemType Directory -Path (Split-Path -Parent $destination) -Force | Out-Null
    Copy-Item -LiteralPath $file.FullName -Destination $destination
}

# fmod-toolkit 0.1.3 has a Python fallback, but its positive clipping
# threshold is incorrect. Match the NumPy conversion when decoding float PCM.
$fmod = Join-Path $targetRuntime 'Lib/site-packages/fmod_toolkit/fmod.py'
$source = [IO.File]::ReadAllText($fmod).Replace("`r`n", "`n")
$oldFallback = @'
        values = struct.unpack("<%df" % (len(ptr_data) // 4), ptr_data)
        v_min = 1 / -32768
        v_max = 1 / 32767
        values = [-32768 if v < v_min else 32767 if v > v_max else int(v * (1 << 15)) for v in values]
        ptr_data = struct.pack("<%dh" % len(ptr_data), *values)
'@
$newFallback = @'
        from array import array

        values = struct.iter_unpack("<f", ptr_data)
        samples = array("h", (
            0 if sample != sample else -32768 if sample <= -1.0
            else 32767 if sample >= 32767 / 32768 else int(sample * 32768)
            for (sample,) in values
        ))
        ptr_data = samples.tobytes()
'@
$oldFallback = $oldFallback.Replace("`r`n", "`n")
$newFallback = $newFallback.Replace("`r`n", "`n")
if ($source.Contains($oldFallback)) {
    [IO.File]::WriteAllText($fmod, $source.Replace($oldFallback, $newFallback))
} elseif (!$source.Contains($newFallback)) {
    throw 'Review the fmod-toolkit PCM fallback before packaging a different version.'
}

Copy-Item -LiteralPath $decoder -Destination $targetDecoder -Recurse
& (Join-Path $targetRuntime 'python.exe') -I -B -X utf8 -c "from Crypto.Cipher import AES; AES.new(bytes(16), AES.MODE_ECB).encrypt(bytes(16)); import UnityPy, PIL.Image, struct; from fmod_toolkit.fmod import convert_pcm_float_to_pcm_int16 as pcm; assert struct.unpack('<5h', pcm(struct.pack('<5f', -1.0, 0.25, 0.5, 1.0, float('nan')))) == (-32768, 8192, 16384, 32767, 0)"
if ($LASTEXITCODE -ne 0) { throw 'Packaged Python runtime failed its import, AES, or PCM checks.' }
# The r2117 CLI returns 1 for its version-only invocation.
$decoderVersion = & (Join-Path $targetDecoder 'vgmstream-cli.exe') -V | ConvertFrom-Json
if (!$decoderVersion.version -or $decoderVersion.extensions.vgm -notcontains 'hca') {
    throw 'Packaged vgmstream failed its HCA support check.'
}
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '第三方来源.md'), (Join-Path $PSScriptRoot 'vgmstream-disable-txtp.patch') -Destination $output
