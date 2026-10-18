## 0.0.0.2
- Pads: with `-utsplit` the plugin sets `bOffsetPlayerGamepadIds` on the GameMapsSettings default object (no ini edit): keyboard/mouse = P1, pad 0 = P2, ... `-utsplit_p1=pad` turns it off (pad 0 = P1). Extra players are named "Player 2".."Player 4" (`-utsplit_names=a,b,c`).
- Agent runs: `-utsplit_start=1` closes the pre-match menu (it pauses standalone games), readies every local player and spawns late joiners; `-utsplit_cmds=c1,c2,...` runs console commands after the match starts.

## 0.0.0.1
- S1 spike: first UTSplit plugin (header-free DLL + funchook). `-utsplit=2` adds a 2nd local player via CreateLocalPlayer once a match is up; `-utsplit_map=<URL>` opens a match from the menu (shipping ignores command-line maps); `-utsplit_shot=1` takes engine screenshots; console `utsplit.add/remove/shot`.

## 0.0.0.0
- Investigation: route = native plugin (REA + research in work/), Q3e UX reference in docs/.
