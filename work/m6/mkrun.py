# Usage: python mkrun.py <run> -> writes <run>/run.cmd (0.0.0.17 runs, <= 4 min each). Launch: launch.ps1 -Run <run>.
# Austin's own Saved\UTSplit (pad mode, Player 1 pad = first to press). -utsplit_cursor=log, no Escape injection.
# Pads are driven by synthetic XInput (utsplit.xkey/xaxis: the main-menu poll; in a match the engine InputKey/InputAxis path)
# and the older utsplit.hold (engine InputKey path on a raw pad id). Real pads are ignored at the main menu (window not in front).
import os, sys
X = lambda slot, k, n=1: ["utsplit.xkey %d %s 2" % (slot, k)] * n          # tap (100 ms)
run = sys.argv[1]
M, C, extra = [], [], ""
if run == "run1":   # slot 2 claims P1 at the main menu; page by XInput; Slate gate; Quick match; slot 2 drives P1; slot 0 joins as P2
    M += ["utsplit.players", "utsplit.xstate", "utsplit.shot showui"]          # 01 hint "Press Start to play as Player 1"
    M += X(2, "Start") + ["utsplit.shot showui"]                               # 02 P1 pad = slot 2, page open, footer + note
    M += ["utsplit.slatekey 2 A 1", "utsplit.slatekey 2 A 0"]                  # Slate gate: page open -> kept from UT
    M += X(2, "Down") + ["utsplit.xaxis 2 LY -1 300", "utsplit.shot showui"]  # 03 d-pad + stick: row 2 (Match options)
    M += X(2, "B") + ["utsplit.shot showui"]                                   # 04 B closed the page
    M += ["utsplit.slatekey 3 Start 1", "utsplit.slatekey 3 Start 0"]          # Slate gate: Start kept from UT (page closed)
    M += X(2, "Start") + ["utsplit.players"] + X(2, "A")                       # reopen (Quick match row) -> A -> random small map
    C += ["utsplit.players", "utsplit.xstate", "utsplit.aim"]
    C += ["utsplit.xaxis 2 LY 1 1500", "utsplit.aim"]                          # slot 2 left stick -> engine ControllerId 0 -> P1 walks
    C += ["utsplit.kinject W 1", "utsplit.kinject W 0", "utsplit.aim"]         # keyboard W still moves P1
    C += X(2, "Start") + ["utsplit.shot"] + X(2, "B")                         # 01 Player 1 menu: Quick match / Match options / Splitscreen settings
    C += ["utsplit.hold 0 900 A", "utsplit.hold 0 100 A", "utsplit.players"]   # slot 0 holds A -> picker -> Guest -> P2
    C += ["utsplit.hold 0 100 Start", "utsplit.shot", "utsplit.hold 0 100 B"]  # 02 Player 2 menu: no host rows
    C += X(2, "Start") + X(2, "Down", 2) + X(2, "A") + X(2, "Down", 9) + ["utsplit.shot"]   # 03 Splitscreen settings: "Player 1 pad"
    C += X(2, "B", 2) + ["utsplit.players", "utsplit.aim"]
    extra = "-utsplit_start=1"
elif run == "run2":   # regression: slot 0 presses first -> P1 = slot 0 (as before); slot 2 holds A -> P2; P1 respawn + move
    M += X(0, "Start") + ["utsplit.shot showui", "utsplit.players"] + X(0, "A")
    C += ["utsplit.players", "utsplit.hold 0 200 RT", "utsplit.aim", "utsplit.xaxis 0 LY 1 1500", "utsplit.aim"]
    C += X(0, "Start") + ["utsplit.shot"] + X(0, "B")
    C += ["utsplit.hold 2 900 A", "utsplit.hold 2 100 A", "utsplit.players", "utsplit.hold 2 100 Start", "utsplit.shot", "utsplit.hold 2 100 B"]
    C += ["utsplit.players"]
    extra = "-utsplit_start=1"
elif run == "run3":   # slot 2 = P1: respawn by slot 2 RT, slot 2 left stick walks P1 (engine id 0), keyboard W too; stay up >= 3 min
    M += X(2, "Start") + X(2, "A")
    C += ["utsplit.players", "utsplit.hold 2 200 RT", "utsplit.aim", "utsplit.xaxis 2 LY 1 1500", "utsplit.aim"]
    C += ["utsplit.kinject W 1", "utsplit.kinject W 0", "utsplit.aim"]
    C += ["utsplit.hold 2 200 RT", "utsplit.aim", "utsplit.injectaxis 2 LY 1", "utsplit.aim", "utsplit.injectaxis 2 LY 0", "utsplit.aim"]
    C += ["utsplit.players"] + ["utsplit.aim"] * 30
    extra = ""   # 0.0.0.17: no -utsplit_start: the default 5 s auto-start must start the match (commands wait for it)
elif run == "run4":   # -utsplit_start=0: UT's pre-match screen stays up (log only; no in-match commands can run)
    M += X(2, "Start") + X(2, "A")
    C += ["utsplit.players"]   # never runs (the match never starts): keeps launch.ps1 waiting until -MaxMin
    extra = "-utsplit_start=0"
elif run == "run5":   # keyboard W still moves P1 (slot 2 = P1): position right before and during W
    M += X(2, "Start") + X(2, "A")
    for _ in range(3):
        C += ["utsplit.hold 2 200 RT", "utsplit.aim", "utsplit.kinject W 1", "utsplit.aim", "utsplit.kinject W 0"]
    extra = "-utsplit_start=1"
elif run == "run6":   # 0.0.0.18: no -utsplit_start; P1 unassigned through the main-menu page (okey drives the page, no pad press);
                      # in the match: slot 0 (id 0, no player) stick swallowed; slot 2 A claims P1 on the engine path (press and
                      # release under the same id); 1-minute time limit -> match ends -> no countdown / ready-up after it
    M += ["utsplit.players", "utsplit.okey 1 Gamepad_Special_Right 2", "utsplit.okey 1 Gamepad_FaceButton_Bottom 2"]
    C += ["utsplit.players", "utsplit.injectaxis 0 LY 1", "utsplit.aim", "utsplit.injectaxis 0 LY 0"]
    C += ["utsplit.hold 2 400 A", "utsplit.players", "utsplit.hold 2 100 A"]
    C += ["utsplit.mo set timelimit 1", "utsplit.mo"] + ["utsplit.players"] * 30
    extra = ""
assert all(',' not in c for c in M + C)
exe = r"C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\Engine\Binaries\Win64"
line = ("cd /d " + exe + "\r\nstart \"\" UE4-Win64-Shipping.exe UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod "
        "-EpicPortal -windowed -ResX=1280 -ResY=720 -log -playoffline -nosound -utsplit_cursor=log " + extra +
        " \"-utsplit_menucmds=" + ",".join(M) + "\" -utsplit_menucmddelay=12 -utsplit_menucmdgap=2"
        + (" \"-utsplit_cmds=" + ",".join(C) + "\" -utsplit_cmddelay=10 -utsplit_cmdgap=3" if C else "") + "\r\n")
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), run, "run.cmd")
os.makedirs(os.path.dirname(out), exist_ok=True)
open(out, "w", newline="").write(line)
print(out, len(M), "menu cmds", len(C), "cmds")
