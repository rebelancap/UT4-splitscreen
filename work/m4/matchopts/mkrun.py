# Usage: python mkrun.py -> writes runA/B/C/run.cmd (0.0.0.10-mo match options round). Each run <= 4 min (Austin at the PC).
# Pads: Austin's settings.txt has p1_uses "pad" -> pad 0 = P1, pad 1 = P2. No Escape injection.
# runA: -utsplit_quick=1 (no -utsplit_map): quick match from the main menu to a random small DM map; P2 joins; P1 pause
#       page (Quick match row), Match options page, Change map list with subheaders, lower rows; pause-page Quick match.
# runB: DM-ASDF 4 bots: every extra through the page's apply path (utsplit.mo set = a page edit + leave), P2 respawn,
#       saved set / reload, power-ups off (one travel), extras re-applied after the travel.
# runC: CTF (team rows): mercy, overtime, CTF map list, console quick, then idle (stability) to ~4 min.
import os
def tap(key, pad=1, n=1): return ["utsplit.hold %d 100 %s" % (pad, key)] * n
P1 = lambda key, n=1: tap(key, 0, n)
P2 = lambda key, n=1: tap(key, 1, n)
mo = lambda k, v: "utsplit.mo set %s %s" % (k, v)

A = ["utsplit.mo"]
A += ["utsplit.hold 1 800 A"] + P2("A") + ["utsplit.players", "utsplit.shot"]           # 01 quick-match map, 2 views
A += P1("Start") + ["utsplit.shot"]                                                      # 02 pause: Quick match first, Resume selected
A += P1("Down", 3) + P1("A") + ["utsplit.shot"]                                          # 03 Match options top
A += P1("Down", 2) + P1("A") + ["utsplit.shot"]                                          # 04 map list with subheaders
A += P1("Down", 14) + ["utsplit.shot"]                                                   # 05 further down the list
A += P1("B") + P1("Down", 8) + ["utsplit.shot"]                                          # 06 middle rows
A += P1("Down", 10) + ["utsplit.shot"]                                                   # 07 lower rows
A += P1("Start")                                                                         # close: nothing changed
A += P1("Start") + P1("Up") + ["utsplit.shot"] + P1("A")                                 # 08 Quick match row selected -> A
A += ["utsplit.mo", "utsplit.shot", "utsplit.players"]                                   # 09 after the pause-page quick match

B = ["utsplit.hold 1 800 A"] + P2("A") + ["utsplit.players", "utsplit.mo extras", "utsplit.mo pawns"]
B += [mo("health", 50), mo("godmode", 2), mo("gravity", 2), mo("spawnprotection", 5), mo("infiniteammo", 1),
      mo("playerspeed", 150), mo("weaponstay", 0), mo("overtime", 0), mo("spawnweapons", 1), mo("selfdamage", 0),
      mo("falldamage", 0)]
B += ["utsplit.mo extras", "utsplit.mo pawns"]
B += P2("Start") + P2("Down", 3) + P2("A")                                               # P2 Suicide -> respawn
B += ["utsplit.players"] * 2 + ["utsplit.mo pawns", "utsplit.shot"]                      # 01 P2 respawned (health 50)
B += P1("Start") + P1("Down", 3) + P1("A") + P1("Down", 12) + ["utsplit.shot"] + P1("Start")   # 02 page rows with the new values
B += ["utsplit.mo saveset MO Test", mo("health", 0), mo("gravity", 0), "utsplit.mo extras", "utsplit.mo loadset MO Test",
      "utsplit.mo extras", "utsplit.mo pawns"]
B += [mo("powerups", 0)]                                                                 # on exit: one travel
B += ["utsplit.mo extras", "utsplit.mo pawns", "utsplit.shot"]                         # 03 after the travel
B += P1("Start") + P1("Up") + ["utsplit.shot"] + P1("A") + ["utsplit.mo", "utsplit.mo extras", "utsplit.shot"]  # 04 Quick match row; 05 after the pause-page quick match

C = [mo("game", "UTCTFGameMode")]                                                        # travel to a CTF map
C += [mo("mercy", 3), mo("overtime", 1), "utsplit.mo extras"]
C += P1("Start") + P1("Down", 4) + P1("A") + P1("Down", 2) + P1("A") + ["utsplit.shot"]  # 01 CTF map list (team: Switch team row)
C += P1("B") + P1("Down", 26) + ["utsplit.shot"] + P1("Start")                           # 02 team rows (mercy, overtime)
C += ["utsplit.quick", "utsplit.mo extras", "utsplit.shot"]                              # 03 console quick (CTF)
C += ["utsplit.mo extras", "utsplit.mo pawns", "utsplit.players"] * 6                    # idle (stability)

exe_dir = r"C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\Engine\Binaries\Win64"
def write(name, cmds, extra, gap):
    assert len(cmds) <= 192 and not any(',' in c for c in cmds) and all(len(c) < 160 for c in cmds), len(cmds)
    line = ("cd /d " + exe_dir + "\r\n"
            'start "" UE4-Win64-Shipping.exe UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal '
            "-windowed -ResX=1280 -ResY=720 -log -playoffline -utsplit_p1=pad " + extra + " -utsplit_start=1 "
            '"-utsplit_cmds=' + ",".join(cmds) + '" -utsplit_cmddelay=10 -utsplit_cmdgap=%d\r\n' % gap)
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), name, "run.cmd")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    open(out, "w", newline="").write(line)
    print(out, len(cmds), "cmds", len(line), "chars", "~%d s + loads" % (10 + len(cmds) * gap))
write("runA", A, "-utsplit_quick=1", 3)
write("runB", B, '"-utsplit_map=DM-ASDF?Game=DM?BotFill=5?TimeLimit=0?ForceRespawn=1"', 2)
write("runC", C, "-utsplit_map=last", 2)
