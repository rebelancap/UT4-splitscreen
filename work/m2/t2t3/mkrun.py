# Usage: python mkrun.py -> writes run1/run.cmd (M2 T2/T3 settings + controls, 0.0.0.6-settings).
# -utsplit_p1=pad: pad 0 = P1 (ControllerId 0), pad 1 = P2 (ControllerId 1). Engine-path injection (utsplit.hold).
# Expects no settings.txt (defaults: hold A 0.7 s) and the stock _guest.txt (invert off).
import os
def tap(key, pad=1, n=1): return ["utsplit.hold %d 100 %s" % (pad, key)] * n
P1 = lambda key, n=1: tap(key, 0, n)
C = []
# join P2 (hold A 0.8 s, Guest preselected)
C += ["utsplit.players", "utsplit.settings", "utsplit.hold 1 800 A"] + tap("A") + ["utsplit.players"]
# 01 P1 Start -> Splitscreen settings
C += P1("Start") + P1("DPad_Down") + P1("A") + ["utsplit.shot"]
# 02 Two players: Side by side; close the menu: left/right split with both HUDs
C += P1("DPad_Right") + P1("Start") + ["utsplit.settings", "utsplit.shot"]
# 03 back to Top/bottom (reopen settings: row 0 selected)
C += P1("Start") + P1("DPad_Down") + P1("A") + P1("DPad_Left") + ["utsplit.settings", "utsplit.shot"]
# Join by: Hold 0.7 s -> Press (row 3, three steps left); close
C += P1("DPad_Down", 3) + P1("DPad_Left", 3) + ["utsplit.shot"] + P1("Start")
# leave P2, tap A -> picker at once; A -> Guest
C += ["utsplit.hold 1 2300 Back+Start", "utsplit.players"] + tap("A") + ["utsplit.players"] + tap("A") + ["utsplit.players"]
# 05 P2 Start -> Controls
C += tap("Start") + tap("DPad_Down") + tap("A") + ["utsplit.shot"]
# 06 Button bindings (row 6)
C += tap("DPad_Down", n=6) + tap("A") + ["utsplit.shot"]
# 07 Jump (selected) -> A -> capture; press B -> Jump: B (swapped with A)
C += tap("A") + ["utsplit.shot"] + tap("B") + ["utsplit.shot", "utsplit.binds"]
# Reset buttons to defaults (Up wraps to the last row)
C += tap("DPad_Up") + tap("A") + ["utsplit.binds"]
# back to Controls; Crouch (row 3): Toggle; close
C += tap("B") + tap("DPad_Up", n=3) + tap("DPad_Right") + ["utsplit.shot"] + tap("Start")
# 08 P1: Splitscreen settings > Guest defaults (row 7) > Controls: Invert On
C += P1("Start") + P1("DPad_Down") + P1("A") + P1("DPad_Down", 7) + P1("A") + P1("DPad_Down") + P1("DPad_Right") + ["utsplit.shot"] + P1("Start")
# P2 leaves, rejoins (press A) as Guest: the new guest starts with Invert On
C += ["utsplit.hold 1 2300 Back+Start", "utsplit.players"] + tap("A") + tap("A") + ["utsplit.players"]
# 09 P2 Start -> Profile page shows Invert look On
C += tap("Start") + tap("DPad_Down", n=2) + tap("A") + ["utsplit.shot"] + tap("Start")
C += ["utsplit.players", "utsplit.settings", "utsplit.binds", "utsplit.shot"]
exe_dir = r"C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\Engine\Binaries\Win64"
def write(name, cmds, extra, gap):
    assert len(cmds) <= 192 and not any(',' in c for c in cmds) and all(len(c) < 160 for c in cmds), len(cmds)
    line = ("cd /d " + exe_dir + "\r\n"
            'start "" UE4-Win64-Shipping.exe UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal '
            "-windowed -ResX=1280 -ResY=720 -log " + extra + " -utsplit_start=1 "
            '"-utsplit_map=DM-Chill?Game=DM?BotFill=3?TimeLimit=0?ForceRespawn=1" '
            '"-utsplit_cmds=' + ",".join(cmds) + '" -utsplit_cmddelay=20 -utsplit_cmdgap=%d\r\n' % gap)
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), name, "run.cmd")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    open(out, "w", newline="").write(line)
    print(out, len(cmds), "cmds", len(line), "chars", "~%d s" % (20 + len(cmds) * gap))
write("run1", C, "-utsplit=1 -utsplit_p1=pad", 3)
