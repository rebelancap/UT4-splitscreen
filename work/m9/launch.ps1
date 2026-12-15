# One-shot windowed launch of work\m8\<Run>\run.cmd into the desktop session (schtasks /it), then wait for the
# game to exit (or -MaxMin minutes, then kill the instance we started), copy the logs + new screenshots into <Run>\ and
# delete the task. Stops 8 s after the last scripted command logged "cmd: ... -> " (count = -utsplit_cmds entries).
# Usage: launch.ps1 -Run run1 [-MaxMin 4]  (0.0.0.12: work\m5; counts -utsplit_cmds + -utsplit_menucmds)
# m9 (0.0.0.21): plugin renamed UT4-splitscreen: Plugins\UT4-splitscreen\BUILD-INFO.txt, Saved\Logs\UT4-splitscreen.log, task utsplit-m9.
param([Parameter(Mandatory)][string]$Run, [int]$MaxMin = 4, [switch]$AllowOtherGame)   # -AllowOtherGame: Austin OK'd a muted, off-screen run beside his game
$ErrorActionPreference = 'Stop'
$Here = $PSScriptRoot
$Dir = Join-Path $Here $Run
$Cmd = Join-Path $Dir 'run.cmd'
$Saved = Join-Path $env:USERPROFILE 'Documents\UnrealTournament\Saved'
$Shots = Join-Path $Saved 'Screenshots\WindowsNoEditor'
if (Get-Process UE4-Win64-Shipping -ErrorAction SilentlyContinue) { throw 'UE4-Win64-Shipping.exe is already running (not ours): wait' }
# 2026-12-14 (m8 run1 ran beside Austin's DOOM Eternal and read his pad): refuse while any other game runs (Steam library
# exes, known games). UE reads XInput even in the background, so a parallel run also sees the player's real pads.
$Games = Get-Process -ErrorAction SilentlyContinue | Where-Object {
  ($_.Path -and $_.Path -match '\\steamapps\\common\\') -or ($_.Name -match '^(DOOMEternal|h1_|iw\d|t6|quake3e|aqtion|q2pro|NucleusCoop.*game)') }
if ($Games -and -not $AllowOtherGame) { throw ('another game is running (not ours): ' + (($Games | ForEach-Object { $_.Name }) -join ', ') + ': wait') }
# 2026-11-13: another agent's branch build can be installed in the same Plugins dir: refuse to test anything but ours
$Info = 'C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\UnrealTournament\Plugins\UT4-splitscreen\BUILD-INFO.txt'
$Want = (Get-Content (Join-Path $Here '..\..\VERSION') -Raw).Trim()
$Have = (Get-Content $Info -TotalCount 1).Trim()
if ($Have -ne "UT4-splitscreen $Want") { throw "installed plugin is '$Have', not UT4-splitscreen ${Want}: reinstall first" }
if (Test-Path ($Info -replace 'UT4-splitscreen\\BUILD-INFO.txt$', 'UTSplit')) { throw 'an old Plugins\UTSplit is installed too (hooks would load twice): run scripts\install.ps1' }
$Log = Join-Path $Saved "Logs/UT4-splitscreen.log"
Remove-Item $Log -ErrorAction SilentlyContinue   # fresh log: the done-counter reads it
$Before = @{}
if (Test-Path $Shots) { Get-ChildItem $Shots -Filter *.png | ForEach-Object { $Before[$_.Name] = 1 } }
$Start = Get-Date
# 2026-12-03: the trigger is far in the future: "/st 23:59" made the task fire a SECOND game instance when a run spanned 23:59 (run5)
schtasks /create /tn utsplit-m9 /tr "cmd /c `"$Cmd`"" /sc once /sd 01/01/2099 /st 00:00 /it /f | Out-Null
schtasks /run /tn utsplit-m9 | Out-Null
Start-Sleep 8
$P = Get-Process UE4-Win64-Shipping -ErrorAction SilentlyContinue | Where-Object { $_.StartTime -ge $Start.AddSeconds(-2) } | Select-Object -First 1
if (-not $P) { schtasks /delete /tn utsplit-m9 /f | Out-Null; throw 'game did not start' }
"started pid $($P.Id) at $($P.StartTime)"
$Deadline = $Start.AddMinutes($MaxMin)
$Raw = Get-Content $Cmd -Raw; $NC = 0; foreach ($k in @('cmds', 'menucmds')) { $m = [regex]::Match($Raw, ('"-utsplit_' + $k + '=([^"]*)"')); if ($m.Success) { $NC += ($m.Groups[1].Value -split ',').Count } }; "commands: $NC"
$Log = Join-Path $Saved 'Logs\UT4-splitscreen.log'
while (-not $P.HasExited -and (Get-Date) -lt $Deadline) {
  Start-Sleep 5; $P.Refresh()
  $Done = @(Select-String -Path $Log -Pattern 'cmd: ".*" -> ' -ErrorAction SilentlyContinue).Count
  if ($Done -ge $NC) { "all $NC commands done"; Start-Sleep 8; break }
}
$P.Refresh()
if (-not $P.HasExited) { Stop-Process -Id $P.Id -Force; "stopped pid $($P.Id) (ours) at $([int]((Get-Date) - $Start).TotalSeconds) s" } else { "exited by itself" }
Get-Process CrashReportClient -ErrorAction SilentlyContinue | Where-Object { $_.StartTime -ge $Start } | Stop-Process -Force
Start-Sleep 2
schtasks /delete /tn utsplit-m9 /f | Out-Null
Copy-Item (Join-Path $Saved 'Logs\UT4-splitscreen.log') $Dir -Force
Copy-Item (Join-Path $Saved 'Logs\UnrealTournament.log') $Dir -Force
$N = 0
if (Test-Path $Shots) {
  Get-ChildItem $Shots -Filter *.png | Where-Object { -not $Before.ContainsKey($_.Name) } | Sort-Object LastWriteTime | ForEach-Object {
    $N++; Move-Item $_.FullName (Join-Path $Dir ('shot{0:D2}.png' -f $N)) -Force }
}
"copied logs and $N screenshot(s) to $Dir"
