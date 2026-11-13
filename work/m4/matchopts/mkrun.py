# Usage: python mkrun.py -> writes run<N>/run.cmd (0.0.0.10-mo match options round).
# run1: -utsplit_quick=1 (no -utsplit_map): quick match from the main menu to a random small DM map; P2 joins; P1 pause
#       page (Quick match row), Match options page, map list with subheaders, rows; extras applied through the page's
#       apply path (utsplit.mo set = a page edit + leave), saved set, power-ups off (one travel), CTF map list,
#       pause-page Quick match, console quick, idle past 5 min.
# Pads: Austin's settings.txt has p1_uses "pad" -> pad 0 = P1, pad 1 = P2.
import os
def tap(key, pad=1, n=1): return ["utsplit.hold %d 100 %s" % (pad, key)] * n
P1 = lambda key, n=1: tap(key, 0, n)
P2 = lambda key, n=1: tap(key, 1, n)
mo = lambda k, v: "utsplit.mo set %s %s" % (k, v)

C = ["utsplit.mo", "utsplit.mo extras"]
C += ["utsplit.hold 1 800 A"] + P2("A") + ["utsplit.players"]                      # P2 joins (picker -> Guest)
C += ["utsplit.shot"]                                                              # 01 quick-match map, 2 views
C += P1("Start") + ["utsplit.shot"]                                                # 02 P1 pause: Quick match first, Resume selected
C += P1("Down", 3) + P1("A") + ["utsplit.shot"]                                    # 03 Match options top (Quick match row)
C += P1("Down", 2) + P1("A") + ["utsplit.shot"]                                    # 04 Change map list with subheaders
C += P1("Down", 12) + ["utsplit.shot"]                                             # 05 list further down
C += P1("B") + P1("Down", 8) + ["utsplit.shot"]                                    # 06 Weapons / spawn weapons / ammo rows
C += P1("Down", 9) + ["utsplit.shot"]                                              # 07 spawn protection / power-ups / gravity
C += P1("Down", 8) + ["utsplit.shot"]                                              # 08 lower rows (mercy greyed, overtime)
C += P1("Start")                                                                   # close: nothing changed
C += ["utsplit.mo extras", "utsplit.mo pawns"]
C += [mo("health", 50), mo("godmode", 2), mo("gravity", 2), mo("spawnprotection", 5), mo("infiniteammo", 1),
      mo("playerspeed", 150), mo("weaponstay", 0), mo("overtime", 0), mo("spawnweapons", 1), mo("selfdamage", 0),
      mo("falldamage", 0)]
C += ["utsplit.mo extras", "utsplit.mo pawns"]
C += P2("Start") + P2("Down", 3) + P2("A")                                         # P2 Suicide -> respawn with health 50
C += ["utsplit.players"] * 3 + ["utsplit.mo pawns", "utsplit.shot"]                # 09 P2 respawned (HUD 50), P1 god
C += ["utsplit.mo saveset MO Test", mo("health", 0), mo("gravity", 0), "utsplit.mo extras", "utsplit.mo loadset MO Test",
      "utsplit.mo extras"]
C += P1("Start") + P1("Down", 3) + P1("A") + P1("Down", 13) + ["utsplit.shot"] + P1("Start")   # 10 page after the set (health 50)
C += [mo("powerups", 0)]                                                           # on exit: one travel
C += ["utsplit.mo extras", "utsplit.mo pawns", "utsplit.shot"]                     # 11 after the travel: extras re-applied
C += [mo("game", "UTCTFGameMode")]                                                 # travel to a CTF map
C += ["utsplit.mo extras"] + P1("Start") + P1("Down", 4) + P1("A") + P1("Down", 2) + P1("A") + ["utsplit.shot"]  # 12 CTF list (team: Switch team row)
C += P1("B") + P1("Start")
C += [mo("mercy", 3), "utsplit.mo extras"]
C += P1("Start") + P1("Up") + P1("A")                                              # pause-page Quick match (CTF: random CTF map)
C += ["utsplit.mo extras", "utsplit.shot", "utsplit.quick"]                        # 13 after pause quick; console quick
C += ["utsplit.mo extras", "utsplit.mo pawns", "utsplit.players"] * 12             # idle

exe_dir = r"C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\Engine\Binaries\Win64"
def write(name, cmds, extra, gap):
    assert len(cmds) <= 192 and not any(',' in c for c in cmds) and all(len(c) < 160 for c in cmds), len(cmds)
    line = ("cd /d " + exe_dir + "\r\n"
            'start "" UE4-Win64-Shipping.exe UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal '
            "-windowed -ResX=1280 -ResY=720 -log -playoffline " + extra + " -utsplit_start=1 "
            '"-utsplit_cmds=' + ",".join(cmds) + '" -utsplit_cmddelay=15 -utsplit_cmdgap=%d\r\n' % gap)
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), name, "run.cmd")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    open(out, "w", newline="").write(line)
    print(out, len(cmds), "cmds", len(line), "chars", "~%d s" % (15 + len(cmds) * gap))
write("run1", C, "-utsplit_quick=1", 3)
