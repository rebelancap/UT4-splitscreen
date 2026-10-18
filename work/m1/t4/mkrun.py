# Usage: python mkrun.py -> writes run1/run.cmd (M1 T4 profiles, 0.0.0.5; kbm mode: pad 1 = ControllerId 2).
# Engine-path injection (utsplit.hold = press via UGameViewportClient::InputKey, release after <ms>).
# Expects an empty profile store (Saved\UTSplit\profiles absent or without profiles).
import os
def tap(key, pad=1): return ["utsplit.hold %d 100 %s" % (pad, key)]   # 100 ms (longer would auto-repeat in menus)
C = []
C += ["utsplit.players", "utsplit.hold 1 800 A", "utsplit.shot"]          # 01 picker "Player 2 - who's playing?" in P1's view
C += tap("DPad_Up") + tap("A") + ["utsplit.shot"]                          # 02 New profile... -> keyboard
C += tap("L3") + tap("DPad_Down") + tap("DPad_Down") + tap("A")             # 'A' (shift is one-shot)
C += tap("DPad_Down") + tap("DPad_Right") * 5 + tap("A") + tap("A")         # 'n' 'n'
C += ["utsplit.shot"]                                                       # 03 keyboard shows "Ann"
C += tap("Start") + ["utsplit.players", "utsplit.shot"]                     # 04 Ann joined (note), 2 views
C += tap("Start") + tap("DPad_Down") + tap("DPad_Down") + tap("A") + ["utsplit.shot"]   # 05 Suicide: scoreboard shows Ann
C += tap("Start") + tap("DPad_Down") + ["utsplit.shot"]                     # 06 pause page "Profile: Ann" selected
C += tap("A") + ["utsplit.shot"]                                            # 07 Profile page
C += tap("DPad_Down") * 3 + tap("DPad_Right")                               # Invert look -> On
C += tap("DPad_Down") + tap("DPad_Right") + tap("DPad_Right")               # FOV 100 -> 110
C += ["utsplit.shot"] + tap("Start")                                        # 08 edited rows; close (autosave 1 s)
C += tap("Start") + tap("DPad_Down") * 3 + tap("A") + tap("DPad_Down") + tap("A") + ["utsplit.players"]   # Leave game
C += ["utsplit.hold 1 800 A", "utsplit.shot"]                               # 09 picker preselects Ann
C += tap("B") + ["utsplit.players", "utsplit.shot"]                         # 10 B cancels: no player
C += ["utsplit.hold 1 800 A"] + tap("DPad_Up") + tap("A") + ["utsplit.players", "utsplit.shot"]   # 11 Guest -> "Player 2"
C += ["utsplit.players", "utsplit.shot"]                                    # 12 idle
exe_dir = r"C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\Engine\Binaries\Win64"
def write(name, cmds, extra, gap):
    assert len(cmds) <= 64 and not any(',' in c for c in cmds) and all(len(c) < 160 for c in cmds), len(cmds)
    line = ("cd /d " + exe_dir + "\r\n"
            'start "" UE4-Win64-Shipping.exe UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal '
            "-windowed -ResX=1280 -ResY=720 -log " + extra + " -utsplit_start=1 "
            '"-utsplit_map=DM-Chill?Game=DM?BotFill=3?TimeLimit=0?ForceRespawn=1" '
            '"-utsplit_cmds=' + ",".join(cmds) + '" -utsplit_cmddelay=20 -utsplit_cmdgap=%d\r\n' % gap)
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), name, "run.cmd")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    open(out, "w", newline="").write(line)
    print(out, len(cmds), "cmds", len(line), "chars")
write("run1", C, "-utsplit=1", 3)
