[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Native,
    [Parameter(Mandatory)][string]$Preview,
    [Parameter(Mandatory)][string]$Dress,
    [Parameter(Mandatory)][string]$Runtime,
    [Parameter(Mandatory)][string]$Desktop,
    [Parameter(Mandatory)][string]$Templates,
    [Parameter(Mandatory)][string]$Output
)
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot
$dst=[IO.Path]::GetFullPath($Output)
if(Test-Path -LiteralPath $dst){throw "Choose a fresh directory: $dst"}
$kit="$dst/Import"
$worker="$kit/tools/ExternalModel"
$python="$dst/ResourceBackend/.venv/Scripts"
foreach($dir in $python,"$worker/Editor","$kit/Templates","$kit/tests","$dst/ModelPreview"){
    New-Item -Type Directory -Path $dir -Force | Out-Null
}
Copy-Item -LiteralPath "$Desktop/GakuActors.Desktop.exe" $dst
Copy-Item -LiteralPath "$Native/GakuActors.Convert.exe" $dst
Copy-Item -LiteralPath "$Native/GakuActors.Convert.exe" "$dst/ModelPreview/GakuActors.Fit.exe"
Copy-Item -LiteralPath "$Preview/GakuActors.Preview.exe" "$dst/ModelPreview"
Copy-Item -LiteralPath $Dress "$kit/scspdress.bundle"
foreach($file in 'external_pose.exe','external_rig.exe'){
    Copy-Item -LiteralPath "$Native/$file" $kit
    Copy-Item -LiteralPath "$Native/$file" (Join-Path $kit ($file.Replace('external_', 'scsp_')))
}
python -B "$PSScriptRoot/public_inputs.py" $dst
if($LASTEXITCODE){throw 'Cannot create release fixtures'}
foreach($file in 'GakuActors.Desktop.licenses','GakuActors.Vgmstream'){
    Copy-Item -LiteralPath "$Desktop/$file" $dst -Recurse
}
# Archive users need links to the matching docs without bundling example images.
$version=(Select-String -Path "$repo/desktop-rust/Cargo.toml" -Pattern '^version = "([0-9.]+)"').Matches[0].Groups[1].Value
if (!$version) { throw 'Missing desktop package version' }
$docBase="https://github.com/54yq/GakuActors/blob/v$version"
$readme=[IO.File]::ReadAllText("$repo/README.md")
$readme=$readme -replace '\]\((?!(?:https?://|#))([^)]+)\)', ("]($docBase/" + '$1' + ')')
[IO.File]::WriteAllText("$dst/README.md", $readme)
foreach($file in 'GakuActors.ico','GakuActors-Music.ico','Repair-Shortcuts.ps1','RESOURCE-LIBRARY.md','Open-ResourceLibrary.ps1','Update-ResourceCatalog.py','desktop-rust/Cargo.lock'){
    Copy-Item -LiteralPath "$repo/$file" $dst
}
'..' | Set-Content "$dst/game-root.txt" -Encoding ascii
foreach($file in 'scsp','mltd','cgss','uma','uma-no-eye'){
    Copy-Item -LiteralPath "$Templates/$file.hair" "$kit/Templates"
}
foreach($file in 'import_job','scsp_materials','source_outline','wardrobe','facewear','convert_cast','live_surface','live_hair','check_surface','stage_cast','verify_cast','source_face','source_job','source_skin','uma_parts','portable_surface','source_requirements'){
    Copy-Item -LiteralPath "$repo/tools/ExternalModel/$file.py" $worker
}
Copy-Item "$repo/tools/ExternalModel/live_profiles.json" $worker
foreach($file in 'LiveEye.shader','LiveHair.shader','BuildLiveHair.cs'){
    Copy-Item "$repo/tools/ExternalModel/Editor/$file" "$worker/Editor"
}
Copy-Item "$repo/tests/check_external_dynamics.py" "$kit/tests"
foreach($file in 'inline.py','orbit.py','preview.py','neck_fit.py'){
    Copy-Item "$repo/tools/ModelPreview/$file" "$dst/ModelPreview"
}
foreach($file in 'model_icon_cache.py','model_parts.py','music_catalog.py'){
    Copy-Item "$repo/desktop-rust/src/$file" "$dst/ModelPreview"
}
foreach($file in 'LICENSE','THIRD_PARTY_NOTICES.md'){
    Copy-Item "$repo/$file" "$dst/ModelPreview"
}
foreach($file in '第三方来源.md','vgmstream-disable-txtp.patch','requirements-windows.txt'){
    Copy-Item "$PSScriptRoot/$file" $dst
}
# Both the existing desktop and converter use this interpreter location.
# Keep an isolated embeddable distribution here, never copy a virtual environment.
$runtimeRoot=(Resolve-Path $Runtime).Path
foreach($file in Get-ChildItem -LiteralPath $runtimeRoot -File -Recurse){
    $rel=$file.FullName.Substring($runtimeRoot.Length+1).Replace('\','/')
    if($rel -match '(^|/)(__pycache__|tests|SelfTest|bin)/|\.(pyc|pyo|pdb|pyi|lib|whl|iobj|ipdb)$'){continue}
    $out=Join-Path "$dst/runtime" $rel
    [IO.Directory]::CreateDirectory((Split-Path $out)) | Out-Null
    [IO.File]::Copy($file.FullName,$out)
}
foreach($file in 'python.exe','python3.dll','python313.dll','vcruntime140.dll','vcruntime140_1.dll'){
    Copy-Item "$dst/runtime/$file" $python
}
'../../../runtime/python313.zip','../../../runtime','../../../runtime/Lib/site-packages' |
    Set-Content "$python/python313._pth" -Encoding ascii
& "$python/python.exe" -I -B -c "import numpy, UnityPy, PIL, ctypes, ssl, astc_encoder, etcpak"
if($LASTEXITCODE){throw 'Portable dependency check failed'}
