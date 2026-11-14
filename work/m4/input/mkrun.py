# Usage: python mkrun.py -> writes run<N>/run.cmd (0.0.0.10 input fixes). Launch each with launch.ps1 -Run runN.
# run1: fresh settings.txt (none), no -utsplit_p1: P1 uses pad by default. kbm W moves P1, pad 0 Start -> Player 1 menu with
#       Match options, hold A on pad 1 joins P2, binds (RB = NextWeapon), pitch up/down with Invert off/on (P2 and P1),
#       cursor idle in a match / active in UT's Esc menu, idle to > 5 min.
# run2: menu world (no -utsplit_map): cursor in UT's main menu, screenshots (layout for run3's clicks).
# run3: menu world: hover + A click on a main-menu button, then the end-of-match screen (see SHOTS.txt).
# run4: -utsplit_p1=kbm with Austin's 0.0.0.9 settings.txt copy (migration log): pad 0 -> P2, P2's menu shows the host rows.
import os, sys
def tap(key, pad=1, n=1): return ["utsplit.hold %d 100 %s" % (pad, key)] * n
P1 = lambda key, n=1: tap(key, 0, n)

exe_dir = r"C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\Engine\Binaries\Win64"
BASE = ("start \"\" UE4-Win64-Shipping.exe UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal "
        "-windowed -ResX=1280 -ResY=720 -log -playoffline -utsplit_cursor=log ")
def write(name, extra, cmds=None, gap=3, url=None, menucmds=None, mgap=3, mdelay=20):
    for L in (cmds or [], menucmds or []):
        assert len(L) <= 192 and not any(',' in c for c in L) and all(len(c) < 160 for c in L), len(L)
    line = "cd /d " + exe_dir + "\r\n" + BASE + extra + " "
    if url: line += '-utsplit_start=1 "-utsplit_map=' + url + '" '
    if cmds: line += '"-utsplit_cmds=' + ",".join(cmds) + '" -utsplit_cmddelay=20 -utsplit_cmdgap=%d ' % gap
    if menucmds: line += '"-utsplit_menucmds=' + ",".join(menucmds) + '" -utsplit_menucmddelay=%d -utsplit_menucmdgap=%d ' % (mdelay, mgap)
    line += "\r\n"
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), name, "run.cmd")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    open(out, "w", newline="").write(line)
    n = len(cmds or []) + len(menucmds or [])
    print(out, n, "cmds", len(line), "chars")

# ---- run1
C = ["utsplit.settings", "utsplit.players", "utsplit.binds", "utsplit.aim", "utsplit.cursor"]
C += ["utsplit.kinject W 1", "utsplit.aim", "utsplit.kinject W 0", "utsplit.aim"]          # keyboard W moves P1 (pad mode)
C += P1("Start") + ["utsplit.shot"] + P1("Start")                                          # shot01 P1's menu: Match options
C += ["utsplit.hold 1 800 A"] + tap("A") + ["utsplit.players", "utsplit.binds"]           # P2 joins on pad 1; RB = NextWeapon
T = ["utsplit.aim", "utsplit.aimtest 2 0 0.5 400", "utsplit.aimtest 2 0 -0.5 400"]            # pitch up then down, Invert off
T += ["utsplit.aimset 2 invert_look 1", "utsplit.aimtest 2 0 0.5 400", "utsplit.aimset 2 invert_look 0"]   # Invert on: stick up looks down
T += ["utsplit.aimtest 1 0 0.5 400", "utsplit.aimtest 1 0 -0.5 400"]                        # P1 on pad
C += T + T                                                                                 # twice (a dead player's camera does not turn)
C += ["utsplit.cursor", "utsplit.cursortest 1 0 600", "utsplit.cursor"]                    # in a match: no UT menu -> nothing emitted
C += ["utsplit.kinject Escape 1", "utsplit.kinject Escape 0", "utsplit.cursor", "utsplit.cursortest 0.8 0 600",
      "utsplit.cursortest 0 -0.8 400", "utsplit.shot", "utsplit.cursor", "utsplit.kinject Escape 1", "utsplit.kinject Escape 0",
      "utsplit.cursor"]                                                                    # UT's Esc menu: cursor moves (shot02)
C += ["utsplit.players", "utsplit.aim"] * 31                                               # idle to > 5 min
write("run1", "", C, 3, "DM-ASDF?Game=DM?BotFill=2?Difficulty=0?TimeLimit=0?ForceRespawn=1")

# ---- run2 (menu world)
# (2026-11-13: Austin at the PC -> no synthetic cursor moves/clicks; only whether UT's menu is detected)
M2 = ["utsplit.cursor", "utsplit.shot", "utsplit.cursor", "utsplit.binds", "utsplit.cursor"]
write("run2", "", menucmds=M2)

# ---- run3: end of match (TimeLimit 1 min): UT's end-of-match / map vote screen is a UT menu for the cursor
C3 = ["utsplit.cursor", "utsplit.players"] * 4 + ["utsplit.cursor", "utsplit.shot"] + ["utsplit.cursor", "utsplit.players"] * 6 + ["utsplit.shot", "utsplit.cursor"]
write("run3", "", C3, 5, "DM-ASDF?Game=DM?BotFill=2?Difficulty=0?TimeLimit=1?ForceRespawn=1")

# ---- run3 / run4 are written once run2's layout is known (see SHOTS.txt); placeholders from the command line
if len(sys.argv) > 1 and sys.argv[1] == "run4":
    C4 = ["utsplit.settings", "utsplit.players", "utsplit.cursor"]
    C4 += ["utsplit.hold 0 800 A"] + tap("A", 0) + ["utsplit.players"]                       # pad 0 -> P2 (kbm mode)
    C4 += tap("Start", 0) + ["utsplit.shot"] + tap("DPad_Down", 0, 4) + ["utsplit.shot"]     # P2's menu: "(host)" rows
    C4 += tap("Start", 0) + ["utsplit.cursor", "utsplit.binds"]
    write("run4", "-utsplit_p1=kbm", C4, 3, "DM-ASDF?Game=DM?BotFill=2?TimeLimit=0?ForceRespawn=1")
