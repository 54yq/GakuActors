[CmdletBinding()]
param([Parameter(Mandatory)][string]$OutputRoot)
$ErrorActionPreference = 'Stop'
$required = @(
    'LICENSE','Original-MIT.txt','THIRD_PARTY_NOTICES.md',
    'camera-core/LICENSE','camera-core/src/deps/UnityResolve/LICENSE',
    'camera-core/src/host/GakuPlugin.LICENSE.txt','camera-core/src/imgui/LICENSE.txt',
    'vendor/ActorReplacement/LICENSE','vendor/GakuMotion-LICENSE.txt','vendor/clhca/COPYING','vendor/imgui/LICENSE.txt',
    'vendor/localify-camera/LICENSE','vendor/nlohmann/LICENSE.MIT',
    'resource-backend/LICENSE','resource-backend/THIRD_PARTY_NOTICES.md'
)
if (Test-Path "$PSScriptRoot/vendor/ufbx") { $required += 'vendor/ufbx/LICENSE' }
$copies = [ordered]@{
    'GakuActors-AGPL-3.0.txt' = 'LICENSE'
    'GakuActors-source-MIT.txt' = 'Original-MIT.txt'
    'THIRD_PARTY_NOTICES.md' = 'THIRD_PARTY_NOTICES.md'
}
foreach ($file in $required) {
    $path = Join-Path $PSScriptRoot $file
    if (!(Test-Path -LiteralPath $path -PathType Leaf) -or
        [string]::IsNullOrWhiteSpace([IO.File]::ReadAllText($path))) { throw "Missing license: $file" }
    $copies["GakuActors.licenses/$file"] = $file
}
if (!(Select-String -Quiet -SimpleMatch 'GNU AFFERO GENERAL PUBLIC LICENSE' "$PSScriptRoot/LICENSE") -or
    !(Select-String -Quiet -SimpleMatch 'MIT License' "$PSScriptRoot/Original-MIT.txt")) { throw 'Incorrect project license' }
foreach ($item in $copies.GetEnumerator()) {
    $src = Join-Path $PSScriptRoot $item.Value
    $dst = Join-Path $OutputRoot $item.Key
    New-Item -ItemType Directory -Force -Path (Split-Path $dst) | Out-Null
    Copy-Item -LiteralPath $src -Destination $dst -Force
    if ((Get-FileHash -LiteralPath $src).Hash -ne (Get-FileHash -LiteralPath $dst).Hash) { throw "License mismatch: $dst" }
}
