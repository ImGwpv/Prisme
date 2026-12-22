# Builds the optimised VST3 and packs it, with its French instructions, into dist\.
$ErrorActionPreference = 'Stop'
$BuildDir = "$PSScriptRoot\build"
if (Test-Path "$PSScriptRoot\local.ps1") { . "$PSScriptRoot\local.ps1" }

$env:PRISME_LTO = 'ON'
& "$PSScriptRoot\build.ps1" Prisme_VST3
$result = $LASTEXITCODE
$env:PRISME_LTO = 'OFF'            # the next development build goes back to fast linking
if ($result) { exit $result }

$cache = Get-Content "$BuildDir\CMakeCache.txt"
$cmake = ($cache | Select-String '^CMAKE_COMMAND:INTERNAL=(.*)$').Matches[0].Groups[1].Value
$version = ($cache | Select-String '^CMAKE_PROJECT_VERSION:STATIC=(.*)$').Matches[0].Groups[1].Value

$dist = "$PSScriptRoot\dist"
$stage = "$BuildDir\package"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $dist, $stage | Out-Null
Copy-Item -Recurse "$BuildDir\Prisme_artefacts\Release\VST3\Prisme.vst3" $stage
# UTF-8 with BOM, so that Notepad shows the accents on any Windows.
[IO.File]::WriteAllText("$stage\LISEZ-MOI.txt", [IO.File]::ReadAllText("$PSScriptRoot\LISEZ-MOI.txt").Replace("`r`n", "`n").Replace("`n", "`r`n"), (New-Object Text.UTF8Encoding $true))

# CMake writes standard zip paths; Compress-Archive in Windows PowerShell uses backslashes.
Push-Location $stage
& $cmake -E tar cf "$dist\Prisme-$version-Windows.zip" --format=zip Prisme.vst3 LISEZ-MOI.txt
Pop-Location
Get-ChildItem $dist | Select-Object Name, Length
exit 0
