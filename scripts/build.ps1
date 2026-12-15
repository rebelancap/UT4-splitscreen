# Build the UT4-splitscreen plugin DLL (header-free, plain MSVC; VS2019 v142 x64 pinned).
# Output: build\UT4-splitscreen\ (ready-to-install plugin folder) + build\obj\ (intermediates).
# Public name UT4-splitscreen (plugin folder, .uplugin, module/DLL name); the sources keep the internal UTSplit names.
# -Version a.b.c[.d][-label] overrides VERSION for a branch build (e.g. 0.0.0.3-overlay).
param([switch]$Debug, [string]$Version)
$ErrorActionPreference = 'Stop'
$Repo = Split-Path -Parent $PSScriptRoot
if (-not $Version) { $Version = (Get-Content (Join-Path $Repo 'VERSION') -Raw).Trim() }
# a.b.c = a GitHub release, a.b.c.d = a dev build (program-wide versioning rules); the resource gets 4 parts either way
if ($Version -notmatch '^(\d+\.\d+\.\d+(?:\.\d+)?)(-[A-Za-z0-9]+)?$') { throw "VERSION must be a.b.c[.d][-label], got '$Version'" }
$Comma = $Matches[1] -replace '\.', ','
if (($Comma -split ',').Count -eq 3) { $Comma = "$Comma,0" }

$Vcvars = 'C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path $Vcvars)) { throw "VS2019 vcvars64.bat not found: $Vcvars" }

$Build = Join-Path $Repo 'build'
$Obj = Join-Path $Build 'obj'
$Gen = Join-Path $Build 'gen'
$Plugin = 'UT4-splitscreen'   # plugin folder + descriptor name
$Module = 'UT4-splitscreen'   # uplugin Modules[].Name -> UE4-<Module>-Win64-Shipping.dll
$Out = Join-Path $Build $Plugin
$DllName = "UE4-$Module-Win64-Shipping.dll"
$Bin = Join-Path $Out 'Binaries\Win64'
foreach ($d in @($Obj, $Gen, $Bin)) { New-Item -ItemType Directory -Force $d | Out-Null }

# version.h (single source of truth = VERSION)
@"
#pragma once
#define UTSPLIT_VERSION_A "$Version"
#define UTSPLIT_VERSION_W L"$Version"
#define UTSPLIT_VER_COMMA $Comma
#define UTSPLIT_DLL_NAME_A "$DllName"
"@ | Set-Content -Encoding ascii (Join-Path $Gen 'version.h')

$Src = Join-Path $Repo 'src\UTSplit'
$Fh = Join-Path $Repo 'src\third_party\funchook-1.1.1'
$FhSrc = @('src\funchook.c', 'src\funchook_x86.c', 'src\funchook_windows.c', 'src\disasm_distorm.c') | ForEach-Object { "`"$Fh\$_`"" }
$DsSrc = @('decoder', 'distorm', 'instructions', 'insts', 'mnemonics', 'operands', 'prefix', 'textdefs') | ForEach-Object { "`"$Fh\distorm\src\$_.c`"" }
$Opt = if ($Debug) { '/Od /Zi' } else { '/O2 /Zi' }
$Dll = Join-Path $Bin $DllName

$Cmd = @"
@echo off
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
call "$Vcvars" -vcvars_ver=14.29 >nul || exit /b 1
cd /d "$Obj" || exit /b 1
cl /nologo /c $Opt /MT /W3 /wd4819 /wd4996 /D_CRT_SECURE_NO_WARNINGS /DWIN32 /D_WINDOWS /I"$Fh\include" /I"$Fh\src" /I"$Fh\distorm\include" $($FhSrc -join ' ') $($DsSrc -join ' ') || exit /b 1
cl /nologo /c $Opt /MT /W4 /EHsc /std:c++17 /DUNICODE /D_UNICODE /I"$Gen" /I"$Fh\include" "$Src\UTSplit.cpp" "$Src\input.cpp" "$Src\players.cpp" "$Src\overlay.cpp" "$Src\profiles.cpp" "$Src\matchopts.cpp" "$Src\settings.cpp" "$Src\controls.cpp" "$Src\aim.cpp" "$Src\net.cpp" "$Src\cursor.cpp" || exit /b 1
rc /nologo /I"$Gen" /fo UTSplit.res "$Src\UTSplit.rc" || exit /b 1
link /nologo /DLL /DEBUG /OPT:REF /OPT:ICF /OUT:"$Dll" /IMPLIB:"$Obj\UTSplit.lib" /PDB:"$Obj\UE4-$Module-Win64-Shipping.pdb" *.obj UTSplit.res kernel32.lib user32.lib shell32.lib ole32.lib psapi.lib || exit /b 1
"@
$Bat = Join-Path $Obj 'build-cmd.bat'
$Cmd | Set-Content -Encoding ascii $Bat
& cmd.exe /c "`"$Bat`""
if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }

# Plugin descriptor + BUILD-INFO
Get-ChildItem $Out -Filter *.uplugin | Where-Object { $_.Name -ne "$Plugin.uplugin" } | Remove-Item -Force
Get-ChildItem $Bin -Filter *.dll | Where-Object { $_.Name -ne $DllName } | Remove-Item -Force
(Get-Content (Join-Path $Src 'UTSplit.uplugin.in') -Raw).Replace('@VERSION@', $Version).Replace('@MODULE@', $Module) |
    Set-Content -Encoding ascii (Join-Path $Out "$Plugin.uplugin")
$Hash = (Get-FileHash -Algorithm SHA256 $Dll).Hash.ToLower()
$Commit = (& git -C $Repo rev-parse --short HEAD 2>$null)
@"
UT4-splitscreen $Version
built $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss') from commit $Commit (MSVC 14.29 x64)
$DllName sha256 $Hash
"@ | Set-Content -Encoding ascii (Join-Path $Out 'BUILD-INFO.txt')
Write-Host "OK: $Dll ($Version) sha256 $Hash"
