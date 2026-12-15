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
