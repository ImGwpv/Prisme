<#
  .\build.ps1 [target ...]     Compiles Prisme in Release (default: the VST3).
  Other targets: Prisme_Standalone, PrismeDspTests, PrismeRender, PrismeHost

  Needs the "Desktop development with C++" workload of Visual Studio 2022 or its Build Tools.
  Optional: a local.ps1 next to this file (not versioned) may set $VisualStudio, $BuildDir and $JuceDir.
#>
param([Parameter(ValueFromRemainingArguments = $true)][string[]]$Targets = @('Prisme_VST3'))

$VisualStudio = ''
$BuildDir = "$PSScriptRoot\build"
$JuceDir = ''
if (Test-Path "$PSScriptRoot\local.ps1") { . "$PSScriptRoot\local.ps1" }

if (-not $VisualStudio) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $VisualStudio = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    }
    if (-not $VisualStudio) { Write-Error 'Visual Studio 2022 with the C++ workload was not found.'; exit 1 }
}

$tools = "$VisualStudio\Common7\IDE\CommonExtensions\Microsoft\CMake"
$cmake = "$tools\CMake\bin\cmake.exe"
$ninja = "$tools\Ninja\ninja.exe"

cmd /c "`"$VisualStudio\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>nul && set" | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($Matches[1])" -Value $Matches[2] }
}

if (-not (Test-Path "$BuildDir\build.ninja")) {
    & $cmake -S $PSScriptRoot -B $BuildDir -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" -DCMAKE_BUILD_TYPE=Release "-DPRISME_JUCE_DIR=$JuceDir"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
if ($null -ne $env:PRISME_LTO) { & $cmake "-DPRISME_LTO=$env:PRISME_LTO" $BuildDir | Out-Null }

& $cmake --build $BuildDir --target $Targets -- -k 0
exit $LASTEXITCODE
