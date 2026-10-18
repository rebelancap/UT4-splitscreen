# Usage: python mkrun.py -> writes run1/run.cmd (M2 integration, 0.0.0.7).
# -utsplit_p1=pad: pad 0 = P1, pad 1 = P2. Engine-path injection (utsplit.hold). Expects no settings.txt (Top/bottom,
# hold A 0.7 s) and the stock _guest.txt. Commands are held during the match-options travel (resume 20 s after).
import os
def tap(key, pad=1, n=1): return ["utsplit.hold %d 100 %s" % (pad, key)] * n
P1 = lambda key, n=1: tap(key, 0, n)
C = []
C += ["utsplit.players", "utsplit.settings", "utsplit.hold 1 800 A"] + tap("A") + ["utsplit.players"]   # P2 joins (Guest)
C += P1("Start") + P1("DPad_Down") + P1("A")                                    # P1 -> Splitscreen settings
C += P1("DPad_Right") + ["utsplit.settings", "utsplit.shot"]                    # 01 Two players: Side by side
C += P1("B") + P1("DPad_Down") + P1("A") + ["utsplit.mo"]                       # back -> Match options
C += P1("DPad_Down") + P1("DPad_Right")                                         # Change map -> next DM map
C += P1("DPad_Down", 4) + P1("DPad_Left") + ["utsplit.mo", "utsplit.shot"]      # 02 Bots 2 -> 1 (now) ; map (next)
C += P1("B")                                                                    # leave the page -> one travel
# --- held until the new match is in progress (+20 s) ---
C += ["utsplit.players", "utsplit.settings", "utsplit.mo", "utsplit.shot"]      # 03 new map, still side by side, 2 views
C += tap("Start") + tap("DPad_Down") + tap("A")                                 # P2 -> Controls
C += tap("DPad_Down", n=6) + tap("A")                                           # Button bindings
C += tap("A") + tap("B") + ["utsplit.shot", "utsplit.binds"]                    # 04 Jump -> B (swapped)
C += tap("DPad_Up") + tap("A") + ["utsplit.binds"]                              # Reset buttons
C += tap("B") + tap("B") + tap("DPad_Down") + tap("A") + ["utsplit.shot"]       # 05 Profile page
C += tap("B") + tap("DPad_Down", n=2) + tap("A") + tap("DPad_Down") + tap("A") + ["utsplit.players"]   # Leave game (confirm)
C += ["utsplit.hold 1 800 A"] + tap("A") + ["utsplit.players"]                  # rejoin by hold A, Guest
C += tap("Start") + ["utsplit.shot"]                                            # 06 P2's menu in P2's cell
C += tap("Start") + ["utsplit.players", "utsplit.settings", "utsplit.shot"]     # 07 idle
exe_dir = r"C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\Engine\Binaries\Win64"
def write(name, cmds, extra, gap):
    assert len(cmds) <= 192 and not any(',' in c for c in cmds) and all(len(c) < 160 for c in cmds), len(cmds)
    line = ("cd /d " + exe_dir + "\r\n"
            'start "" UE4-Win64-Shipping.exe UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal '
            "-windowed -ResX=1280 -ResY=720 -log " + extra + " -utsplit_start=1 "
            '"-utsplit_map=DM-Chill?Game=DM?BotFill=4?TimeLimit=0?ForceRespawn=1" '
            '"-utsplit_cmds=' + ",".join(cmds) + '" -utsplit_cmddelay=20 -utsplit_cmdgap=%d\r\n' % gap)
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), name, "run.cmd")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    open(out, "w", newline="").write(line)
    print(out, len(cmds), "cmds", len(line), "chars", "~%d s" % (20 + len(cmds) * gap))
write("run1", C, "-utsplit=1 -utsplit_p1=pad", 3)
