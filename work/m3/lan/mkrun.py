# Usage: python mkrun.py <run dir name> [host]  -> writes <run>/server.cmd and <run>/client.cmd (M3 LAN, 0.0.0.8-lan).
# server = headless listen server (-nullrhi, session 0 is fine), port 7779, P1 + one local extra player (-utsplit=2),
#          bots; after its match is up it dumps utsplit.net and, later, restarts the match via utsplit.mo travel
#          (listen ServerTravel; the client must follow and get its split players back).
# client = windowed (schtasks /it), -utsplit_p1=pad: pad 0 = P1, pads 1/2 = P2/P3 via synthetic utsplit.hold.
import os, sys
run = sys.argv[1] if len(sys.argv) > 1 else "run1"
host = sys.argv[2] if len(sys.argv) > 2 else "10.0.1.174"
exe_dir = r"C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\Engine\Binaries\Win64"
logs = r"C:\Users\austi\Documents\UnrealTournament\Saved\Logs"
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
C += ["utsplit.net"] * 12                                                                   # the server travels meanwhile; held after
C += ["utsplit.players", "utsplit.net", "utsplit.shot"]                                    # 04 after the server's travel
C += tap("Start") + tap("DPad_Down", n=4) + tap("A") + tap("DPad_Down") + tap("A")       # P2 Leave game (confirm)
C += ["utsplit.players", "utsplit.net", "utsplit.shot"]                                    # 05 P2 gone, P1 + P3 stay
C += ["utsplit.hold 1 800 A"] + tap("A") + ["utsplit.players", "utsplit.net"]             # P2 rejoins
C += ["utsplit.net", "utsplit.shot"]                                                       # 06 P2 back
C += ["utsplit.players", "utsplit.net"] * 20                                               # ~5 min idle with dumps
for c in S + C: assert ',' not in c and len(c) < 160
assert len(C) <= 192 and len(S) <= 192
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), run)
os.makedirs(out, exist_ok=True)
srv = ("cd /d " + exe_dir + "\r\n" + base + "-nullrhi -unattended -port=7779 -utsplit=2 -utsplit_start=1 "
       "-utsplit_log=UTSplit-server.log -abslog=" + logs + "\\UT-lanserver.log "
       '"-utsplit_map=DM-Chill?listen?Game=DM?BotFill=5?TimeLimit=0?ForceRespawn=1" '
       '"-utsplit_cmds=' + ",".join(S) + '" -utsplit_cmddelay=30 -utsplit_cmdgap=8\r\n')
cli = ("cd /d " + exe_dir + "\r\n" + 'start "" ' + base + "-windowed -ResX=1280 -ResY=720 -utsplit=1 -utsplit_p1=pad -utsplit_start=1 "
       "-utsplit_log=UTSplit-client.log -abslog=" + logs + "\\UT-lanclient.log "
       '"-utsplit_map=' + host + ':7779" '
       '"-utsplit_cmds=' + ",".join(C) + '" -utsplit_cmddelay=25 -utsplit_cmdgap=5\r\n')
open(os.path.join(out, "server.cmd"), "w", newline="").write(srv)
open(os.path.join(out, "client.cmd"), "w", newline="").write(cli)
print(out, "server", len(S), "cmds; client", len(C), "cmds ~%d s" % (25 + len(C) * 5))
