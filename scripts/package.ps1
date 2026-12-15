<#
.SYNOPSIS
  Release-candidate files for the version in VERSION, in build\:
    UT4-splitscreen-<version>-setup.exe            one-file installer (src\Setup, plugin files embedded)
    UT4-splitscreen-<version>-windows-x86_64.zip   UT4-splitscreen\ plugin folder (manual drop-in) + README.txt
    UT4-splitscreen-<version>-SHA256.txt           SHA-256 of both

.DESCRIPTION
  Runs scripts\build.ps1 first if build\UT4-splitscreen is missing or its BUILD-INFO.txt is not VERSION.
  The release number and its GitHub release are Austin's call; this only builds the candidate.

.PARAMETER Rebuild
  Always run scripts\build.ps1 first.
#>
param([switch]$Rebuild)
$ErrorActionPreference = 'Stop'
$Repo = Split-Path -Parent $PSScriptRoot
$Build = Join-Path $Repo 'build'
$PName = 'UT4-splitscreen'   # public name (0.0.0.21; was UTSplit)
$Plugin = Join-Path $Build $PName
$Version = (Get-Content (Join-Path $Repo 'VERSION') -Raw).Trim()
if ($Version -notmatch '^(\d+\.\d+\.\d+(\.\d+)?)$') { throw "VERSION must be a.b.c[.d] for a package, got '$Version'" }

function Get-BuiltVersion {
    $info = Join-Path $Plugin 'BUILD-INFO.txt'
    $hdr = Join-Path $Build 'gen\version.h'
    if (-not (Test-Path $info) -or -not (Test-Path $hdr)) { return $null }
    if ((Get-Content $hdr -Raw) -notmatch "UTSPLIT_VERSION_A `"$([regex]::Escape($Version))`"") { return $null }
    $first = (Get-Content $info -TotalCount 1).Trim()
    if ($first -match '^UT4-splitscreen (\S+)$') { return $Matches[1] } else { return $null }
}
if ($Rebuild -or (Get-BuiltVersion) -ne $Version) {
    & (Join-Path $PSScriptRoot 'build.ps1')
    if ((Get-BuiltVersion) -ne $Version) { throw "build\$PName is not $Version after build.ps1" }
}

$Files = [ordered]@{   # resource id -> plugin-relative path (must match kFiles in src\Setup\Setup.cpp)
    '201' = "$PName.uplugin"
    '202' = 'BUILD-INFO.txt'
    '203' = "Binaries\Win64\UE4-$PName-Win64-Shipping.dll"
}
foreach ($rel in $Files.Values) { if (-not (Test-Path (Join-Path $Plugin $rel))) { throw "build\$PName\$rel missing" } }
$DllVer = (Get-Item (Join-Path $Plugin $Files['203'])).VersionInfo.ProductVersion
if ($DllVer -ne $Version) { throw "DLL version resource says '$DllVer', VERSION says $Version" }

# --- setup exe: generated resource script embeds build\UT4-splitscreen\* ---
$Gen = Join-Path $Build 'gen'
$SObj = Join-Path $Build 'obj\setup'
New-Item -ItemType Directory -Force $SObj | Out-Null
$Rc = @('#include <winres.h>', '#include "version.h"', '')
foreach ($id in $Files.Keys) {
    $p = (Join-Path $Plugin $Files[$id]) -replace '\\', '\\'
    $Rc += "$id RCDATA `"$p`""
}
$Rc += @'

VS_VERSION_INFO VERSIONINFO
 FILEVERSION UTSPLIT_VER_COMMA
 PRODUCTVERSION UTSPLIT_VER_COMMA
 FILEOS 0x40004L
 FILETYPE 0x1L
BEGIN
    BLOCK "StringFileInfo"
    BEGIN
        BLOCK "040904b0"
        BEGIN
            VALUE "CompanyName", "UT4-splitscreen"
            VALUE "FileDescription", "UT4-splitscreen setup - installs local splitscreen for Unreal Tournament 4"
            VALUE "FileVersion", UTSPLIT_VERSION_A
            VALUE "ProductName", "UT4-splitscreen"
            VALUE "ProductVersion", UTSPLIT_VERSION_A
            VALUE "InternalName", "UT4-splitscreen-setup"
            VALUE "OriginalFilename", "UT4-splitscreen-setup.exe"
        END
    END
    BLOCK "VarFileInfo"
    BEGIN
        VALUE "Translation", 0x409, 1200
    END
END
'@
$Rc -join "`r`n" | Set-Content -Encoding ascii (Join-Path $SObj 'setup.rc')

$Vcvars = 'C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path $Vcvars)) { throw "VS2019 vcvars64.bat not found: $Vcvars" }
$SetupSrc = Join-Path $Repo 'src\Setup\Setup.cpp'
$SetupExe = Join-Path $SObj "$PName-setup.exe"
$Cmd = @"
@echo off
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
call "$Vcvars" -vcvars_ver=14.29 >nul || exit /b 1
cd /d "$SObj" || exit /b 1
cl /nologo /c /O1 /MT /W4 /EHsc /std:c++17 /DUNICODE /D_UNICODE /I"$Gen" "$SetupSrc" || exit /b 1
rc /nologo /I"$Gen" /fo setup.res setup.rc || exit /b 1
link /nologo /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF /OUT:"$SetupExe" Setup.obj setup.res kernel32.lib user32.lib shell32.lib ole32.lib comctl32.lib advapi32.lib bcrypt.lib /MANIFEST:EMBED /MANIFESTUAC:"level='asInvoker' uiAccess='false'" /MANIFESTDEPENDENCY:"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'" || exit /b 1
"@
$Bat = Join-Path $SObj 'build-setup.bat'
$Cmd | Set-Content -Encoding ascii $Bat
& cmd.exe /c "`"$Bat`""
if ($LASTEXITCODE -ne 0) { throw "setup build failed ($LASTEXITCODE)" }

# --- outputs ---
$Name = "$PName-$Version"
$OutExe = Join-Path $Build "$Name-setup.exe"
$OutZip = Join-Path $Build "$Name-windows-x86_64.zip"
$OutSha = Join-Path $Build "$Name-SHA256.txt"
Copy-Item -Force $SetupExe $OutExe

$Readme = (Get-Content (Join-Path $PSScriptRoot 'release\README.txt') -Raw).Replace('@VERSION@', $Version) -replace "`r?`n", "`r`n"
if (Test-Path $OutZip) { Remove-Item -Force $OutZip }
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$Zip = [IO.Compression.ZipFile]::Open($OutZip, 'Create')
try {
    foreach ($rel in $Files.Values) {   # forward-slash entry names, UT4-splitscreen\ at the top
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($Zip, (Join-Path $Plugin $rel), ("$PName/" + ($rel -replace '\\', '/')))
    }
    $w = New-Object IO.StreamWriter(($Zip.CreateEntry('README.txt')).Open(), (New-Object Text.ASCIIEncoding))
    $w.Write($Readme); $w.Dispose()
} finally { $Zip.Dispose() }

$Lines = foreach ($f in @($OutExe, $OutZip)) { "$((Get-FileHash -Algorithm SHA256 $f).Hash.ToLower())  $(Split-Path -Leaf $f)" }
$Lines -join "`r`n" | Set-Content -Encoding ascii $OutSha

Write-Host "packaged $PName $Version"
foreach ($f in @($OutExe, $OutZip, $OutSha)) { Write-Host ("  {0,10:N0}  {1}" -f (Get-Item $f).Length, $f) }
Get-Content $OutSha | ForEach-Object { Write-Host "  $_" }
$z = [IO.Compression.ZipFile]::OpenRead($OutZip)
try { $z.Entries | ForEach-Object { Write-Host ("    zip {0,10:N0}  {1}" -f $_.Length, $_.FullName) } } finally { $z.Dispose() }
