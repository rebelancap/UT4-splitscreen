# Install / uninstall the UTSplit plugin folder into the UT4 game's Plugins dir.
# Adds files only: <Game>\UnrealTournament\Plugins\UTSplit\ (no original game file is touched).
param(
    [switch]$Uninstall,
    [string]$GameDir = 'C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament'
)
$ErrorActionPreference = 'Stop'
$Repo = Split-Path -Parent $PSScriptRoot
$Plugins = Join-Path $GameDir 'UnrealTournament\Plugins'
if (-not (Test-Path $Plugins)) { throw "Plugins dir not found: $Plugins" }
$Dest = Join-Path $Plugins 'UTSplit'

if ($Uninstall) {
    if (Test-Path $Dest) {
        Remove-Item -Recurse -Force $Dest
        Write-Host "Removed $Dest"
    } else {
        Write-Host "Not installed ($Dest absent)"
    }
    exit 0
}

$Src = Join-Path $Repo 'build\UTSplit'
$Dll = Join-Path $Src 'Binaries\Win64\UE4-UTSplit-Win64-Shipping.dll'
if (-not (Test-Path $Dll)) { throw "Build first (scripts\build.ps1): $Dll missing" }
if (Get-Process -Name 'UE4-Win64-Shipping' -ErrorAction SilentlyContinue) { throw 'UT4 is running; close it first.' }

New-Item -ItemType Directory -Force (Join-Path $Dest 'Binaries\Win64') | Out-Null
Copy-Item -Force (Join-Path $Src 'UTSplit.uplugin') $Dest
Copy-Item -Force (Join-Path $Src 'BUILD-INFO.txt') $Dest
Copy-Item -Force $Dll (Join-Path $Dest 'Binaries\Win64')
Write-Host "Installed to $Dest"
Get-Content (Join-Path $Dest 'BUILD-INFO.txt')
