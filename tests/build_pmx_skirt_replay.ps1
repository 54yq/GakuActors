#Requires -Version 7.0
# Run inside an x64 MSVC developer shell. All generated sources stay in a
# private test directory, and neither executable is linked into GakuActors.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$OutputDirectory,
    [switch]$JacketExperiment
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$src = Join-Path $root 'src'
$compiler = (Get-Command cl.exe -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
$path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if (Test-Path -LiteralPath $path) { throw 'Use a new test directory.' }
$out = (New-Item -ItemType Directory -Path $path).FullName
$flags = @('/nologo','/std:c++20','/utf-8','/EHsc','/MT','/W4','/O2','/bigobj','/DNOMINMAX',
    "/I$root/include","/I$src","/I$root/vendor")
function Invoke-ReplayCompile {
    param([string[]]$Files)
    & $compiler @flags @Files
    if ($LASTEXITCODE -ne 0) { throw "Compile or link failed ($LASTEXITCODE)" }
}
Push-Location -LiteralPath $out
try {
    $test = Join-Path $PSScriptRoot 'pmx_skirt_replay.cpp'
    Invoke-ReplayCompile @('/c',"$src/ExternalFbx.cpp","$src/ExternalRig.cpp")
    Invoke-ReplayCompile @($test,'ExternalRig.obj','ExternalFbx.obj','/Fepmx_skirt_replay.exe')
    if ($JacketExperiment) {
        # Only the isolated comparison build can enter the PMX jacket path.
        # Fail if the matching logic moves, rather than patching an unknown version.
        $probe = Join-Path $out 'jacket'
        New-Item -ItemType Directory -Path $probe | Out-Null
        Copy-Item -LiteralPath "$src/ExternalRig.cpp" -Destination $probe
        $hem = Get-Content -LiteralPath "$src/ExternalJacketHem.hpp" -Raw -Encoding utf8
        $guard = 'panels.empty()||rig.profile=="PMX"||'
        $weight = 'float w=mass*t*t*(3.f-2.f*t)*.9f/std::sqrt(1.f+reach);'
        foreach ($key in @($guard,$weight)) {
            if ($hem.IndexOf($key) -lt 0 -or $hem.IndexOf($key) -ne $hem.LastIndexOf($key)) {
                throw 'Recheck jacket applicability and weighting against the current source.'
            }
        }
        $hem = $hem.Replace($guard,'panels.empty()||').Replace($weight,'(void)reach; float w=mass*t*t*(3.f-2.f*t);')
        Set-Content -LiteralPath "$probe/ExternalJacketHem.hpp" -Value $hem -NoNewline -Encoding utf8NoBOM
        Invoke-ReplayCompile @('/c',"$probe/ExternalRig.cpp",'/Fojacket/ExternalRig.obj')
        Invoke-ReplayCompile @('/DGAKU_TEST_PMX_JACKET',$test,'/Fojacket/pmx_skirt_replay.obj',
            'jacket/ExternalRig.obj','ExternalFbx.obj','/Fepmx_skirt_jacket.exe')
    }
} finally {
    Pop-Location
}
