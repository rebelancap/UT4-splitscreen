# Usage: python mkrun.py -> writes run1/run.cmd (M2 T1 match options, 0.0.0.6).
# -utsplit_p1=pad: pad 0 = P1 (its Start opens P1's own page), pad 1 = P2. Engine-path injection (utsplit.hold).
# Scripted commands are held during the match-options travel and resume 20 s after the new match is in progress.
import os
def t(key, pad=0, n=1): return ["utsplit.hold %d 100 %s" % (pad, key)] * n   # 100 ms tap
C = []
C += ["utsplit.players", "utsplit.hold 1 800 A"] + t("A", 1) + ["utsplit.players"]          # P2 joins as Guest
C += t("Start") + t("DPad_Down") + t("A") + ["utsplit.shot", "utsplit.mo"]                   # 01 Match options page (DM live)
C += t("DPad_Down", n=2) + t("DPad_Right") + ["utsplit.shot"]                               # 02 Game type -> Team Deathmatch (next)
C += t("DPad_Up") + t("DPad_Right") + ["utsplit.shot"]                                      # 03 Change map -> next DM- map (next)
C += t("DPad_Down", n=4) + t("DPad_Right")                                                  # Bots 1 -> 2
C += t("DPad_Down", n=7) + t("DPad_Right") + ["utsplit.shot", "utsplit.mo"]                 # 04 Instagib On; "On leaving: restart ..."
C += t("B")                                                                                 # leave the page -> one travel
# --- held until the new match is in progress (+20 s) ---
C += ["utsplit.players", "utsplit.mo", "utsplit.shot"]                                      # 05 new map, 2 views, instagib
C += ["utsplit.hold 0 6000 Back", "utsplit.shot"]                                           # 06 P1 scoreboard (Back = ShowScores): 2 bots
C += t("Start") + t("DPad_Down", n=2) + t("A") + ["utsplit.shot"]                           # 07 page again: new values, map (now)
C += t("DPad_Up") + t("A") + ["utsplit.shot"]                                               # 08 Save match settings... -> keyboard
C += t("DPad_Down") + t("DPad_Right", n=4) + t("A")                                         # t
C += t("DPad_Left", n=2) + t("A")                                                           # e
C += t("DPad_Down") + t("DPad_Left") + t("A")                                               # s
C += t("DPad_Up") + t("DPad_Right", n=3) + t("A") + ["utsplit.shot"]                        # t ; 09 "test"
C += t("Start") + ["utsplit.mo"]                                                            # done -> matchsets\test.txt
C += t("DPad_Up", n=2) + t("A") + ["utsplit.mo", "utsplit.shot"]                            # 10 Reset to defaults
C += t("DPad_Down") + t("A") + ["utsplit.shot"] + t("A") + ["utsplit.mo", "utsplit.shot"]   # 11 Select list; 12 "test" loaded: values back
C += t("DPad_Down", n=2) + t("A") + t("A") + t("DPad_Down") + ["utsplit.shot"] + t("A")      # 13 Delete test? -> Delete
C += ["utsplit.shot"] + t("B") + ["utsplit.mo", "utsplit.players", "utsplit.shot"]          # 14 back on the page; leave (nothing); 15 idle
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
    print(out, len(cmds), "cmds", len(line), "chars")
write("run1", C, "-utsplit=1 -utsplit_p1=pad", 3)
