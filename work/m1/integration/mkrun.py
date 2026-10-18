# Usage: python mkrun.py  -> writes runA/run.cmd (kbm mode, join/menu/leave/rejoin/suicide/Back+Start) and
# runB/run.cmd (-utsplit_p1=pad, P1's pad Start opens P1's page). M1 integration (0.0.0.4), engine-path injection.
import os
def tap(pad, key): return ["utsplit.hold %d 100 %s" % (pad, key)]   # 100 ms press via the engine path (a longer press would auto-repeat)
A = []
A += ["utsplit.players", "utsplit.axis 1 LeftX 0.8", "utsplit.axis 1 LeftX 0"] + tap(1, "B")
A += ["utsplit.shot"]                                   # 1 hint "Player 2: hold A to join" in P1's view
A += ["utsplit.hold 1 800 A", "utsplit.players", "utsplit.shot"]      # 2 P2 joined, 2 views
A += tap(1, "Start") + ["utsplit.shot"]                 # 3 P2 pause page in P2's cell only
A += tap(1, "DPad_Down") + tap(1, "DPad_Down") + tap(1, "A") + ["utsplit.shot"]   # 4a Leave confirm (Cancel selected)
A += tap(1, "DPad_Down") + tap(1, "A") + ["utsplit.players", "utsplit.shot"]      # 4b P2 left, 1 view
A += ["utsplit.hold 1 800 A", "utsplit.players", "utsplit.shot"]      # 5 rejoin
A += tap(1, "Start") + tap(1, "DPad_Down") + tap(1, "A") + ["utsplit.shot"]       # 6 Suicide, menu closed
A += tap(1, "Start") + ["utsplit.shot", "utsplit.hold 1 2100 Back+Start", "utsplit.players", "utsplit.shot"]  # 7
A += ["utsplit.players", "utsplit.shot"]
B = ["utsplit.players"] + tap(0, "Start") + ["utsplit.shot"]          # 8 P1 page in the top cell
B += tap(0, "DPad_Down") + ["utsplit.shot"] + tap(0, "Start") + ["utsplit.shot", "utsplit.players"]
exe_dir = r"C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\Engine\Binaries\Win64"
def write(name, cmds, extra, gap):
    assert len(cmds) <= 64 and not any(',' in c for c in cmds) and all(len(c) < 160 for c in cmds)
    line = ("cd /d " + exe_dir + "\r\n"
            'start "" UE4-Win64-Shipping.exe UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal '
            "-windowed -ResX=1280 -ResY=720 -log " + extra + " -utsplit_start=1 "
            '"-utsplit_map=DM-Chill?Game=DM?BotFill=3?TimeLimit=0?ForceRespawn=1" '
            '"-utsplit_cmds=' + ",".join(cmds) + '" -utsplit_cmddelay=20 -utsplit_cmdgap=%d\r\n' % gap)
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), name, "run.cmd")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    open(out, "w", newline="").write(line)
    print(out, len(cmds), "cmds", len(line), "chars")
write("runA", A, "-utsplit=1", 3)
write("runB", B, "-utsplit=2 -utsplit_p1=pad", 3)
