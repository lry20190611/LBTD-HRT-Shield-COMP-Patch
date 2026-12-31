# Builds native\LBTD_HRT_Shield_COMP_Patch.dll with MSVC x64 and CMake.
# NMake is used deliberately: it works in the same environments where the game's mods are maintained and does not
# depend on Ninja being on PATH.
param(
    [string]$Config = 'Release',
    [string]$BuildDir = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$gameRoot = Split-Path (Split-Path $repo -Parent) -Parent
if (-not $BuildDir) { $BuildDir = Join-Path $gameRoot '_lbtd_hrtshield_build' }

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path -LiteralPath $vswhere)) {
    throw 'vswhere.exe not found; install Visual Studio 2022 (or its C++ Build Tools)'
}
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'MSVC x64 build tools not found' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

New-Item -ItemType Directory -Force $BuildDir | Out-Null
cmd /c "`"$vcvars`" >nul && cmake -S `"$repo`" -B `"$BuildDir`" -G `"NMake Makefiles`" -DCMAKE_BUILD_TYPE=$Config && cmake --build `"$BuildDir`""
if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }

$dll = Join-Path $BuildDir 'LBTD_HRT_Shield_COMP_Patch.dll'
if (-not (Test-Path -LiteralPath $dll)) { throw "the build produced no DLL: $dll" }
New-Item -ItemType Directory -Force (Join-Path $repo 'native') | Out-Null
Copy-Item -LiteralPath $dll -Destination (Join-Path $repo 'native\LBTD_HRT_Shield_COMP_Patch.dll') -Force
Write-Host "Built $dll"
