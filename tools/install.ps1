# Installs the patch folder into the game's mods_upload directory and seeds its user-editable config on first install.
param([string]$GameDir = '')

$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
if (-not $GameDir) { $GameDir = Split-Path (Split-Path $repo -Parent) -Parent }

$modName = 'LBTD&HRT Shield COMP Patch'
$target = Join-Path (Join-Path $GameDir 'mods_upload') $modName
New-Item -ItemType Directory -Force (Join-Path $target 'native') | Out-Null
New-Item -ItemType Directory -Force (Join-Path $target 'defaults') | Out-Null

Copy-Item -LiteralPath (Join-Path $repo 'mod.xml') -Destination (Join-Path $target 'mod.xml') -Force
Copy-Item -LiteralPath (Join-Path $repo 'README.md') -Destination (Join-Path $target 'README.md') -Force
Copy-Item -LiteralPath (Join-Path $repo 'defaults\settings.ini') -Destination (Join-Path $target 'defaults\settings.ini') -Force
Copy-Item -LiteralPath (Join-Path $repo 'native\LBTD_HRT_Shield_COMP_Patch.dll') -Destination (Join-Path $target 'native\LBTD_HRT_Shield_COMP_Patch.dll') -Force

$configDir = Join-Path $env:LOCALAPPDATA 'KillHouseGames\DoorKickers2\dk2ml\LBTD_HRT_Shield_COMP_Patch'
New-Item -ItemType Directory -Force $configDir | Out-Null
$configFile = Join-Path $configDir 'settings.ini'
if (-not (Test-Path -LiteralPath $configFile)) {
    Copy-Item -LiteralPath (Join-Path $repo 'defaults\settings.ini') -Destination $configFile
    Write-Host "Created default config: $configFile"
} else {
    Write-Host "Keeping existing config: $configFile"
}

Write-Host "Installed $target"
Write-Host 'Enable the mod in the Mods menu, then fully exit and restart the game.'
