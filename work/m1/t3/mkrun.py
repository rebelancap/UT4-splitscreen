# Usage: python mkrun.py <rundir> [dm|tdm]. Writes <rundir>/run.cmd: windowed 2-player match with scripted overlay key presses (M1 T3).
import os, sys
K = "utsplit.okey 2 "
cmds_dm = [
 "utsplit.shot",                                   # baseline: both playing
 K + "Gamepad_Special_Right 2",                    # open P2
 "utsplit.shot",                                   # A pause page, Resume selected
 K + "Gamepad_DPad_Down 2",                        # -> Suicide (skips disabled rows)
 "utsplit.shot",                                   # B Suicide selected + help
 K + "Gamepad_DPad_Down 2",                        # -> Leave game
 K + "Gamepad_FaceButton_Bottom 2",                # confirm page
 "utsplit.shot",                                   # C Leave confirm, Cancel selected
 K + "Gamepad_DPad_Down 2",
 "utsplit.shot",                                   # D Leave game selected
 K + "Gamepad_FaceButton_Right 2",                 # back
 "utsplit.note 2 8 Note: replaces the footer",
 "utsplit.shot",                                   # E back on pause page, note in footer
 "utsplit.oaxis 2 Gamepad_LeftY 0.9",              # stick up held 2 s -> repeat 400/100 ms
 "utsplit.oaxis 2 Gamepad_LeftY 0",
 K + "Gamepad_Special_Right 2",                    # close
 "utsplit.hint 1 Player 3: hold A to join",
 "utsplit.note 2 5 Saved",
 "utsplit.shot",                                   # F menus closed: hint in P1 cell, note plate in P2 cell
 "utsplit.hint 1",
 "utsplit.opage 2 test",
 K + "Gamepad_DPad_Right 2",
 K + "Gamepad_DPad_Down 2",
 K + "Gamepad_DPad_Left 2",
 "utsplit.shot",                                   # G test page: choice Low, slider 0.95
 K + "Gamepad_FaceButton_Right 2",
 K + "Gamepad_FaceButton_Right 2",                 # closes
 "utsplit.okey 1 Gamepad_Special_Right 2",         # P1 menu
 "utsplit.shot",                                   # H P1 page
 "utsplit.okey 1 Gamepad_DPad_Up 2",               # wrap to End game
 "utsplit.okey 1 Gamepad_FaceButton_Bottom 2",
 "utsplit.shot",                                   # I End confirm
 "utsplit.okey 1 Gamepad_FaceButton_Right 2",
 "utsplit.okey 1 Gamepad_Special_Right 2",         # close P1
 K + "Gamepad_Special_Right 2",
 K + "Gamepad_DPad_Up 2",                          # wrap -> Leave game
 K + "Gamepad_DPad_Up 2",                          # -> Suicide
 K + "Gamepad_FaceButton_Bottom 2",                # suicide + close
 K + "Gamepad_Special_Right 2",
 K + "Gamepad_DPad_Up 2",                          # wrap -> Leave game
 K + "Gamepad_FaceButton_Bottom 2",
 K + "Gamepad_DPad_Down 2",
 K + "Gamepad_FaceButton_Bottom 2",                # RequestLeave stub
 "utsplit.shot",                                   # J closed after leave
 "utsplit.okey 3 Gamepad_Special_Right 2",         # no player 3 -> passed
 "utsplit.okey 2 Gamepad_FaceButton_Bottom 2",     # menu closed -> passed
]
cmds_tdm = [
 K + "Gamepad_Special_Right 2",
 "utsplit.shot",                                   # TDM page: Switch team first, Spectate disabled
 K + "Gamepad_FaceButton_Bottom 2",                # Switch team
 "utsplit.shot",                                   # note "Switching team"
 K + "Gamepad_Special_Right 2",
 "utsplit.shot",
 "utsplit.okey 3 Gamepad_Special_Right 2",
]
mode = sys.argv[2] if len(sys.argv) > 2 else "dm"
cmds = cmds_tdm if mode == "tdm" else cmds_dm
game = "/Script/UnrealTournament.UTTeamDMGameMode" if mode == "tdm" else "DM"
assert len(cmds) <= 64 and not any(',' in c for c in cmds)
exe_dir = r"C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament\Engine\Binaries\Win64"
line = ("cd /d " + exe_dir + "\r\n"
        'start "" UE4-Win64-Shipping.exe UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal '
        "-windowed -ResX=1600 -ResY=900 -log -utsplit=2 -utsplit_start=1 "
        '"-utsplit_map=DM-Chill?Game=' + game + '?BotFill=4?TimeLimit=0?ForceRespawn=1" '
        '"-utsplit_cmds=' + ",".join(cmds) + '" -utsplit_cmddelay=15 -utsplit_cmdgap=2\r\n')
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), sys.argv[1] if len(sys.argv) > 1 else "run1", "run.cmd")
os.makedirs(os.path.dirname(out), exist_ok=True)
open(out, "w", newline="").write(line)
print(out, len(line), len(cmds))
