# Usage: python mkrun.py <run> -> writes <run>/run.cmd (m8 runs). Launch: powershell -File launch.ps1 -Run <run> [-MaxMin N].
# Conventions as work/m7/mkrun.py: Austin's own Saved\UTSplit (backed up in austin-saved-backup/, restored after),
# synthetic XInput (utsplit.xkey) for P1's pad = XInput slot 2 (slot 0 has a real, drifting pad on this box), Slate drivers
# (utsplit.slatekey / slateaxis, as UE's XInput reader) for joiners in the match. Austin OK'd (2026-12-14) running beside
# his own game: window off screen (-WinX=-3000), -nosound, and -utsplit_realpads=0 so his real pads do not drive the run.
import os, sys
X = lambda slot, k, n=1: ["utsplit.xkey %d %s 2" % (slot, k)] * n          # tap (100 ms)
K = lambda k, n=1: X(2, k, n)
run = sys.argv[1]
M, C, extra = [], [], ""
def join(p):   # Slate pad p: touch (hint), hold A 3 s (picker), A again (Guest)
    return ["utsplit.slateaxis %d LX 0.8" % p, "utsplit.slateaxis %d LX 0" % p, "utsplit.slatekey %d A 1" % p, "utsplit.slatekey %d A 0" % p,
            "utsplit.slatekey %d A 1" % p, "utsplit.slatekey %d A 0" % p, "utsplit.players"]
if run in ("run1",):   # DM: Bot skill now (Novice -> Mixed -> Godlike on the page), Force respawn / Respawn wait / Start armor now,
                       # name + / ++, Splitscreen settings (no Max players, Player 1 profile row), glyph on UT's own
    M += K("Start") + K("A")                                                   # quick match (Austin's matchopts.txt: DM)
    C += ["utsplit.mo set bots 5", "utsplit.players", "utsplit.players", "utsplit.players"]
    C += ["utsplit.mo set skill 0", "utsplit.mo bots"]
    C += K("Start") + K("Down", 4) + K("A") + ["utsplit.shot"]                 # 01 Match options page (top)
    C += K("Down", 7) + ["utsplit.shot"]                                       # 02 Bot skill: Novice, "Applies now."
    C += K("Left") + ["utsplit.mo bots", "utsplit.shot"]                       # 03 Mixed
    C += K("Left") + ["utsplit.mo bots", "utsplit.shot"]                       # 04 Godlike
    C += K("Down", 9) + K("Right") + ["utsplit.shot"]                          # 05 Force respawn
    C += K("Down") + K("Right") + ["utsplit.shot"]                             # 06 Respawn wait
    C += K("Down", 2) + K("Right") + ["utsplit.shot"]                          # 07 Start with armor
    C += K("B") + ["utsplit.mo", "utsplit.mo bots"]
    C += ["utsplit.aimset 1 aim_assist 1", "utsplit.players", "utsplit.shot"]  # 08 "Player 1 +"
    C += ["utsplit.aimset 1 aim_assist 2", "utsplit.players", "utsplit.shot"]  # 09 "Player 1 ++"
    C += K("Start") + K("Down", 3) + K("A") + ["utsplit.shot"]                 # 10 Splitscreen settings (top)
    C += K("Down", 13) + ["utsplit.shot"]                                      # 11 Player 1 profile row
    C += K("A") + ["utsplit.shot"] + K("A") + K("Down") + K("A")               # 12 profile page; picker -> UT's own
    C += ["utsplit.players"] + K("B", 3)
    C += ["utsplit.aimset 1 aim_assist 2", "utsplit.players", "utsplit.shot"]  # 13 glyph "++" green
    C += ["utsplit.aimset 1 aim_assist 1", "utsplit.players", "utsplit.shot"]  # 14 glyph "+" yellow
    C += ["utsplit.mo bots"]
    extra = "-utsplit_start=1"
elif run == "run2":    # TDM: Team damage / Balance teams / Respawn wait now; Mixed now, then kept over a restart travel
    M += K("Start") + K("A")
    C += ["utsplit.mo set game UTTeamDMGameMode", "utsplit.players", "utsplit.players", "utsplit.players"]
    C += ["utsplit.mo set bots 5", "utsplit.players", "utsplit.players", "utsplit.mo bots"]
    C += ["utsplit.mo set teamdamage 100", "utsplit.mo set balanceteams 0", "utsplit.mo set respawnwait 5"]
    C += ["utsplit.mo set skill mixed", "utsplit.mo bots"]
    C += K("Start") + K("Down", 4) + K("A") + K("Down", 27) + ["utsplit.shot"]   # 01 Balance teams
    C += K("Down") + ["utsplit.shot"] + K("B")                                 # 02 Team damage
    C += ["utsplit.mo travel", "utsplit.players", "utsplit.players", "utsplit.players", "utsplit.players"]
    C += ["utsplit.mo bots", "utsplit.mo", "utsplit.players", "utsplit.mo bots"]
    extra = "-utsplit_start=1"
elif run == "run3":    # cap: keyboard + mouse P1 (pad n -> ControllerId n+1): pads 0, 1, 2 join as P2..P4, pad 3 refused
    M += ["utsplit.quick"]
    C += ["utsplit.players"] + join(0) + join(1) + join(2) + join(3) + ["utsplit.shot", "utsplit.players"]
    extra = "-utsplit_p1=kbm -utsplit_start=1"
elif run == "run4":    # Splitscreen settings in a match: no Max players row, working "Player 1 profile" row -> UT's own; corner glyph + / ++
    M += K("Start") + K("A")
    C += ["utsplit.players"] + K("Start") + K("Down", 3) + K("A") + ["utsplit.shot"]   # 01 Splitscreen settings (top)
    C += K("Down", 13) + ["utsplit.shot"]                                      # 02 Player 1 profile row selected
    C += K("A") + ["utsplit.shot"] + K("A") + ["utsplit.shot"] + K("Down") + K("A")   # 03 profile page, 04 picker; UT's own
    C += ["utsplit.players", "utsplit.shot"] + K("B", 3)                       # 05 after the pick
    C += ["utsplit.aimset 1 aim_assist 2", "utsplit.players", "utsplit.shot"]  # 06 glyph "++" green
    C += ["utsplit.aimset 1 aim_assist 1", "utsplit.players", "utsplit.shot"]  # 07 glyph "+" yellow
    extra = "-utsplit_start=1"
elif run == "run2b":   # TDM page shots: Balance teams / Team damage rows say "Applies now." (team pause menu has "Switch team": +1 row)
    M += K("Start") + K("A")
    C += ["utsplit.mo set game UTTeamDMGameMode", "utsplit.players", "utsplit.players", "utsplit.players"]
    C += K("Start") + K("Down", 5) + K("A") + K("Down", 26) + ["utsplit.shot"]   # 01 Balance teams
    C += K("Right") + K("Down") + K("Right") + ["utsplit.shot"] + K("B")      # 02 Team damage (both toggled on the page)
    C += ["utsplit.mo"]
    extra = "-utsplit_start=1"
assert all(',' not in c for c in M + C)
exe = r"C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\Engine\Binaries\Win64"
line = ("cd /d " + exe + "\r\nstart \"\" UE4-Win64-Shipping.exe UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod "
        "-EpicPortal -windowed -ResX=1280 -ResY=720 -WinX=-3000 -WinY=100 -log -playoffline -nosound -utsplit_cursor=log "
        "-utsplit_realpads=0 " + extra +
        " \"-utsplit_menucmds=" + ",".join(M) + "\" -utsplit_menucmddelay=12 -utsplit_menucmdgap=2"
        + (" \"-utsplit_cmds=" + ",".join(C) + "\" -utsplit_cmddelay=10 -utsplit_cmdgap=3" if C else "") + "\r\n")
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), run, "run.cmd")
os.makedirs(os.path.dirname(out), exist_ok=True)
open(out, "w", newline="").write(line)
print(out, len(M), "menu cmds", len(C), "cmds")
