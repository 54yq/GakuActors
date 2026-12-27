[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$DesktopStage,
    [Parameter(Mandatory)][string]$PluginRoot,
    [Parameter(Mandatory)][string]$Work
)
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot
if(Test-Path $Work){throw 'Use an empty, new package location'}
$out=[IO.Path]::GetFullPath($Work)
$payload="$out/payload"
New-Item -Type Directory "$payload/GakuLoader" -Force | Out-Null
if(!(Test-Path -LiteralPath "$DesktopStage/runtime/python.exe" -PathType Leaf)){
    throw "Missing model interpreter"
}
foreach($file in 'ResourceBackend','External','ExternalModels','Wardrobe','ImportWork','Import/settings.json','Import/outfit-provider.txt','Import/Legacy'){
    if(Test-Path -LiteralPath "$DesktopStage/$file"){throw "Not a clean stage: $file"}
}
$worker=Join-Path $DesktopStage 'Import/tools/ExternalModel'
foreach($script in 'repair.py','performance.py','apply_source_face.py','check_shoulders.py','jaw_ribbons.py','limb_fit.py','foot_contacts.py'){
    if(Test-Path -LiteralPath "$worker/$script"){throw "Unexpected legacy script: $script"}
}
foreach($script in 'source_outline.py','source_requirements.py','source_job.py','source_skin.py','uma_parts.py'){
    if(!(Test-Path -LiteralPath "$worker/$script" -PathType Leaf)){throw "Missing source reader: $script"}
}
foreach($kind in 'plugin','desktop'){
    $source=if($kind -eq 'plugin'){$PluginRoot}else{$DesktopStage}
    $dst=if($kind -eq 'plugin'){"$payload/GakuLoader/plugins"}else{"$payload/GakuActors"}
    & "$repo/Package-Release.ps1" -Kind $kind -InputRoot $source -OutputZip "$out/$kind.zip"
    [IO.Compression.ZipFile]::ExtractToDirectory("$out/$kind.zip",$dst)
}
$version=(Select-String -Path "$repo/desktop-rust/Cargo.toml" -Pattern '^version = "([0-9.]+)"').Matches[0].Groups[1].Value
if(!$version){throw 'No release version'}
$zip="$out/GakuActors-v$version-win-x64.zip"
[IO.Compression.ZipFile]::CreateFromDirectory($payload,$zip)
Get-FileHash $zip
