# Usage: python mkrun.py <run dir> [host] [ded|listen] -> <run>/server.cmd + <run>/client.cmd (M3 LAN, 0.0.0.8-lan).
# server, ded (default): dedicated instance (-server, session 0): no local player and no HUD, map from the command line,
#         TimeLimit=3 so the match ends and UT travels to the next map with the client connected.
# server, listen: headless listen server (-nullrhi). NOTE runs 1-2: a -nullrhi UT match with a local HUD dies ~20 s in
#         ("Assertion failed: RenderTarget", Canvas.cpp:260: the Link/Shock weapon screen and minimap CanvasRenderTarget2D
#         need an RHI), so the headless host joins as a spectator (?SpectatorOnly=1) and its HUD is hidden.
# client = windowed (schtasks /it), -utsplit_p1=pad: pad 0 = P1, pads 1/2 = P2/P3 via synthetic utsplit.hold.
import os, sys
run = sys.argv[1] if len(sys.argv) > 1 else "run1"
host = sys.argv[2] if len(sys.argv) > 2 else "10.0.1.174"
mode = sys.argv[3] if len(sys.argv) > 3 else "ded"
exe_dir = r"C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\Engine\Binaries\Win64"
base = "UE4-Win64-Shipping.exe UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal -log "
def tap(key, pad=1, n=1): return ["utsplit.hold %d 100 %s" % (pad, key)] * n

S = ["utsplit.net", "utsplit.players"] + ["utsplit.net"] * 26 + ["utsplit.mo travel"] + ["utsplit.net", "utsplit.players"] * 40
C = []
C += ["utsplit.net", "utsplit.players"]
C += ["utsplit.hold 1 800 A"] + tap("A") + ["utsplit.players", "utsplit.net"]               # P2 joins (Guest) by split-join
C += ["utsplit.net", "utsplit.shot"]                                                       # 01 two views
C += tap("Start", 0) + tap("DPad_Down", 0, 2) + ["utsplit.shot"] + tap("Start", 0)        # 02 P1 menu: Match options greyed
C += ["utsplit.hold 2 800 A"] + tap("A", 2) + ["utsplit.players", "utsplit.net"]         # P3 joins
C += ["utsplit.net", "utsplit.shot"]                                                       # 03 three views
C += tap("Start") + tap("DPad_Down", n=3) + tap("A") + ["utsplit.net"]                    # P2 Suicide (RPC)
C += ["utsplit.net"] * 24                                                                   # the server travels meanwhile; held after
C += ["utsplit.players", "utsplit.net", "utsplit.shot"]                                    # 04 after the server's travel
C += tap("Start") + tap("DPad_Down", n=4) + tap("A") + tap("DPad_Down") + tap("A")       # P2 Leave game (confirm)
C += ["utsplit.players", "utsplit.net", "utsplit.shot"]                                    # 05 P2 gone, P1 + P3 stay
C += ["utsplit.hold 1 800 A"] + tap("A") + ["utsplit.players", "utsplit.net"]             # P2 rejoins
C += ["utsplit.net", "utsplit.shot"]                                                       # 06 P2 back
C += ["utsplit.players", "utsplit.net"] * 20                                               # ~3-4 min idle with dumps
for c in S + C: assert ',' not in c and len(c) < 160
assert len(C) <= 192 and len(S) <= 192
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), run)
os.makedirs(out, exist_ok=True)
NL = "\r\n"
if mode == "ded":
    srv = ("cd /d " + exe_dir + NL + "UE4-Win64-Shipping.exe UnrealTournament DM-Chill?Game=DM?BotFill=5?TimeLimit=3?ForceRespawn=1 "
           "-server -log -unattended -port=7779 -utsplit=1 -utsplit_logname=UTSplit-server.log" + NL)
else:
    srv = ("cd /d " + exe_dir + NL + base + "-nullrhi -unattended -port=7779 -utsplit=1 -utsplit_join=0 -utsplit_start=1 "
           "-utsplit_logname=UTSplit-server.log "
           '"-utsplit_map=DM-Chill?listen?SpectatorOnly=1?Game=DM?BotFill=4?TimeLimit=0?ForceRespawn=1?Mutator=WeaponArena?ArenaWeaponPath=/Game/RestrictedAssets/Weapons/RocketLauncher/BP_RocketLauncher.BP_RocketLauncher_C" '
           '"-utsplit_cmds=' + ",".join(S) + '" -utsplit_cmddelay=30 -utsplit_cmdgap=8' + NL)
cli = ("cd /d " + exe_dir + NL + 'start "" ' + base + "-windowed -ResX=1280 -ResY=720 -utsplit=1 -utsplit_p1=pad -utsplit_start=1 "
       "-utsplit_logname=UTSplit-client.log "
       '"-utsplit_map=' + host + ':7779" '
       '"-utsplit_cmds=' + ",".join(C) + '" -utsplit_cmddelay=25 -utsplit_cmdgap=5' + NL)
open(os.path.join(out, "server.cmd"), "w", newline="").write(srv)
open(os.path.join(out, "client.cmd"), "w", newline="").write(cli)
print(out, mode, "server", len(S), "cmds; client", len(C), "cmds ~%d s" % (25 + len(C) * 5))
