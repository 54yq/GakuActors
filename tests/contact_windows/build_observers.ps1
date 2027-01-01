#Requires -Version 7.0
# Standalone test executables only. Run in a configured x64 MSVC environment.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Repo,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [Parameter(Mandatory)][string]$Python
)
$ErrorActionPreference = 'Stop'
$project = (Resolve-Path -LiteralPath $Repo).Path
$compiler = (Get-Command cl.exe -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
$interpreter = (Get-Command $Python -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if (Test-Path -LiteralPath $out) {throw 'Choose a new temporary output directory.'}
$oldTemp = $env:TEMP
$oldTmp = $env:TMP
$flags = @('/nologo','/std:c++20','/utf-8','/EHsc','/MT','/W4','/bigobj','/DNOMINMAX','/wd4456',
           "/I$out","/I$PSScriptRoot","/I$project/tests","/I$project/include","/I$project/src","/I$project/vendor")
function Invoke-ContactCompiler {
    & $compiler @flags @args
    if ($LASTEXITCODE) {throw "MSVC failed with $LASTEXITCODE"}
}
New-Item -ItemType Directory -Path $out | Out-Null
Push-Location -LiteralPath $out
try {
    $env:TEMP = $out
    $env:TMP = $out
    & $interpreter -B (Join-Path $PSScriptRoot 'prepare_observer.py') $project $out
    if ($LASTEXITCODE) {throw 'Could not instrument replay sources.'}
    Invoke-ContactCompiler /O2 /c "$project/src/ExternalFbx.cpp" "$project/src/ExternalRig.cpp"
    Invoke-ContactCompiler /O2 external_cloth_replay.cpp ExternalRig.obj ExternalFbx.obj /Fe:contact_fbx.exe
    Invoke-ContactCompiler /O2 pmx_skirt_replay.cpp ExternalRig.obj ExternalFbx.obj /Fe:contact_pmx.exe
} finally {
    Pop-Location
    $env:TEMP = $oldTemp
    $env:TMP = $oldTmp
}
