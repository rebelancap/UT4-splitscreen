# Usage: python mkrun.py -> writes run1/run.cmd and run2/run.cmd (M3 integration, 0.0.0.9 = aim + LAN merged).
# run1: -utsplit_p1=pad (pad 0 = P1, pad 1 = P2, pad 2 = P3), DM-ASDF 7 bots: joins, aim sweep, assist + marker, Controls /
#       Splitscreen settings pages, P2 Suicide, P2 leave + rejoin, idle to > 5 min.
# run2: no -utsplit / -utsplit_p1 switch (on by default, P1 = keyboard+mouse, pad 0 = P2), TDM: net mode standalone,
#       P2 joins, Switch team via P2's menu (row 0 in a team game), Suicide.
import os
def tap(key, pad=1, n=1): return ["utsplit.hold %d 100 %s" % (pad, key)] * n
P1 = lambda key, n=1: tap(key, 0, n)

C = ["utsplit.players", "utsplit.settings", "utsplit.net", "utsplit.aim"]
C += ["utsplit.hold 1 800 A"] + tap("A") + ["utsplit.players"]                  # P2 joins (picker -> Guest)
C += ["utsplit.hold 2 800 A"] + tap("A", 2) + ["utsplit.players"]               # P3 joins
C += ["utsplit.aimlog 1", "utsplit.aim", "utsplit.aimtest 2 0.6 0 1000", "utsplit.aim", "utsplit.aimtest 2 1 0 1500", "utsplit.aim"]
C += ["utsplit.aimset 2 aim_assist standard", "utsplit.aim"]
C += ["utsplit.aimface 2 0.25 1500"] * 12 + ["utsplit.aimface 2", "utsplit.shot"]   # 01 green + in P2's view, "Player 2 +"
C += tap("Start") + tap("DPad_Down") + tap("A") + ["utsplit.shot"]                 # 02 P2 Controls top rows
C += tap("DPad_Down", n=9) + ["utsplit.shot"] + tap("Start")                       # 03 lower rows
C += P1("Start") + P1("DPad_Down", 2) + P1("A") + P1("DPad_Down", 2) + ["utsplit.settings", "utsplit.shot"]   # 04 Menu size row
C += P1("DPad_Down", 6) + ["utsplit.shot"] + P1("Start")                          # 05 Allow aim assist row
C += ["utsplit.aimset 2 aim_assist off", "utsplit.aimlog 0", "utsplit.aim"]
C += tap("Start") + tap("DPad_Down", n=3) + tap("A") + ["utsplit.shot", "utsplit.aim"]   # 06 P2 Suicide (kill message)
C += ["utsplit.players"] * 2 + ["utsplit.aim"]                                     # respawned: new control rotation
C += tap("Start") + tap("DPad_Down", n=4) + tap("A") + tap("DPad_Down") + tap("A") + ["utsplit.players"]   # P2 Leave game
C += ["utsplit.hold 1 800 A"] + tap("A") + ["utsplit.players", "utsplit.aim"]      # rejoin
C += tap("Start") + ["utsplit.shot"] + tap("Start")                                # 07 P2's menu after the rejoin
C += ["utsplit.players", "utsplit.net"] * 30                                       # idle to > 5 min

R2 = ["utsplit.net", "utsplit.aim", "utsplit.players"]
R2 += ["utsplit.hold 0 800 A"] + tap("A", 0) + ["utsplit.players", "utsplit.aim"]   # P2 = pad 0 in kbm mode
R2 += tap("Start", 0) + ["utsplit.shot"] + tap("A", 0) + ["utsplit.players"]         # 01 P2 menu (Switch team row) -> A
R2 += ["utsplit.aim", "utsplit.shot"]                                                # 02 after the switch
R2 += tap("Start", 0) + tap("DPad_Down", 0, 5) + ["utsplit.shot"] + tap("A", 0) + ["utsplit.aim", "utsplit.net"]  # 03 Suicide row

exe_dir = r"C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\Engine\Binaries\Win64"
def write(name, cmds, extra, gap, url):
    assert len(cmds) <= 192 and not any(',' in c for c in cmds) and all(len(c) < 160 for c in cmds), len(cmds)
    line = ("cd /d " + exe_dir + "\r\n"
            'start "" UE4-Win64-Shipping.exe UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal '
            "-windowed -ResX=1280 -ResY=720 -log " + extra + " -utsplit_start=1 "
            '"-utsplit_map=' + url + '" '
            '"-utsplit_cmds=' + ",".join(cmds) + '" -utsplit_cmddelay=20 -utsplit_cmdgap=%d\r\n' % gap)
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), name, "run.cmd")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    open(out, "w", newline="").write(line)
    print(out, len(cmds), "cmds", len(line), "chars", "~%d s" % (20 + len(cmds) * gap))
write("run1", C, "-utsplit_p1=pad", 3, "DM-ASDF?Game=DM?BotFill=7?TimeLimit=0?ForceRespawn=1")
write("run2", R2, "", 3, "DM-ASDF?Game=/Script/UnrealTournament.UTTeamDMGameMode?BotFill=4?TimeLimit=0?ForceRespawn=1")
# run3: aim assist with a visible bot (run1's 3-way split found no bot within 1500 UU): P1 + P2 only, as M3A run2.
C3 = ["utsplit.hold 1 800 A"] + tap("A") + ["utsplit.aimlog 1", "utsplit.aimset 2 aim_assist standard", "utsplit.aim"]
for i in range(6):
    C3 += ["utsplit.aimface 2 0.25 1500"] * 8 + ["utsplit.aimface 2", "utsplit.shot"]
C3 += ["utsplit.aimset 2 aim_assist off", "utsplit.aim"]
write("run3", C3, "-utsplit_p1=pad", 2, "DM-ASDF?Game=DM?BotFill=7?TimeLimit=0?ForceRespawn=1")
