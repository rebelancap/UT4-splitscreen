# One windowed run of this worktree's build (0.0.0.10-mo): refuse if any UT4 instance runs, install, start run<N>\run.cmd
# in the desktop session (one-shot schtasks /it, task deleted at once). Usage: launch.ps1 -Run run1
param([string]$Run = 'run1')
$ErrorActionPreference = 'Stop'
$Here = $PSScriptRoot
$Wt = (Resolve-Path (Join-Path $Here '..\..\..')).Path
if (Get-Process -Name 'UE4-Win64-Shipping' -ErrorAction SilentlyContinue) { throw 'UT4 is running (not ours?): wait' }
& (Join-Path $Wt 'scripts\install.ps1') | Out-Host
$Info = 'C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\UnrealTournament\Plugins\UTSplit\BUILD-INFO.txt'
if (-not ((Get-Content $Info -Raw) -match '0\.0\.0\.10-mo')) { throw 'installed build is not 0.0.0.10-mo' }
$Cmd = Join-Path $Here "$Run\run.cmd"
$Logs = "$env:USERPROFILE\Documents\UnrealTournament\Saved\Logs"
Get-Date -Format 'yyyy-MM-dd HH:mm:ss' | Set-Content (Join-Path $Here "$Run\started.txt")
schtasks /create /tn utsplit-m4mo /tr "cmd /c `"$Cmd`"" /sc once /st 23:59 /it /f | Out-Null
schtasks /run /tn utsplit-m4mo | Out-Null
Start-Sleep 4
schtasks /delete /tn utsplit-m4mo /f | Out-Null
Get-CimInstance Win32_Process -Filter "name='UE4-Win64-Shipping.exe'" | Select-Object ProcessId, SessionId, CreationDate | Format-Table | Out-Host
