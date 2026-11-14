#!/bin/sh
# Usage: sh runone.sh runA  -- launch (launch.ps1), stop after all commands ran or 235 s, collect logs + screenshots.
R=$1; H=$(cd "$(dirname "$0")" && pwd); L="$USERPROFILE/Documents/UnrealTournament/Saved"
touch "$H/$R/.start"; rm -f "$L/Logs/UTSplit.log"
powershell -NoProfile -ExecutionPolicy Bypass -File "$(cygpath -w "$H/launch.ps1")" -Run "$R" || exit 1
T0=$(date +%s)
NC=$(grep -o '"-utsplit_cmds=[^"]*"' "$H/$R/run.cmd" | tr -cd , | wc -c); NC=$((NC+1))
while :; do
  sleep 5
  N=$(( $(date +%s) - T0 ))
  tasklist //FI "IMAGENAME eq UE4-Win64-Shipping.exe" | grep -q UE4 || { echo "UT exited by itself at ${N}s"; break; }
  [ "$(grep -ac 'cmd: ".*" -> ' "$L/Logs/UTSplit.log" 2>/dev/null)" -ge "$NC" ] && { sleep 6; echo "all $NC commands done at ${N}s"; break; }
  [ $N -ge 235 ] && { echo "time limit at ${N}s"; break; }
done
taskkill //IM UE4-Win64-Shipping.exe //F >/dev/null 2>&1; taskkill //IM CrashReportClient.exe //F >/dev/null 2>&1
sleep 2
cp "$L/Logs/UTSplit.log" "$L/Logs/UnrealTournament.log" "$H/$R/"
i=0; for f in $(ls -tr "$L/Screenshots/WindowsNoEditor/"*.png); do [ "$f" -nt "$H/$R/.start" ] && { i=$((i+1)); mv "$f" "$H/$R/shot$(printf %02d $i).png"; }; done
echo "$i shots"; grep -a "Fatal\|Unhandled" "$H/$R/UnrealTournament.log" | head -3
