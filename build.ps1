#Requires -Version 5.1
[CmdletBinding()]
param(
    [ValidateSet('All','Runtime','Tests','Import')][string]$Target='All',
    [string]$OutputRoot='',
    [string]$PortableVisualStudio='',
    [string]$WindowsSdkRoot='',
    [string]$RustDesktopExe='',
    [string]$Cmake='',
    [string]$ConanToolchain='',
    [string]$CmakeVisualStudio=''
)
$ErrorActionPreference='Stop'
$repo=$PSScriptRoot
if(-not $OutputRoot){$OutputRoot=Join-Path $repo 'build'}
$OutputRoot=[IO.Path]::GetFullPath($OutputRoot)
if(-not $PortableVisualStudio){
    $finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    if(Test-Path $finder){$PortableVisualStudio=& $finder -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath}
}
if(-not $PortableVisualStudio){throw 'Pass -PortableVisualStudio or install the MSVC x64 toolset.'}
$toolset=Get-ChildItem -LiteralPath (Join-Path $PortableVisualStudio 'VC/Tools/MSVC') -Directory | Sort-Object {[version]$_.Name} -Descending | Select-Object -First 1
if(-not $WindowsSdkRoot){$WindowsSdkRoot=(Get-ItemProperty 'HKLM:/SOFTWARE/Microsoft/Windows Kits/Installed Roots' -ErrorAction SilentlyContinue).KitsRoot10}
if(-not $WindowsSdkRoot){throw 'Pass -WindowsSdkRoot.'}
$sdk=Get-ChildItem -LiteralPath (Join-Path $WindowsSdkRoot 'Include') -Directory | Sort-Object Name -Descending | Select-Object -First 1
if(-not $toolset -or -not $sdk){throw 'MSVC or Windows SDK inputs missing.'}
$compiler=Join-Path $toolset.FullName 'bin/Hostx64/x64/cl.exe'
$env:INCLUDE=@((Join-Path $toolset.FullName 'include'),(Join-Path $WindowsSdkRoot "Include/$($sdk.Name)/ucrt"),(Join-Path $WindowsSdkRoot "Include/$($sdk.Name)/um"),(Join-Path $WindowsSdkRoot "Include/$($sdk.Name)/shared"),(Join-Path $WindowsSdkRoot "Include/$($sdk.Name)/winrt")) -join ';'
$env:LIB=@((Join-Path $toolset.FullName 'lib/x64'),(Join-Path $WindowsSdkRoot "Lib/$($sdk.Name)/ucrt/x64"),(Join-Path $WindowsSdkRoot "Lib/$($sdk.Name)/um/x64")) -join ';'
$env:PATH=(Join-Path $toolset.FullName 'bin/Hostx64/x64')+';'+$env:PATH
New-Item -ItemType Directory -Path $OutputRoot,(Join-Path $OutputRoot 'obj') -Force | Out-Null
$common=@('/nologo','/std:c++20','/utf-8','/EHsc','/MT','/W4','/DNOMINMAX',"/I$repo/include","/I$repo/src","/I$repo/vendor","/I$repo/vendor/imgui")
Push-Location -LiteralPath $OutputRoot
try {
    if($Target -eq 'Import'){
        # Keep dependency assertion paths relative in distributed import tools.
        $importFlags=$common + @("/d1trimfile:$repo\")
        & $compiler @importFlags /O2 /c "$repo/src/ExternalFbx.cpp" "$repo/src/ExternalRig.cpp"
        if($LASTEXITCODE){throw 'External rig compilation failed'}
        foreach($tool in 'tests/external_rig','tests/external_pose','tests/wearables','tests/scsp_materials','tools/ExternalModel/Convert'){
            $name=if($tool.EndsWith('/Convert')){'GakuActors.Convert'}else{Split-Path $tool -Leaf}
            & $compiler @importFlags /O2 "$repo/$tool.cpp" ExternalFbx.obj ExternalRig.obj "/Fe$OutputRoot/$name.exe"
            if($LASTEXITCODE){throw "Build failed for $name"}
            if($name -in @('wearables','scsp_materials')){
                & "$OutputRoot/$name.exe"
                if($LASTEXITCODE){throw "Tests failed for $name"}
            }
        }
    }
    if($Target -in @('All','Tests')){
        # Compare the plugin descriptor with the desktop manifest, even if
        # integrated-cmake contains a version header from an older build.
        $manifest=Get-Content -LiteralPath (Join-Path $repo 'desktop-rust/Cargo.toml') -Raw
        $package=[regex]::Match($manifest,'(?ms)^\[package\]\s*(.*?)(?=^\[|\z)').Groups[1].Value
        $version=[regex]::Match($package,'(?m)^version\s*=\s*"([0-9]+\.[0-9]+\.[0-9]+[-+a-zA-Z0-9.]*)"').Groups[1].Value
        if(-not $version){throw 'Missing desktop package version.'}
        Set-Content -LiteralPath (Join-Path $OutputRoot 'obj/GakuActorsVersion.h') -Encoding Ascii -Value ('#define GAKUACTORS_VERSION "'+$version+'"')
        $common+="/I$OutputRoot/obj"
        $isolatedTemp=Join-Path $OutputRoot 'test-temp'
        New-Item -ItemType Directory -Path $isolatedTemp -Force | Out-Null
        $env:TEMP=$isolatedTemp;$env:TMP=$isolatedTemp
        & $compiler @common (Join-Path $repo 'tests/external_pause.cpp') "/Fo$OutputRoot/obj/external_pause.obj" "/Fe$OutputRoot/external_pause.exe"
        if($LASTEXITCODE -ne 0){throw 'External pause tests did not compile.'}
        & (Join-Path $OutputRoot 'external_pause.exe')
        if($LASTEXITCODE -ne 0){throw 'External pause tests failed.'}
        & $compiler @common (Join-Path $repo 'tests/external_skirt_layers.cpp') "/Fo$OutputRoot/obj/external_skirt_layers.obj" "/Fe$OutputRoot/external_skirt_layers.exe"
        if($LASTEXITCODE -ne 0){throw 'External skirt tests did not compile.'}
        & (Join-Path $OutputRoot 'external_skirt_layers.exe')
        if($LASTEXITCODE -ne 0){throw 'External skirt tests failed.'}
        foreach($name in 'actor_surface_fit','eye_visibility','pmx_grip','external_hair_roots','pmx_jaw'){
            & $compiler @common (Join-Path $repo "tests/$name.cpp") "/Fo$OutputRoot/obj/$name.obj" "/Fe$OutputRoot/$name.exe"
            if($LASTEXITCODE -ne 0){throw "Build failed for $name"}
            & (Join-Path $OutputRoot "$name.exe")
            if($LASTEXITCODE -ne 0){throw "Tests failed for $name"}
        }
        & $compiler @common (Join-Path $repo 'tests/eye_highlight.cpp') "/Fo$OutputRoot/obj/eye_highlight.obj" "/Fe$OutputRoot/eye_highlight.exe"
        if($LASTEXITCODE -ne 0){throw 'eye_highlight tests did not compile.'}
        & (Join-Path $OutputRoot 'eye_highlight.exe')
        if($LASTEXITCODE -ne 0){throw 'eye_highlight tests failed.'}
        & $compiler @common (Join-Path $repo 'tests/scsp_pads.cpp') "/Fo$OutputRoot/obj/scsp_pads.obj" "/Fe$OutputRoot/scsp_pads.exe"
        if($LASTEXITCODE -ne 0){throw 'scsp_pads tests did not compile.'}
        & (Join-Path $OutputRoot 'scsp_pads.exe')
        if($LASTEXITCODE -ne 0){throw 'scsp_pads tests failed.'}
        & $compiler @common (Join-Path $repo 'tests/external_drape.cpp') "/Fo$OutputRoot/obj/external_drape.obj" "/Fe$OutputRoot/external_drape.exe"
        if($LASTEXITCODE -ne 0){throw 'external_drape tests did not compile.'}
        & (Join-Path $OutputRoot 'external_drape.exe')
        if($LASTEXITCODE -ne 0){throw 'external_drape tests failed.'}
        & $compiler @common (Join-Path $repo 'tests/sekai_face.cpp') "/Fo$OutputRoot/obj/sekai_face.obj" "/Fe$OutputRoot/sekai_face.exe"
        if($LASTEXITCODE -ne 0){throw 'sekai_face tests did not compile.'}
        & (Join-Path $OutputRoot 'sekai_face.exe')
        if($LASTEXITCODE -ne 0){throw 'sekai_face tests failed.'}
        & $compiler @common (Join-Path $repo 'tests/live_face.cpp') "/Fo$OutputRoot/obj/live_face.obj" "/Fe$OutputRoot/live_face.exe"
        if($LASTEXITCODE -ne 0){throw 'live_face tests did not compile.'}
        & (Join-Path $OutputRoot 'live_face.exe')
        if($LASTEXITCODE -ne 0){throw 'live_face tests failed.'}
        & $compiler @common (Join-Path $repo 'tests/contact_batch.cpp') "/Fo$OutputRoot/obj/contact_batch.obj" "/Fe$OutputRoot/contact_batch.exe"
        if($LASTEXITCODE -ne 0){throw 'contact_batch tests did not compile.'}
        & (Join-Path $OutputRoot 'contact_batch.exe')
        if($LASTEXITCODE -ne 0){throw 'contact_batch tests failed.'}
        & $compiler @common (Join-Path $repo 'tests/external_cgss_head.cpp') "/Fo$OutputRoot/obj/external_cgss_head.obj" "/Fe$OutputRoot/external_cgss_head.exe"
        if($LASTEXITCODE -ne 0){throw 'external_cgss_head tests did not compile.'}
        & (Join-Path $OutputRoot 'external_cgss_head.exe')
        if($LASTEXITCODE -ne 0){throw 'external_cgss_head tests failed.'}
        & $compiler @common (Join-Path $repo 'tests/source_scale.cpp') "/Fo$OutputRoot/obj/source_scale.obj" "/Fe$OutputRoot/source_scale.exe"
        if($LASTEXITCODE -ne 0){throw 'source_scale tests did not compile.'}
        & (Join-Path $OutputRoot 'source_scale.exe')
        if($LASTEXITCODE -ne 0){throw 'source_scale tests failed.'}
        & $compiler @common (Join-Path $repo 'tests/fabric_sides.cpp') "/Fo$OutputRoot/obj/fabric_sides.obj" "/Fe$OutputRoot/fabric_sides.exe"
        if($LASTEXITCODE -ne 0){throw 'fabric_sides tests did not compile.'}
        & (Join-Path $OutputRoot 'fabric_sides.exe')
        if($LASTEXITCODE -ne 0){throw 'fabric_sides tests failed.'}
        & $compiler @common (Join-Path $repo 'tests/skirt_proxy.cpp') "/Fo$OutputRoot/obj/skirt_proxy.obj" "/Fe$OutputRoot/skirt_proxy.exe"
        if($LASTEXITCODE -ne 0){throw 'Skirt proxy tests did not compile.'}
        & (Join-Path $OutputRoot 'skirt_proxy.exe')
        if($LASTEXITCODE -ne 0){throw 'Skirt proxy tests failed.'}
        & $compiler @common (Join-Path $repo 'tests/core_tests.cpp') "/Fo$OutputRoot/obj/tests.obj" "/Fe$OutputRoot/core_tests.exe" ole32.lib windowscodecs.lib crypt32.lib bcrypt.lib
        if($LASTEXITCODE -ne 0){throw 'Core tests did not compile.'}
        & (Join-Path $OutputRoot 'core_tests.exe')
        if($LASTEXITCODE -ne 0){throw 'Core tests failed.'}
        & $compiler @common (Join-Path $repo 'tests/translator_fit.cpp') "/Fo$OutputRoot/obj/translator_fit.obj" "/Fe$OutputRoot/translator_fit.exe"
        if($LASTEXITCODE -ne 0){throw 'Translator fit tests did not compile.'}
        & (Join-Path $OutputRoot 'translator_fit.exe') (Join-Path $repo 'tools/ExternalModel/TranslatorFit.json')
        if($LASTEXITCODE -ne 0){throw 'Translator fit tests failed.'}
        & $compiler @common (Join-Path $repo 'tests/desktop_listener_tests.cpp') "/Fo$OutputRoot/obj/desktop-listener.obj" "/Fe$OutputRoot/desktop_listener_tests.exe" advapi32.lib
        if($LASTEXITCODE -ne 0){throw 'Desktop listener tests did not compile.'}
        & (Join-Path $OutputRoot 'desktop_listener_tests.exe')
        if($LASTEXITCODE -ne 0){throw 'Desktop listener test failed.'}
        $uiSources=@('vendor/imgui/imgui.cpp','vendor/imgui/imgui_draw.cpp','vendor/imgui/imgui_widgets.cpp','vendor/imgui/imgui_tables.cpp') | ForEach-Object {Join-Path $repo $_}
        New-Item -ItemType Directory -Path (Join-Path $OutputRoot 'startup-obj') -Force | Out-Null
        & $compiler @common /bigobj (Join-Path $repo 'tests/startup_policy_tests.cpp') @uiSources "/Fo$OutputRoot/startup-obj/" "/Fe$OutputRoot/startup_policy_tests.exe" user32.lib comdlg32.lib ole32.lib windowscodecs.lib crypt32.lib advapi32.lib bcrypt.lib
        if($LASTEXITCODE -ne 0){throw 'Startup policy tests did not compile.'}
        & (Join-Path $OutputRoot 'startup_policy_tests.exe')
        if($LASTEXITCODE -ne 0){throw 'Startup policy tests failed.'}
        $faceUiObjects=@('imgui','imgui_draw','imgui_widgets','imgui_tables') | ForEach-Object {Join-Path $OutputRoot "startup-obj/$_.obj"}
        & $compiler @common /bigobj (Join-Path $repo 'tests/face_tuning_ui.cpp') @faceUiObjects "/Fo$OutputRoot/obj/face-tuning-ui.obj" "/Fe$OutputRoot/face_tuning_ui.exe" user32.lib imm32.lib dwmapi.lib
        if($LASTEXITCODE -ne 0){throw 'Face tuning UI tests did not compile.'}
        & (Join-Path $OutputRoot 'face_tuning_ui.exe')
        if($LASTEXITCODE -ne 0){throw 'Face tuning UI tests failed.'}
        & $compiler @common (Join-Path $repo 'tests/desktop_transport_child.cpp') "/Fo$OutputRoot/obj/transport-child.obj" "/Fe$OutputRoot/desktop_transport_child.exe"
        if($LASTEXITCODE -ne 0){throw 'Desktop transport child did not compile.'}
        & $compiler @common (Join-Path $repo 'tests/desktop_transport_tests.cpp') "/Fo$OutputRoot/obj/transport-test.obj" "/Fe$OutputRoot/desktop_transport_tests.exe"
        if($LASTEXITCODE -ne 0){throw 'Desktop transport test did not compile.'}
        & $compiler @common (Join-Path $repo 'tests/desktop_mock_host.cpp') "/Fo$OutputRoot/obj/desktop-mock.obj" "/Fe$OutputRoot/desktop_mock_host.exe"
        if($LASTEXITCODE -ne 0){throw 'Desktop mock host did not compile.'}
        & (Join-Path $OutputRoot 'desktop_transport_tests.exe') (Join-Path $OutputRoot 'desktop_transport_child.exe')
        if($LASTEXITCODE -ne 0){throw 'Desktop transport round trip failed.'}
        if($RustDesktopExe){
            & $compiler @common (Join-Path $repo 'tests/desktop_rust_transport_tests.cpp') "/Fo$OutputRoot/obj/transport-rust.obj" "/Fe$OutputRoot/desktop_rust_transport_tests.exe"
            if($LASTEXITCODE -ne 0){throw 'Rust desktop transport test did not compile.'}
            & (Join-Path $OutputRoot 'desktop_rust_transport_tests.exe') $RustDesktopExe
            if($LASTEXITCODE -ne 0){throw 'Rust desktop transport round trip failed.'}
        }
    }
    if($Target -in @('All','Runtime')){
        & $compiler @common /O2 "$repo/tools/ExternalModel/Convert.cpp" "$repo/src/ExternalFbx.cpp" "$repo/src/ExternalRig.cpp" "/Fe$OutputRoot/GakuActors.Convert.exe"
        if($LASTEXITCODE -ne 0){throw 'External converter build failed.'}
        if(-not $Cmake){$command=Get-Command cmake -ErrorAction SilentlyContinue;if($command){$Cmake=$command.Source}}
        if(-not $Cmake -or -not $ConanToolchain){throw 'The integrated plugin requires -Cmake and -ConanToolchain (generated from camera-core/hosted/conanfile.py).'}
        if(-not $CmakeVisualStudio){$CmakeVisualStudio=$PortableVisualStudio}
        $integratedBuild=Join-Path $OutputRoot 'integrated-cmake'
        & (Join-Path $repo 'build-camera-core.ps1') -Cmake $Cmake -ConanToolchain $ConanToolchain -VisualStudio $CmakeVisualStudio -OutputRoot $integratedBuild
        $binary=Join-Path $integratedBuild 'artifacts/hosted/Release/GakuActors.dll'
        Copy-Item -LiteralPath $binary -Destination (Join-Path $OutputRoot 'GakuActors.dll') -Force
        & (Join-Path $repo 'Copy-ReleaseLicenses.ps1') -OutputRoot $OutputRoot
        Copy-Item -LiteralPath (Join-Path $repo 'camera-core/LICENSE') -Destination (Join-Path $OutputRoot 'GakuActors-GPL-3.0.txt') -Force
    }
    if($Target -in @('All','Tests') -and (Test-Path (Join-Path $OutputRoot 'GakuActors.dll'))){
        & $compiler @common (Join-Path $repo 'tests/abi_tests.cpp') "/Fo$OutputRoot/obj/abi.obj" "/Fe$OutputRoot/abi_tests.exe"
        if($LASTEXITCODE -ne 0){throw 'ABI tests did not compile.'}
        & (Join-Path $OutputRoot 'abi_tests.exe') (Join-Path $OutputRoot 'GakuActors.dll')
        if($LASTEXITCODE -ne 0){throw 'ABI tests failed.'}
    }
} finally {Pop-Location}
Write-Host 'GakuActors local build completed. No game files were modified.'
