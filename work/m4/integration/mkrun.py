# Usage: python mkrun.py -> writes run1/run.cmd (0.0.0.11 integration run, <= 4 min). Launch: sh runone.sh run1.
# Austin's own settings.txt (p1_uses "kbm", no settings_version) -> migrated to pad: pad 0 = P1, pad 1 = P2.
# -utsplit_quick=1 from the main menu, -utsplit_cursor=log (detect only), no Escape injection.
import os
def tap(key, pad=1, n=1): return ["utsplit.hold %d 100 %s" % (pad, key)] * n
P1 = lambda key, n=1: tap(key, 0, n)
P2 = lambda key, n=1: tap(key, 1, n)
C = ["utsplit.settings", "utsplit.players", "utsplit.mo", "utsplit.mo extras", "utsplit.cursor"]
C += P1("Start") + ["utsplit.shot"]                              # 01 pause page: Quick match first, Resume selected
C += P1("Down", 3) + P1("A") + ["utsplit.shot"]                  # 02 Match options page (top)
C += P1("B") + P1("Start")                                       # back, close (nothing changed)
C += ["utsplit.hold 1 800 A"] + P2("A") + ["utsplit.players", "utsplit.binds"]   # P2 joins (Guest); NextWeapon=RB
C += ["utsplit.aim", "utsplit.aimtest 2 0 0.5 400", "utsplit.aimtest 2 0 -0.5 400"]   # P2 pitch up / down
C += ["utsplit.aim", "utsplit.aimtest 2 0 0.5 400", "utsplit.aimtest 2 0 -0.5 400"]   # twice (dead camera)
C += ["utsplit.mo set health 50", "utsplit.mo extras", "utsplit.mo pawns", "utsplit.shot"]   # 03 health 50
C += ["utsplit.quick"]                                           # our travel: health must stay in force
C += ["utsplit.players", "utsplit.mo extras", "utsplit.mo pawns", "utsplit.shot", "utsplit.mo pawns"]   # 04 after travel
C += ["disconnect"]                                              # back to the main menu: extras stop
C += ["utsplit.mo extras"]
assert len(C) <= 192 and not any(',' in c for c in C)
exe = r"C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\Engine\Binaries\Win64"
line = ("cd /d " + exe + "\r\nstart \"\" UE4-Win64-Shipping.exe UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod "
        "-EpicPortal -windowed -ResX=1280 -ResY=720 -log -playoffline -utsplit_cursor=log -utsplit_quick=1 -utsplit_start=1 "
        "\"-utsplit_cmds=" + ",".join(C) + "\" -utsplit_cmddelay=12 -utsplit_cmdgap=3\r\n")
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "run1", "run.cmd")
os.makedirs(os.path.dirname(out), exist_ok=True)
open(out, "w", newline="").write(line)
print(out, len(C), "cmds")
