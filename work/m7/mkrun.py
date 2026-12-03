# Usage: python mkrun.py <run> -> writes <run>/run.cmd (m7 runs). Launch: powershell -File launch.ps1 -Run <run> [-MaxMin N].
# Same conventions as work/m6/mkrun.py: Austin's own Saved\UTSplit (backed up in austin-saved-backup/), synthetic XInput
# (utsplit.xkey) at the main menu, engine / Slate drivers in the match. utsplit.slatekey calls the exported
# FSlateApplication::OnControllerButtonPressed/Released exactly like UE's XInput reader (the real-pad path in a match).
import os, sys
X = lambda slot, k, n=1: ["utsplit.xkey %d %s 2" % (slot, k)] * n          # tap (100 ms)
run = sys.argv[1]
M, C, extra = [], [], ""
P1 = X(0, "Start") + X(0, "A")   # slot 0 claims P1 and picks Quick match on the main-menu page
if run == "run1":   # 0.0.0.18 diagnosis: does a Slate pad event for id 1 (no local player) reach InputKey? aim assist model on a bot
    M += P1
    C += ["utsplit.players", "utsplit.xstate"]
    C += ["utsplit.slatekey 0 X 1", "utsplit.slatekey 0 X 0"]                 # P1's id: expect "input: pad 0 X ..."
    C += ["utsplit.slatekey 1 A 1", "utsplit.slatekey 1 A 0", "utsplit.players"]   # no player on id 1: expect "input: pad 1 A" + picker
    C += ["utsplit.aimset 1 aim_assist 2", "utsplit.aimlog 1", "utsplit.aim"]
    C += ["utsplit.aimface 1 0.25 1500", "utsplit.aim"] * 16
    extra = "-utsplit_start=1"
elif run == "run2":   # 0.0.0.19: Slate-delivered pad 1 joins (hint, picker, P2), pad census, P2's own id through Slate; analog
    M += P1
    C += ["utsplit.players", "utsplit.shot"]                                   # 01 (before any pad-1 input)
    C += ["utsplit.slateaxis 1 LX 0.8", "utsplit.slateaxis 1 LX 0", "utsplit.shot"]   # 02 touched by the stick: hint "Player 2: hold A to join"
    C += ["utsplit.slatekey 1 A 1", "utsplit.shot", "utsplit.slatekey 1 A 0"]  # 03 picker open (held 3 s > 700 ms)
    C += ["utsplit.slatekey 1 A 1", "utsplit.slatekey 1 A 0", "utsplit.players"]   # picker accept -> P2 joins
    C += ["utsplit.slatekey 1 Start 1", "utsplit.slatekey 1 Start 0", "utsplit.shot"]   # 04 P2's menu via Slate on the joined id
    C += ["utsplit.slatekey 1 B 1", "utsplit.slatekey 1 B 0"]
    C += ["utsplit.slateaxis 1 LY 1", "utsplit.aim", "utsplit.aim", "utsplit.slateaxis 1 LY 0", "utsplit.aim"]   # P2 walks on Slate analog
    C += ["utsplit.slatekey 0 X 1", "utsplit.slatekey 0 X 0", "utsplit.players", "utsplit.padcensus"]
    extra = "-utsplit_start=1"
elif run == "run3":   # 0.0.0.19 aim assist on bots: per-frame model with reasons. P1 = slot 2 (this box's slot 0 has a real,
                      # drifting stick that overrides the synthetic right stick of a slot-0 P1, see run1)
    M += X(2, "Start") + X(2, "A")
    C += ["utsplit.mo set bots 6", "utsplit.hold 2 200 RT", "utsplit.aimset 1 aim_assist 2", "utsplit.aimlog 1", "utsplit.aim"]
    C += ["utsplit.hold 2 200 RT", "utsplit.aimface 1 0.25 1500", "utsplit.aim"] * 16
    C += ["utsplit.aimlog 0"]
    extra = "-utsplit_start=1"
elif run == "run4":   # fallback path: -utsplit_slatefocus=0 (no proactive focus): a dropped Slate event of id 1 gets focus + retry
    M += P1
    C += ["utsplit.slateaxis 1 LX 0.8", "utsplit.slateaxis 1 LX 0"]
    C += ["utsplit.slatekey 1 A 1", "utsplit.slatekey 1 A 0", "utsplit.players"]
    C += ["utsplit.slatekey 3 B 1", "utsplit.slatekey 3 B 0"]   # id 3: its first event takes the fallback too
    extra = "-utsplit_start=1 -utsplit_slatefocus=0"
elif run == "run5":   # integration (merged 0.0.0.19): P1 Guest profile (migration, name, full Player Settings, FOV, auto switch,
                      # rebind on live mappings, UT save swap), name marker; regression: census, Slate focus, hint, join, P2 menu.
                      # P1 = slot 2; no start switch (auto-start countdown).
    K = lambda k, n=1: X(2, k, n)
    M += K("Start") + K("A")
    C += ["utsplit.players", "utsplit.binds", "utsplit.shot"]                 # 01 match, P1 Guest
    C += K("Start") + ["utsplit.shot"]                                         # 02 P1 menu: Player Settings, Profile: Player 1
    C += K("Down") + K("A") + ["utsplit.shot"]                                 # 03 full Player Settings page (top)
    C += K("Up", 4) + K("Left", 2) + ["utsplit.shot"]                          # FOV 100 -> 90; 04 page bottom
    C += K("Down") + K("Right")                                                # Auto weapon switch flipped
    C += K("Down") + K("A") + ["utsplit.shot"]                                 # 05 Buttons page
    C += K("A") + K("Y") + ["utsplit.binds"]                                   # Jump -> Y (live mappings; GameActions unchanged)
    C += K("B") + K("B") + K("B") + ["utsplit.players"]                        # menus closed
    C += ["utsplit.p1save"]                                                    # UT save: our auto switch must not leak
    C += ["utsplit.aimset 1 aim_assist 2", "utsplit.players", "utsplit.shot"]  # 06 name "Player 1 +", no corner glyph
    C += ["utsplit.slateaxis 1 LX 0.8", "utsplit.slateaxis 1 LX 0", "utsplit.shot"]   # 07 hint "Player 2: hold A to join"
    C += ["utsplit.slatekey 1 A 1", "utsplit.slatekey 1 A 0", "utsplit.slatekey 1 A 1", "utsplit.slatekey 1 A 0", "utsplit.players"]
    C += ["utsplit.aimset 2 aim_assist 2", "utsplit.players"]
    C += ["utsplit.slatekey 1 Start 1", "utsplit.slatekey 1 Start 0", "utsplit.shot"]   # 08 P2 menu: Player Settings, no host rows
    C += ["utsplit.slatekey 1 B 1", "utsplit.slatekey 1 B 0", "utsplit.shot"]          # 09 split view
    C += ["utsplit.players", "utsplit.aim"] * 20 + ["utsplit.players"]               # keep running (3+ min)
elif run == "run6":   # integration: P1 Guest -> UT's own -> Guest; aim-only page on UT's own; corner glyph; P2 suffix
    K = lambda k, n=1: X(2, k, n)
    M += K("Start") + K("A")
    C += ["utsplit.players", "utsplit.binds", "utsplit.p1save"]               # UT save on Guest: UT's own name + auto switch
    C += K("Start") + K("Down", 2) + K("A") + K("A") + ["utsplit.shot"]       # 01 picker: Guest (you) / UT's own (<name>)
    C += K("Down") + K("A") + ["utsplit.shot", "utsplit.players", "utsplit.binds"]   # 02 UT's own picked (profile page)
    C += K("B") + ["utsplit.shot"]                                             # 03 pause: Profile: UT's own
    C += K("Up") + K("A") + ["utsplit.shot"]                                   # 04 aim-only Player Settings
    C += K("B") + K("B")
    C += ["utsplit.aimset 1 aim_assist 2", "utsplit.players", "utsplit.shot"]  # 05 corner glyph (UT's own)
    C += ["utsplit.slateaxis 1 LX 0.8", "utsplit.slateaxis 1 LX 0"]
    C += ["utsplit.slatekey 1 A 1", "utsplit.slatekey 1 A 0", "utsplit.slatekey 1 A 1", "utsplit.slatekey 1 A 0"]
    C += ["utsplit.aimset 2 aim_assist 2", "utsplit.players", "utsplit.shot"]  # 06 P2 joined, assist on: name suffix only
    C += K("Start") + K("Down", 2) + K("A") + K("A") + K("Up") + K("A")        # back to Guest
    C += ["utsplit.players", "utsplit.binds"] + K("B") + K("B") + ["utsplit.shot", "utsplit.players"]   # 07 P1 Guest again
elif run == "run7":   # review fix: keyboard + mouse P1 with no saved p1 line -> default UT's own (Austin's pre-run store as-is)
    C += ["utsplit.players", "utsplit.binds", "utsplit.p1save", "utsplit.players"]
    extra = "-utsplit_p1=kbm -utsplit_start=1"
    M += ["utsplit.quick"]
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
