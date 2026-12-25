# Run in an x64 Visual Studio developer shell. No extra SDK or downloads.
param([string]$OutputRoot='')
$ErrorActionPreference='Stop'
$repo=(Resolve-Path "$PSScriptRoot/../..").Path
if(!$OutputRoot){$OutputRoot=Join-Path $repo 'build/ModelPreviewPackage'}
$root=(New-Item -ItemType Directory -Path $OutputRoot -Force).FullName
$dir=(New-Item -ItemType Directory -Path "$root/ModelPreview" -Force).FullName
& cl.exe /nologo /O2 /EHsc /std:c++20 /utf-8 /DNOMINMAX /MT "$PSScriptRoot/Render.cpp" "/Fo$root/Render.obj" "/Fe$dir/GakuActors.Preview.exe"
if($LASTEXITCODE){throw 'Preview build failed'}
$modules='model_parts.py','model_icon_cache.py','music_catalog.py'
foreach($m in $modules){Copy-Item "$repo/desktop-rust/src/$m" $dir -Force}
Copy-Item "$PSScriptRoot/check_inline.py","$PSScriptRoot/inline.py","$PSScriptRoot/neck_fit.py","$PSScriptRoot/check_orbit.py","$PSScriptRoot/orbit.py","$PSScriptRoot/preview.py","$PSScriptRoot/README.md","$repo/LICENSE","$repo/THIRD_PARTY_NOTICES.md" $dir -Force
# Include corresponding source and build entry in this independent optional archive.
$src="$dir/source"
foreach($path in 'tools/ModelPreview/Render.cpp','tools/ModelPreview/Orbit.hpp','tools/ModelPreview/check_orbit.py','tools/ModelPreview/inline.py','tools/ModelPreview/neck_fit.py','tools/ModelPreview/check_inline.py','tools/ModelPreview/orbit.py','desktop-rust/src/model_parts.py','desktop-rust/src/model_icon_cache.py','desktop-rust/src/music_catalog.py','tools/ModelPreview/build.ps1','tools/ModelPreview/preview.py','tools/ModelPreview/README.md','tools/ExternalModel/Preview.hpp','src/ExternalFbx.hpp','LICENSE','THIRD_PARTY_NOTICES.md'){
    New-Item -ItemType Directory -Path (Split-Path "$src/$path") -Force|Out-Null
    Copy-Item "$repo/$path" "$src/$path" -Force
}
Compress-Archive -LiteralPath $dir -DestinationPath "$root/GakuActors-ModelPreview.zip" -Force
