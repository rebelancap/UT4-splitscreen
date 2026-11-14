# One-shot windowed launch of work\m4\input\<Run>\run.cmd into the desktop session (schtasks /it), then wait for the
# game to exit (or -MaxMin minutes, then kill the instance we started), copy the logs + new screenshots into <Run>\ and
# delete the task. Usage: launch.ps1 -Run run1 [-MaxMin 8]
param([Parameter(Mandatory)][string]$Run, [int]$MaxMin = 8)
$ErrorActionPreference = 'Stop'
$Here = $PSScriptRoot
$Dir = Join-Path $Here $Run
$Cmd = Join-Path $Dir 'run.cmd'
$Saved = Join-Path $env:USERPROFILE 'Documents\UnrealTournament\Saved'
$Shots = Join-Path $Saved 'Screenshots\WindowsNoEditor'
if (Get-Process UE4-Win64-Shipping -ErrorAction SilentlyContinue) { throw 'UE4-Win64-Shipping.exe is already running (not ours): wait' }
# 2026-11-13: another agent's branch build can be installed in the same Plugins dir: refuse to test anything but ours
$Info = 'C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\UnrealTournament\Plugins\UTSplit\BUILD-INFO.txt'
$Want = (Get-Content (Join-Path $Here '..\..\..\VERSION') -Raw).Trim()
$Have = (Get-Content $Info -TotalCount 1).Trim()
if ($Have -ne "UTSplit $Want") { throw "installed plugin is '$Have', not UTSplit ${Want}: reinstall first" }
$Before = @{}
if (Test-Path $Shots) { Get-ChildItem $Shots -Filter *.png | ForEach-Object { $Before[$_.Name] = 1 } }
$Start = Get-Date
schtasks /create /tn utsplit-m4in /tr "cmd /c `"$Cmd`"" /sc once /st 23:59 /it /f | Out-Null
schtasks /run /tn utsplit-m4in | Out-Null
Start-Sleep 8
$P = Get-Process UE4-Win64-Shipping -ErrorAction SilentlyContinue | Where-Object { $_.StartTime -ge $Start.AddSeconds(-2) } | Select-Object -First 1
if (-not $P) { schtasks /delete /tn utsplit-m4in /f | Out-Null; throw 'game did not start' }
"started pid $($P.Id) at $($P.StartTime)"
$Deadline = $Start.AddMinutes($MaxMin)
while (-not $P.HasExited -and (Get-Date) -lt $Deadline) { Start-Sleep 5; $P.Refresh() }
if (-not $P.HasExited) { Stop-Process -Id $P.Id -Force; "killed pid $($P.Id) after $MaxMin min" } else { "exited by itself" }
Start-Sleep 2
schtasks /delete /tn utsplit-m4in /f | Out-Null
Copy-Item (Join-Path $Saved 'Logs\UTSplit.log') $Dir -Force
Copy-Item (Join-Path $Saved 'Logs\UnrealTournament.log') $Dir -Force
$N = 0
if (Test-Path $Shots) {
  Get-ChildItem $Shots -Filter *.png | Where-Object { -not $Before.ContainsKey($_.Name) } | Sort-Object LastWriteTime | ForEach-Object {
    $N++; Move-Item $_.FullName (Join-Path $Dir ('shot{0:D2}.png' -f $N)) -Force }
}
"copied logs and $N screenshot(s) to $Dir"
