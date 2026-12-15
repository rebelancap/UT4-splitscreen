# Install / uninstall the UT4-splitscreen plugin folder into the UT4 game's Plugins dir.
# Adds files only: <Game>\UnrealTournament\Plugins\UT4-splitscreen\ (no original game file is touched).
# 0.0.0.21: the plugin was called UTSplit before; an old Plugins\UTSplit\ (ours) is removed on install, and -Uninstall
# removes both. (Two copies would load the hooks twice.)
param(
    [switch]$Uninstall,
    [string]$GameDir = 'C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament'
)
$ErrorActionPreference = 'Stop'
$Repo = Split-Path -Parent $PSScriptRoot
$Plugins = Join-Path $GameDir 'UnrealTournament\Plugins'
if (-not (Test-Path $Plugins)) { throw "Plugins dir not found: $Plugins" }
$Name = 'UT4-splitscreen'
$Dest = Join-Path $Plugins $Name
$Old = Join-Path $Plugins 'UTSplit'   # pre-0.0.0.21 name

function Remove-Old {
    if (Test-Path $Old) {
        Remove-Item -Recurse -Force $Old
        Write-Host "Removed the old plugin folder $Old (renamed to $Name)"
    }
}

if ($Uninstall) {
    if (Get-Process -Name 'UE4-Win64-Shipping' -ErrorAction SilentlyContinue) { throw 'UT4 is running; close it first.' }
    if (Test-Path $Dest) {
        Remove-Item -Recurse -Force $Dest
        Write-Host "Removed $Dest"
    } else {
        Write-Host "Not installed ($Dest absent)"
    }
    Remove-Old
    exit 0
}

$Src = Join-Path $Repo "build\$Name"
$Dll = Join-Path $Src "Binaries\Win64\UE4-$Name-Win64-Shipping.dll"
if (-not (Test-Path $Dll)) { throw "Build first (scripts\build.ps1): $Dll missing" }
if (Get-Process -Name 'UE4-Win64-Shipping' -ErrorAction SilentlyContinue) { throw 'UT4 is running; close it first.' }

Remove-Old
if (Test-Path $Dest) { Remove-Item -Recurse -Force $Dest }   # no stale files from an older layout
New-Item -ItemType Directory -Force (Join-Path $Dest 'Binaries\Win64') | Out-Null
Copy-Item -Force (Join-Path $Src "$Name.uplugin") $Dest
Copy-Item -Force (Join-Path $Src 'BUILD-INFO.txt') $Dest
Copy-Item -Force $Dll (Join-Path $Dest 'Binaries\Win64')
Write-Host "Installed to $Dest"
Get-Content (Join-Path $Dest 'BUILD-INFO.txt')
