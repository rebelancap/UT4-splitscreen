# Usage: python mkrun.py <run> -> writes <run>/run.cmd (0.0.0.12 runs, <= 4 min each). Launch: launch.ps1 -Run <run>.
# Austin's own Saved\UTSplit (pad mode: pad 0 = P1). -utsplit_cursor=log, no Escape injection.
import os, sys
def tap(pad, key, n=1, ms=100): return ["utsplit.hold %d %d %s" % (pad, ms, key)] * n
P1 = lambda k, n=1: tap(0, k, n)
P2 = lambda k, n=1: tap(1, k, n)
run = sys.argv[1]
M, C, extra = [], [], ""
if run in ("run1", "run1b"):   # run1b: every main-menu shot with showui (a plain Shot is black at the main menu)   # main-menu page, Match options footer, Profiles create/delete, Start match with a changed map; in-match chord
    M += ["utsplit.players", "utsplit.shot", "utsplit.shot showui"]           # 01/02 page opened by -utsplit_menu=1
    M += P1("B") + ["utsplit.cursormenus"] + P1("Start") + ["utsplit.shot"]  # 03 B closed, Start reopened
    M += P1("Down", 2) + P1("A") + P1("Down", 2) + P1("Right") + ["utsplit.shot"]   # 04 Match options, map changed, footer
    M += P1("B")                                                            # back to the page (saved as the next options)
    M += P1("Down", 3) + P1("A") + P1("A")                                  # Profiles -> New profile... -> keyboard
    M += P1("LeftThumbstick") + P1("Down") + P1("Right", 4) + P1("A")       # T
    M += P1("Left", 2) + P1("A") + P1("Down") + P1("Left") + P1("A")        # e s
    M += P1("Up") + P1("Right", 3) + P1("A") + P1("Start") + ["utsplit.shot"]   # t, done -> 05 Profiles page with Test
    M += P1("Down") + P1("A") + P1("A") + P1("Down") + P1("A") + ["utsplit.shot"]   # delete Test -> 06
    M += P1("B") + P1("Up", 4) + ["utsplit.shot"] + P1("A")                 # 07 Start match row selected -> travel
    C += P1("Start") + ["utsplit.shot", "utsplit.cursormenus"] + P1("Start")     # 08 Start alone: Player 1
    C += ["utsplit.hold 0 300 Back+Start", "utsplit.cursormenus", "utsplit.shot", "utsplit.cursormenus"]   # 09 chord: Player 1, UT menu closed
    C += P1("Start") + ["utsplit.cursormenus"]
    C += ["utsplit.hold 1 800 A"] + P2("A") + ["utsplit.players"]          # P2 joins
    C += ["utsplit.hold 1 300 Back+Start", "utsplit.shot"] + P2("Start")    # 10 P2 menu by chord (Start hints seen meanwhile)
    C += ["utsplit.hold 1 2600 Back+Start", "utsplit.players", "utsplit.cursormenus", "utsplit.shot"]   # P2 leaves; 11
    extra = "-utsplit_menu=1 -utsplit_start=1"
    if run == "run1b": M = [c + " showui" if c == "utsplit.shot" else c for c in M]
elif run == "run2":   # Quick match from the main-menu page; 0.0.0.14 Game volume (multiplier across the travel, row, 100 % = stock)
    M += ["utsplit.volume"] + P1("A")
    C += ["utsplit.players", "utsplit.volume", "utsplit.shot"]
    C += P1("Start") + P1("Down", 4) + P1("A") + ["utsplit.shot"]           # Splitscreen settings: Game volume row (50 %)
    C += P1("Right") + ["utsplit.volume"] + P1("Left") + ["utsplit.volume"]  # 60 % then back to 50 % (saved)
    C += P1("B") + P1("Start")
    C += ["utsplit.volume 100", "utsplit.volume 0", "utsplit.volume 50"]   # 100 % = the engine value untouched
    extra = "-utsplit_menu=1 -utsplit_start=1"
elif run in ("run3", "run3b"):   # run3b: -utsplit_volfront=1 (agent windows are never in front) + -nosound (silent for Austin)   # 0.0.0.16: Quick match from the main-menu page (log the pick); volume stays 0.50 across travels and ~2 min
    M += ["utsplit.volume"] + P1("A")                                       # page opens on Quick match -> random small map
    C += ["utsplit.players", "utsplit.volume", "utsplit.shot"]              # 01 in the match
    C += P1("Start") + P1("Down", 4) + P1("A") + ["utsplit.shot"]           # 02 Splitscreen settings: Game volume row 50 %
    C += P1("B") + P1("B") + ["utsplit.volume"]                             # close the menu (no row changed: nothing saved)
    C += ["utsplit.volume 100", "utsplit.volume 50"]                        # 1.00 then 0.50
    C += ["utsplit.quick"]                                                  # second travel (match -> random map)
    C += ["utsplit.players"] + ["utsplit.volume"] * 34                      # ~100 s of samples after the travel: no decay
    extra = "-utsplit_menu=1 -utsplit_start=1" + (" -utsplit_volfront=1 -nosound" if run == "run3b" else "")
elif run == "run3c":   # run3b's "Down 4" hit Suicide (disabled rows are skipped): Down 2 from Resume = Splitscreen settings
    M += P1("A")                                                            # Quick match from the main-menu page
    C += ["utsplit.players"] + P1("Start") + P1("Down", 2) + P1("A") + ["utsplit.shot"]   # 01 Game volume row 50 %
    C += P1("B") + P1("B") + ["utsplit.volume 100", "utsplit.volume 50", "utsplit.volume"]
    extra = "-utsplit_menu=1 -utsplit_start=1 -utsplit_volfront=1 -nosound"
assert all(',' not in c for c in M + C)
exe = r"C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\Engine\Binaries\Win64"
line = ("cd /d " + exe + "\r\nstart \"\" UE4-Win64-Shipping.exe UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod "
        "-EpicPortal -windowed -ResX=1280 -ResY=720 -log -playoffline -utsplit_cursor=log " + extra +
        " \"-utsplit_menucmds=" + ",".join(M) + "\" -utsplit_menucmddelay=12 -utsplit_menucmdgap=2"
        + (" \"-utsplit_cmds=" + ",".join(C) + "\" -utsplit_cmddelay=10 -utsplit_cmdgap=3" if C else "") + "\r\n")
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), run, "run.cmd")
os.makedirs(os.path.dirname(out), exist_ok=True)
open(out, "w", newline="").write(line)
print(out, len(M), "menu cmds", len(C), "cmds")
