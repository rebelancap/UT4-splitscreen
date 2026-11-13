# Build the UTSplit plugin DLL (header-free, plain MSVC; VS2019 v142 x64 pinned).
# Output: build\UTSplit\ (ready-to-install plugin folder) + build\obj\ (intermediates).
# -Version a.b.c.d[-label] overrides VERSION for a branch build (e.g. 0.0.0.3-overlay).
param([switch]$Debug, [string]$Version)
$ErrorActionPreference = 'Stop'
$Repo = Split-Path -Parent $PSScriptRoot
if (-not $Version) { $Version = (Get-Content (Join-Path $Repo 'VERSION') -Raw).Trim() }
if ($Version -notmatch '^(\d+\.\d+\.\d+\.\d+)(-[A-Za-z0-9]+)?$') { throw "VERSION must be a.b.c.d[-label], got '$Version'" }
$Comma = $Matches[1] -replace '\.', ','

$Vcvars = 'C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path $Vcvars)) { throw "VS2019 vcvars64.bat not found: $Vcvars" }

$Build = Join-Path $Repo 'build'
$Obj = Join-Path $Build 'obj'
$Gen = Join-Path $Build 'gen'
$Out = Join-Path $Build 'UTSplit'
$Bin = Join-Path $Out 'Binaries\Win64'
foreach ($d in @($Obj, $Gen, $Bin)) { New-Item -ItemType Directory -Force $d | Out-Null }

# version.h (single source of truth = VERSION)
@"
#pragma once
#define UTSPLIT_VERSION_A "$Version"
#define UTSPLIT_VERSION_W L"$Version"
#define UTSPLIT_VER_COMMA $Comma
"@ | Set-Content -Encoding ascii (Join-Path $Gen 'version.h')

$Src = Join-Path $Repo 'src\UTSplit'
$Fh = Join-Path $Repo 'src\third_party\funchook-1.1.1'
$FhSrc = @('src\funchook.c', 'src\funchook_x86.c', 'src\funchook_windows.c', 'src\disasm_distorm.c') | ForEach-Object { "`"$Fh\$_`"" }
$DsSrc = @('decoder', 'distorm', 'instructions', 'insts', 'mnemonics', 'operands', 'prefix', 'textdefs') | ForEach-Object { "`"$Fh\distorm\src\$_.c`"" }
$Opt = if ($Debug) { '/Od /Zi' } else { '/O2 /Zi' }
$Dll = Join-Path $Bin 'UE4-UTSplit-Win64-Shipping.dll'

$Cmd = @"
@echo off
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
call "$Vcvars" -vcvars_ver=14.29 >nul || exit /b 1
cd /d "$Obj" || exit /b 1
cl /nologo /c $Opt /MT /W3 /wd4819 /wd4996 /D_CRT_SECURE_NO_WARNINGS /DWIN32 /D_WINDOWS /I"$Fh\include" /I"$Fh\src" /I"$Fh\distorm\include" $($FhSrc -join ' ') $($DsSrc -join ' ') || exit /b 1
cl /nologo /c $Opt /MT /W4 /EHsc /std:c++17 /DUNICODE /D_UNICODE /I"$Gen" /I"$Fh\include" "$Src\UTSplit.cpp" "$Src\input.cpp" "$Src\players.cpp" "$Src\overlay.cpp" "$Src\profiles.cpp" "$Src\matchopts.cpp" "$Src\settings.cpp" "$Src\controls.cpp" "$Src\aim.cpp" "$Src\net.cpp" "$Src\cursor.cpp" || exit /b 1
rc /nologo /I"$Gen" /fo UTSplit.res "$Src\UTSplit.rc" || exit /b 1
link /nologo /DLL /DEBUG /OPT:REF /OPT:ICF /OUT:"$Dll" /IMPLIB:"$Obj\UTSplit.lib" /PDB:"$Obj\UE4-UTSplit-Win64-Shipping.pdb" *.obj UTSplit.res kernel32.lib user32.lib shell32.lib ole32.lib psapi.lib || exit /b 1
"@
$Bat = Join-Path $Obj 'build-cmd.bat'
$Cmd | Set-Content -Encoding ascii $Bat
& cmd.exe /c "`"$Bat`""
if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }

# Plugin descriptor + BUILD-INFO
(Get-Content (Join-Path $Src 'UTSplit.uplugin.in') -Raw).Replace('@VERSION@', $Version) |
    Set-Content -Encoding ascii (Join-Path $Out 'UTSplit.uplugin')
$Hash = (Get-FileHash -Algorithm SHA256 $Dll).Hash.ToLower()
$Commit = (& git -C $Repo rev-parse --short HEAD 2>$null)
@"
UTSplit $Version
built $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss') from commit $Commit (MSVC 14.29 x64)
UE4-UTSplit-Win64-Shipping.dll sha256 $Hash
"@ | Set-Content -Encoding ascii (Join-Path $Out 'BUILD-INFO.txt')
Write-Host "OK: $Dll ($Version) sha256 $Hash"
