# Usage: python mkrun.py -> writes run1/run.cmd and run3/run.cmd (M3 part A, 0.0.0.8).
# run1: -utsplit_p1=pad (pad 0 = P1, pad 1 = P2): aim curves, boost, zoom, aim assist, Controls / Splitscreen settings pages.
# run3: no -utsplit / -utsplit_p1 switch (enabled by default, P1 = keyboard+mouse): only the test drivers -utsplit_map,
#       -utsplit_start and -utsplit_cmds (they do not enable anything); keyboard/mouse injected through the engine path.
import os
def tap(key, pad=1, n=1): return ["utsplit.hold %d 100 %s" % (pad, key)] * n
P1 = lambda key, n=1: tap(key, 0, n)

C = ["utsplit.players", "utsplit.settings", "utsplit.hold 1 800 A"] + tap("A") + ["utsplit.players", "utsplit.aimlog 1", "utsplit.aim"]
# (a) curve sweep: half stick right for 1 s per preset (+ pitch), then full stick (b) turn boost ramp
for kw in ["linear", "standard", "dynamic", "custom"]:
    C += ["utsplit.aimset 2 aim_curve " + kw, "utsplit.aimtest 2 0.6 0 1000"]
C += ["utsplit.aimset 2 aim_exponent 9", "utsplit.aimset 2 aim_curve standard"]   # out of range -> rejected
C += ["utsplit.aimtest 2 0 0.6 600", "utsplit.aimtest 2 0 -0.6 600"]
C += ["utsplit.aimtest 2 1 0 1500"]                                                 # boost ramps 1.0 -> 1.5 over 250 ms
C += ["utsplit.aimset 2 turn_boost_ms 1000", "utsplit.aimtest 2 1 0 1500", "utsplit.aimset 2 turn_boost_ms 250"]
# (c) zoom factor: lock P2's FOV to 40 (unzoomed 100) -> z = tan20/tan50
C += ["utsplit.aimfov 2 40", "utsplit.aimtest 2 0.6 0 1000", "utsplit.aimfov 2 0", "utsplit.aimtest 2 0.6 0 1000"]
# (d) aim assist Standard: face the nearest visible bot, small stick input
C += ["utsplit.aimset 2 aim_assist standard", "utsplit.aim"]
for i in range(4):
    C += ["utsplit.aimface 2", "utsplit.aimtest 2 0.3 0 1500"]
C += ["utsplit.aimface 2", "utsplit.shot"]                                          # 01 green + in P2's cell
C += ["utsplit.hold 1 4000 Back", "utsplit.shot"]                                   # 02 scoreboard: "Player 2 +"
# (e) P2 Controls page (Start, Down = Controls, A)
C += tap("Start") + tap("DPad_Down") + tap("A") + ["utsplit.shot"]                 # 03 top rows
C += tap("DPad_Down", n=9) + ["utsplit.shot"]                                       # 04 lower rows
C += tap("Start")
# P1 Splitscreen settings: Start, Down x2 (Controls, Splitscreen settings), A; Down x2 -> Menu size, Right -> 1.25x
C += P1("Start") + P1("DPad_Down", 2) + P1("A") + P1("DPad_Down", 2) + P1("DPad_Right") + ["utsplit.settings", "utsplit.shot"]   # 05
C += P1("DPad_Down", 6) + P1("DPad_Left") + ["utsplit.settings", "utsplit.shot"]   # 06 Allow aim assist Off
C += P1("Start") + ["utsplit.aim", "utsplit.aimface 2", "utsplit.aimtest 2 0.3 0 1500", "utsplit.shot"]   # 07 assist off: no +
C += tap("Start") + tap("DPad_Down") + tap("A") + tap("DPad_Down", n=9) + ["utsplit.shot"] + tap("Start")  # 08 "host: not allowed"
C += P1("Start") + P1("DPad_Down", 2) + P1("A") + P1("DPad_Down", 8) + P1("DPad_Right") + P1("DPad_Up", 6) + P1("DPad_Left") + P1("Start")
C += ["utsplit.settings", "utsplit.aim"]                                           # back on, menu size 1.00x
C += ["utsplit.aimset 2 aim_assist off", "utsplit.aimlog 0"]
C += ["utsplit.players"] * 25                                                       # idle to > 5 min
R3 = ["utsplit.aim", "utsplit.kinject W 1", "utsplit.aim", "utsplit.kinject W 0", "utsplit.minject MouseX 20", "utsplit.minject MouseX 0",
      "utsplit.aim", "utsplit.players", "utsplit.shot"]

exe_dir = r"C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\Engine\Binaries\Win64"
def write(name, cmds, extra, gap, bots="BotFill=4", mapname="DM-Chill"):
    assert len(cmds) <= 192 and not any(',' in c for c in cmds) and all(len(c) < 160 for c in cmds), len(cmds)
    line = ("cd /d " + exe_dir + "\r\n"
            'start "" UE4-Win64-Shipping.exe UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal '
            "-windowed -ResX=1280 -ResY=720 -log " + extra + " -utsplit_start=1 "
            '"-utsplit_map=' + mapname + '?Game=DM?' + bots + '?TimeLimit=0?ForceRespawn=1" '
            '"-utsplit_cmds=' + ",".join(cmds) + '" -utsplit_cmddelay=20 -utsplit_cmdgap=%d\r\n' % gap)
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), name, "run.cmd")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    open(out, "w", newline="").write(line)
    print(out, len(cmds), "cmds", len(line), "chars", "~%d s" % (20 + len(cmds) * gap))
write("run1", C, "-utsplit=1 -utsplit_p1=pad", 3)
# run2: zoom factor on a live pawn, aim assist with a visible bot (8 bots, aimface diagnostics), then assist off
C2 = ["utsplit.hold 1 800 A"] + tap("A") + ["utsplit.aimlog 1"]
C2 += ["utsplit.aimfov 2 40", "utsplit.aimtest 2 0.6 0 1000", "utsplit.aimfov 2 0", "utsplit.aimtest 2 0.6 0 1000"]
C2 += ["utsplit.aimset 2 aim_assist standard", "utsplit.aim"]
C2 += ["utsplit.aimface 2 0.25 1500"] * 50
C2 += ["utsplit.aimset 2 aim_assist low"] + ["utsplit.aimface 2 0.25 1500"] * 30
C2 += ["utsplit.aimset 2 aim_assist off", "utsplit.aim"]
write("run2", C2, "-utsplit=1 -utsplit_p1=pad", 2, "BotFill=7", "DM-ASDF")
write("run3", R3, "", 3)
