# M3 LAN test launcher: install this worktree's build, start the headless listen server (session 0), wait until it
# listens, then start the windowed client in the desktop session (one-shot schtasks /it). Usage: launch.ps1 -Run run2
param([string]$Run = 'run2')
$ErrorActionPreference = 'Stop'
$Here = $PSScriptRoot
$Dir = 'C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\Engine\Binaries\Win64'
$Logs = Join-Path $env:USERPROFILE 'Documents\UnrealTournament\Saved\Logs'
if (Get-Process UE4-Win64-Shipping -ErrorAction SilentlyContinue) { throw 'UT4 is running (not ours?): wait' }
& (Join-Path $Here '..\..\..\scripts\install.ps1') | Select-Object -First 2
Remove-Item -ErrorAction SilentlyContinue (Join-Path $Logs 'UTSplit-server.log'), (Join-Path $Logs 'UTSplit-client.log')
$Line = (Get-Content (Join-Path $Here "$Run\server.cmd"))[1]
$Srv = Start-Process -FilePath "$Dir\UE4-Win64-Shipping.exe" -WorkingDirectory $Dir -ArgumentList $Line.Substring(23) -PassThru
"server pid $($Srv.Id)"
$Log = Join-Path $Logs 'UTSplit-server.log'
for ($i = 0; $i -lt 120; $i++) {
    Start-Sleep 1
    if ($Srv.HasExited) { throw "server exited ($($Srv.ExitCode))" }
    if ((Test-Path $Log) -and (Select-String -Path $Log -Pattern 'players: match up' -Quiet)) { break }
    if (Get-NetUDPEndpoint -LocalPort 7779 -ErrorAction SilentlyContinue) { Start-Sleep 5; break }   # dedicated: listening
}
"server match up after $i s"
$Cmd = Join-Path $Here "$Run\client.cmd"
schtasks /create /tn utsplit-lan /tr "cmd /c `"$Cmd`"" /sc once /st 23:59 /it /f | Out-Null
schtasks /run /tn utsplit-lan | Out-Null
Start-Sleep 4
schtasks /delete /tn utsplit-lan /f | Out-Null
Get-CimInstance Win32_Process -Filter "name='UE4-Win64-Shipping.exe'" | Select-Object ProcessId, SessionId, CreationDate
