[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('plugin','desktop')][string]$Kind,
    [Parameter(Mandatory)][string]$InputRoot,
    [Parameter(Mandatory)][string]$OutputZip
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$source = (Resolve-Path -LiteralPath $InputRoot).Path
$dest = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputZip)
if (Test-Path -LiteralPath $dest) { throw "Already exists: $dest" }
$work = Join-Path (Split-Path $dest) ([guid]::NewGuid().ToString())
$stage = Join-Path $work 'payload'
$archive = Join-Path $work 'checked.zip'
if ($work.StartsWith($source.TrimEnd('\')+'\',[StringComparison]::OrdinalIgnoreCase)) { throw 'Choose an output outside InputRoot' }
New-Item -ItemType Directory -Path $stage -Force | Out-Null
if ($Kind -eq 'plugin') {
    Copy-Item -LiteralPath (Join-Path $source 'GakuActors.dll') -Destination $stage
    $gpl = 'GakuActors-GPL-3.0.txt'
} else {
    foreach ($name in 'GakuActors.Desktop.exe','GakuActors.Desktop.licenses','runtime','GakuActors.Vgmstream') {
        if (!(Test-Path -LiteralPath (Join-Path $source $name))) { throw "Missing desktop component: $name" }
    }
    Get-ChildItem -LiteralPath $source -Force | Copy-Item -Destination $stage -Recurse -Force
    $gpl = 'GakuActors.Desktop-GPL-3.0.txt'
}
Copy-Item -LiteralPath "$PSScriptRoot/camera-core/LICENSE" -Destination (Join-Path $stage $gpl) -Force
& "$PSScriptRoot/Copy-ReleaseLicenses.ps1" -OutputRoot $stage
[IO.Compression.ZipFile]::CreateFromDirectory($stage,$archive)
$zip = [IO.Compression.ZipFile]::OpenRead($archive)
try {
    foreach ($file in Get-ChildItem -LiteralPath $stage -File -Recurse -Force) {
        $key = $file.FullName.Substring($stage.Length+1).Replace('\','/')
        $entry = $zip.GetEntry($key)
        if (!$entry) { throw "Missing: $key" }
        $stream = $entry.Open()
        try {
            if ((Get-FileHash -InputStream $stream).Hash -ne (Get-FileHash -LiteralPath $file.FullName).Hash) { throw "Invalid: $key" }
        } finally { $stream.Dispose() }
    }
} finally { $zip.Dispose() }
[IO.File]::Move($archive,$dest)
if ((Resolve-Path -LiteralPath $work).Path -eq $work -and (Split-Path $work) -eq (Split-Path $dest)) {
    Remove-Item -LiteralPath $work -Recurse -Force
}
Get-FileHash -LiteralPath $dest
