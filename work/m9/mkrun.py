# Usage: python mkrun.py <run> -> writes <run>/run.cmd (m9 runs, 0.0.0.21 rename). Launch: powershell -File launch.ps1 -Run <run> [-MaxMin N].
# Conventions as work/m8/mkrun.py: Austin's own store (Saved\UTSplit, migrated by the plugin to Saved\UT4-splitscreen;
# both backed up in austin-saved-backup/, restored after), synthetic XInput (utsplit.xkey / xaxis) for P1's pad = XInput
# slot 2. Off screen (-WinX=-3000), -nosound, -utsplit_realpads=0 (Austin's real pads never drive a run), -playoffline.
import os, sys
X = lambda slot, k, n=1: ["utsplit.xkey %d %s 2" % (slot, k)] * n          # tap (100 ms)
K = lambda k, n=1: X(2, k, n)
run = sys.argv[1]
M, C, extra = [], [], ""
if run == "run1":      # migration + store read from the new dir; slot 2 Start claims P1 (Guest), Quick match, P1 respawns and walks
    M += ["utsplit.players"] + K("Start") + ["utsplit.shot showui"] + K("A")   # 01 main-menu Splitscreen page; A = Quick match
    C += ["utsplit.players", "utsplit.mo", "utsplit.shot"]                     # 02 in match (P1 name = Guest)
    C += ["utsplit.hold 2 200 RT", "utsplit.aim", "utsplit.xaxis 2 LY 1 1500", "utsplit.aim", "utsplit.xaxis 2 LY 1 1500", "utsplit.aim"]
    C += ["utsplit.shot", "utsplit.players"]                                   # 03 after the walk
    extra = "-utsplit_start=1"
def jx(p, extra=()):   # join on synthetic XInput slot p: touch (hint), hold A 3 s (picker), [extra picker moves], A (pick)
    return ["utsplit.xaxis %d LX 0.8 500" % p, "utsplit.xkey %d A 1" % p, "utsplit.xkey %d A 0" % p] + list(extra) + ["utsplit.xkey %d A 2" % p, "utsplit.players"]
W = lambda n: ["utsplit.players"] * n   # wait n x 3 s
if run == "run4":      # pad loss (Wait / own-slot reconnect / free-pad reclaim / review fix 1 / Remove after 30 s); thin borders 2p
    M += K("Start") + K("A")
    C += ["utsplit.players"] + jx(1) + ["utsplit.shot"]                                   # 01 two players top/bottom, thin
    C += ["utsplit.xdisconnect 1 60000", "utsplit.players", "utsplit.shot"]               # 02 P2 "Controller disconnected"
    C += ["utsplit.xdisconnect 1 0", "utsplit.players"]                                    # own slot back: slot 1 -> slot 1
    C += ["utsplit.xdisconnect 1 60000", "utsplit.players", "utsplit.xaxis 3 LX 0.8 500", "utsplit.shot"]   # 03 hint pad 3
    C += ["utsplit.xkey 3 B 2", "utsplit.players", "utsplit.xstate"]                       # reclaim: slot 1 -> slot 3
    C += ["utsplit.xkey 3 A 2", "utsplit.xaxis 3 LY 1 1500", "utsplit.players", "utsplit.shot"]   # 04 P2 acts on pad 3
    C += ["utsplit.xdisconnect 2 5000", "utsplit.xdisconnect 3 60000", "utsplit.players"]  # P1 unassigned (id 0 on slot 2), P2 lost
    C += ["utsplit.xkey 2 B 2", "utsplit.players", "utsplit.xstate"]                       # review fix 1: no reclaim from the id-0 pad
    C += ["utsplit.xkey 2 Start 2", "utsplit.players", "utsplit.xdisconnect 1 0", "utsplit.xkey 1 A 2", "utsplit.players"]
    C += K("Start") + K("Down", 3) + K("A") + K("Down", 9) + K("Right") + ["utsplit.shot"] + K("B", 2)   # 05 Lost pad: Remove
    C += ["utsplit.xdisconnect 1 60000"] + W(13) + ["utsplit.xstate", "utsplit.shot"]    # 06 P2 removed after 30 s
    extra = "-utsplit_start=1"
P2 = lambda k, n=1: X(1, k, n)
if run == "run4b":     # Lost pad: Remove after 30 s (run4's tail mis-scripted: the reclaiming Start had already opened P1's menu)
    M += K("Start") + K("A")
    C += ["utsplit.players"] + jx(1)
    C += K("Start") + K("Down", 3) + K("A") + K("Down", 9) + K("Right") + ["utsplit.shot"] + K("B", 2)   # 01 Lost pad: Remove
    C += ["utsplit.xdisconnect 1 60000"] + W(2) + ["utsplit.shot"] + W(11) + ["utsplit.xstate", "utsplit.shot"]   # 02 lost, 03 P2 removed
    extra = "-utsplit_start=1"
if run == "run5":      # keyboard+mouse P1: pads join with unchanged engine ids, three players wide bottom, pad loss + reclaim, 4 players
    M += ["utsplit.quick"]
    C += ["utsplit.players"] + jx(1) + jx(3) + ["utsplit.xstate", "utsplit.shot"]          # 01 three players wide bottom (kbm P1)
    C += ["utsplit.xdisconnect 1 60000", "utsplit.players", "utsplit.shot"]               # 02 P2 lost
    C += ["utsplit.xaxis 2 LX 0.8 500", "utsplit.xkey 2 B 2", "utsplit.players", "utsplit.xstate"]   # reclaim on slot 2
    C += ["utsplit.xkey 2 A 2", "utsplit.xaxis 2 LY 1 1500", "utsplit.players"]
    C += ["utsplit.xdisconnect 1 0"] + jx(1) + ["utsplit.xstate", "utsplit.shot"]          # 03 four players
    extra = "-utsplit_p1=kbm -utsplit_start=1"
if run in ("run6", "run6b"):   # run6b: shots with showui (the view borders are on the debug canvas, which Slate draws)      # borders: side by side, three wide on top, Thick (3 and 4 players), Off, Thin (4)
    M += K("Start") + K("A")
    C += ["utsplit.players"] + jx(1) + ["utsplit.shot"]                                   # 01 two side by side, thin
    C += jx(3) + ["utsplit.shot"]                                                          # 02 three, wide on top
    C += K("Start") + K("Down", 3) + K("A") + K("Down", 4) + K("Right") + K("B", 2) + ["utsplit.shot"]   # 03 thick, three
    C += jx(0) + ["utsplit.shot"]                                                          # 04 four players, thick
    C += K("Start") + K("Down", 3) + K("A") + K("Down", 4) + K("Left", 2) + K("B", 2) + ["utsplit.shot"]   # 05 off
    C += K("Start") + K("Down", 3) + K("A") + K("Down", 4) + K("Right") + K("B", 2) + ["utsplit.shot", "utsplit.settings"]   # 06 thin, four
    extra = "-utsplit_start=1 -utsplit_layout2=side -utsplit_layout3=top"
if run in ("run7", "run7b"):   # F1 at the main menu (Slate OnKeyDown/Up hooks, then the engine path)
    V = lambda vk: ["utsplit.slatevk %d 1" % vk, "utsplit.slatevk %d 0" % vk]
    M += ["utsplit.players"] + V(112) + ["utsplit.shot showui"]                         # 01 page opened by F1
    M += V(40) * 3 + ["utsplit.shot showui"] + V(13) + ["utsplit.shot showui"]           # 02 Down x3 (Splitscreen settings), 03 Enter
    M += V(27) + V(112) + ["utsplit.shot showui"]                                         # 04 Esc back, F1 closes
    M += ["utsplit.kinject F1 1", "utsplit.kinject F1 0", "utsplit.shot showui", "utsplit.kinject F1 1", "utsplit.kinject F1 0", "utsplit.players"]   # 05 engine path
    extra = "-utsplit_p1=kbm" if run == "run7" else ""
if run == "run8":      # P2 (profile Ann) HUD rows + character, map change keeps it, back to UT's
    M += K("Start") + K("A")
    C += ["utsplit.players"] + jx(1, P2("Down")) + ["utsplit.shot"]                        # 01 P2 = Ann
    C += P2("Start") + P2("Down", 2) + P2("A") + ["utsplit.shot"]                          # 02 P2 Profile page (Rename row)
    C += P2("Down", 9) + P2("Right", 2) + P2("Down") + P2("Right", 8) + P2("Down") + P2("Right", 6)   # hand Left, HUD 120%, opacity 60%
    C += P2("Down") + P2("Right", 3) + P2("Down") + P2("Right", 4) + P2("Down") + P2("Right", 2) + ["utsplit.shot"]   # 03 crosshair rows
    C += P2("Start") + ["utsplit.shot"]                                                    # 04 P2's view changed, P1's not
    C += P2("Start") + P2("Down", 2) + P2("A") + P2("Down", 15) + P2("Right", 3) + P2("Start") + ["utsplit.players", "utsplit.shot"]   # 05 character
    C += ["utsplit.mo travel"] + W(6) + ["utsplit.shot"]                                   # 06 after the map change
    C += P2("Start") + P2("Down", 2) + P2("A") + P2("Down", 15) + P2("Left", 3) + P2("Start") + ["utsplit.players"]   # character UT's
    extra = "-utsplit_start=1"
if run == "run9":      # rename (plain, then onto an existing name), P1 Guest HUD rows + p1save, Guest defaults crosshair + new Guest
    M += K("Start") + K("A")
    C += ["utsplit.players"] + jx(1, P2("Down"))                                          # P2 = Ann (run8's HUD rows saved in ann.txt)
    C += ["utsplit.xkey 1 A 2", "utsplit.xkey 2 A 2", "utsplit.shot"]                     # 01 P2's HUD (Ann) vs P1's (UT's)
    C += P2("Start") + P2("Down", 2) + P2("A") + P2("Down") + P2("A") + ["utsplit.shot"]   # 02 keyboard prefilled "Ann"
    C += P2("Down") + P2("Right", 7) + P2("A") + P2("Left", 5) + P2("A") + P2("Start") + ["utsplit.shot"]   # 02 "Annie"
    C += P2("Start", 2) + ["utsplit.xkey 2 Back 1", "utsplit.shot", "utsplit.xkey 2 Back 0"]   # 03 scoreboard
    C += P2("Start") + P2("Down", 2) + P2("A") + P2("Down") + P2("A") + P2("Down", 3) + P2("Right") + P2("A") + P2("Start") + ["utsplit.shot"]   # 04 "Anniex 2"
    C += P2("Start", 2)
    C += K("Start") + K("Down", 2) + K("A") + ["utsplit.shot"]                             # 05 P1 Guest profile page: no Rename
    C += K("Down", 9) + K("Right", 8) + K("Down", 2) + K("Right", 2) + K("Start") + ["utsplit.shot", "utsplit.p1save"]   # 06 P1 HUD 120% + crosshair
    C += K("Start") + K("Down", 3) + K("A") + K("Up", 2) + K("A") + K("Up", 4) + K("Right", 2) + ["utsplit.shot"] + K("B", 3)   # 07 Guest defaults crosshair
    C += jx(3) + ["utsplit.players", "utsplit.shot"]                                       # 08 new Guest P3 has it
    extra = "-utsplit_start=1"
if run.endswith("b") and run.startswith("run6"): C = [c + " showui" if c == "utsplit.shot" else c for c in C]
P3 = lambda k, n=1: X(3, k, n)
if run == "run10":     # run9's misses: HUD shot of P2 = Ann, rename onto an existing name, Guest defaults crosshair + new Guest, UT's own page
    M += K("Start") + K("A")
    C += ["utsplit.players"] + jx(3, P3("Down"))                                          # P2 = Ann on pad 3 (pad 3 has no memory)
    C += ["utsplit.xkey 3 A 2", "utsplit.xkey 2 A 2", "utsplit.shot"]                     # 01 P2's HUD (Ann: left hand, HUD 120%, Cross 1 green) vs P1
    C += jx(1) + ["utsplit.players"]                                                       # P3 = Anniexie (pad 1 memory)
    C += P2("Start") + P2("Down", 2) + P2("A") + P2("Down") + P2("A") + P2("X", 5) + ["utsplit.shot"] + P2("Start")   # 02 "Ann" typed; done
    C += ["utsplit.players", "utsplit.shot"] + P2("Start") + ["utsplit.xkey 2 Back 1", "utsplit.shot", "utsplit.xkey 2 Back 0"]   # 03, 04 scoreboard
    C += K("Start") + K("Down", 3) + K("A") + K("Down", 14) + K("A") + K("Up", 4) + K("Right", 2) + ["utsplit.shot"] + K("B", 3)   # 05 Guest defaults
    C += jx(0) + ["utsplit.players", "utsplit.shot"]                                       # 06 new Guest P4
    C += K("Start") + K("Down", 2) + K("A") + K("A") + K("Up", 2) + K("A") + ["utsplit.shot"] + K("B", 3)   # 07 P1 UT's own: no Rename row
    extra = "-utsplit_start=1"
def sjoin(p):   # m8 join(): Slate pad p: touch (hint), hold A 3 s (picker), A again (preselected = the pad's last profile)
    return ["utsplit.slateaxis %d LX 0.8" % p, "utsplit.slateaxis %d LX 0" % p, "utsplit.slatekey %d A 1" % p, "utsplit.slatekey %d A 0" % p,
            "utsplit.slatekey %d A 1" % p, "utsplit.slatekey %d A 0" % p, "utsplit.players"]
if run == "run11":     # regression: auto-start, aim marker ++, Bot skill Mixed, P2 join via Slate (Ann, weapon hand Hidden), 3+ min
    M += K("Start") + K("A")
    C += ["utsplit.players", "utsplit.aimset 1 aim_assist 2", "utsplit.players", "utsplit.mo set skill mixed", "utsplit.mo bots"]
    C += sjoin(3) + ["utsplit.slatekey 3 A 1", "utsplit.slatekey 3 A 0", "utsplit.xkey 2 A 2", "utsplit.shot"]   # 01 P2 Ann (hand Hidden), P1 "++"
    C += W(40) + ["utsplit.mo bots", "utsplit.players", "utsplit.shot"]                    # 02 after ~2 min more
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
