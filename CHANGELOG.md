## 0.0.0.10-mo
- Quick match (random map): the first row on P1's pause page and on Match options, the console `utsplit.quick` and `-utsplit_quick=1` (from the main menu: a random small DM map with bots). It picks a random map of the current game type (Small maps when 2+ players are in, never the current map), keeps the current options and restarts at once.
- Match options parity with Quake 3 / AQtion: Weapons (Default / Random / one weapon only), Player weapons at spawn (All weapons), Infinite ammo, Player health (10-199), Self-damage, Falling damage, God mode (all / one player), Spawn protection, Power-ups (UDamage, Berserk, Invisibility, Jump boots off), Weapon stay, Low gravity, Player speed, Mercy rule (team games), Overtime. All saved in the last-used options and in saved sets; table in DESIGN §6.6.
- Change map list grouped under "Small / Medium / Large / Other maps" (from the maps' recommended player counts; maps without counts are Other).

## 0.0.0.9
- On by default: the installed plugin works with no `-utsplit` switch (hold A on a pad joins). `-utsplit=0` turns it off for one run; Splitscreen settings "Splitscreen: Disabled (next launch)" turns it off for good (`-utsplit=1` brings it back). Keyboard and mouse are never touched.
- Pads aim with our own right-stick model (P2..P4, and P1 with "Player 1 uses: Gamepad"): look speed 320 / 200 deg/s, radial inner (15 %) and outer (95 %) deadzone, aim curve (Linear / Standard / Dynamic / Custom), turn boost 1.5x over 250 ms at full stick, zoom sensitivity, optional smoothing. UT's weapon wheel / comms / drop menus still get the right stick. Old profiles: look sensitivity becomes yaw 320x / pitch 200x it.
- Aim assist (pads, local matches only, off by default): Off / Low / Standard per player; slows the stick near a visible enemy and follows it a little while you move; a green/yellow "+" shows in your view and after your name. Host switch "Allow aim assist (local games)" (default On; `-utsplit_aimassist=0`).
- Controls page in the reference order (look speeds, invert, curve, exponent, boost, ramp, zoom, smoothing, aim assist, deadzones, crouch, FOV, auto switch, buttons, reset); Splitscreen settings gained "Menu size" (0.50x-1.50x) and the two rows above. P1 on a pad gets a Controls page with the aim rows (saved in `profiles\_p1.txt`).
- LAN (M3.3): as a LAN **client** (you joined someone's listen server), hold A on a free pad still joins with the same picker/profiles/menus; the player joins the server as its own player (engine split-join on your connection) with its profile name. Leave game / Back+Start removes only that player; hold A rejoins. Suicide / Switch team from the pause page work over the network. Match options are greyed "host only" on a client.
- As a LAN **host** (listen server), extra local players now get past UT's login check (they were refused without `?VersionCheck=1`); Match options stay usable for the host and a restart moves the connected clients with it (server travel) instead of dropping them; the host keeps at least 10 player slots so split players fit (UT's BotFill also capped logins).
- Host with UTSplit: a client's leaving split player is removed from the server at once; on a host without UTSplit it stays as an idle player until the next map (engine limitation) and a client can make at most 5 split joins per map.
- Test switches: `-utsplit_logname=<file>` (own log name per instance), `-utsplit_splitid=own`, `utsplit.net`, `utsplit.mo travel`; a `-nullrhi` instance hides its HUD.
- Merge of M3 part A (aim) and part B (LAN). Aim assist reads the net mode from the LAN module (one reader). Fixes: a name with the aim-assist " +" stays within UT's 20 characters; a client leave no longer reads the removed PC; queued server leaves are dropped on logout/travel; the listen host's player cap and client names are re-checked after travel; Suicide/Switch team/ready log loudly if their export is missing.

## 0.0.0.7
- M2 integration: match options, Splitscreen settings and Controls/Button bindings in one build; one overlay page API (settings page id 120, controls 130..133); one scripted-command limit (192).
- Match options (M2 T1): P1's pause page -> "Match options" (P2..P4: greyed "host only"; local games only). Map (list of the game type's maps, "(now)"/"(next)"), Game type (DM, TDM, CTF, Duel, Duel Showdown, Showdown, Blitz), Time limit, Goal score, Bots, Bot skill, Force respawn, Respawn wait, Start with armor, Balance teams / Team damage (team games), Instagib, Weapon arena, Game speed, Big head, Reset to defaults, Select / Save / Delete match settings (`Saved\UTSplit\matchsets\`).
- Leaving the page with changes restarts once (`open <map>?Game=...?Mutator=...`); an "On leaving: ..." line says what will happen. Time limit, Goal score (DM/TDM/Duel) and Bots apply at once. Last used options: `Saved\UTSplit\matchopts.txt` (`-utsplit_map=last`). Joined players stay through the restart and `-utsplit_start=1` readies them again.
- P1's pause page "Splitscreen settings": Two players (Top / bottom or Side by side, re-lays at once), Three players (wide view on top/bottom), Join button, Join by (Press / Hold 0.3-1.5 s), Join hint, Max players, Player 1 uses (next launch), Guest defaults; saved in `Saved\UTSplit\settings.txt` (command-line switches override it; new `-utsplit_layout2=stack|side`, `-utsplit_layout3=top|bottom`).
- P2..P4 "Controls": look sensitivity, invert, inner deadzone, Crouch hold/toggle, FOV, auto switch, Reset; "Button bindings": pick an action, press a pad button (swaps; Start cancels), Reset buttons. Applies to that player only and saves `bind` lines in the profile; Guest defaults edit `_guest.txt`. Start at UT's main menu now goes to UT (no overlay there).

## 0.0.0.5
- Profiles v1 (M1 T4). Holding A now opens "Player N - who's playing?" (drawn in P1's view, bottom half when P1 is alone): Guest, saved profiles (in use: greyed "(player N)"), "New profile..." with a 5x10 on-screen keyboard (A type, X delete, Y space, L3 shift, Start done, B cancel). The pad's last profile is preselected; B/Start cancels the join. Profiles are text files in `Documents\UnrealTournament\Saved\UTSplit\profiles\` (`_guest.txt` = guest defaults, `_padlast.txt`).
- Pause page "Profile: <name>" -> Switch profile, Keep my settings as a profile / Save as new profile, Delete a profile, Invert look, Field of view (80-120), Look sensitivity, Auto weapon switch. Edits apply at once and named profiles autosave after 1 s.
- P2..P4 get their own copy of P1's UT profile (keybinds, weapons, HUD) and can no longer save over `user_profile_2.local`.

## 0.0.0.4
- M1 integration: join/leave (T1+T2) and the per-player overlay (T3) in one build. Start on a joined pad opens that player's own pause page in its own view (P1's pad too in `-utsplit_p1=pad` mode; Esc still opens UT's menu). "Leave game" really removes the player; join/leave notes and the "hold A to join" hint draw in the views. Back+Start still leaves with the menu open. While a menu is open the pawn sees a centred stick and no new presses. Dev test page only via `utsplit.opage <slot> dev`; S2 diagnostic ShowMenu/ReadyToStartMatch hooks removed.

## 0.0.0.3
- Join/leave (M1 T1+T2): with `-utsplit=1` (or more), holding A for 0.7 s on a pad with no player adds a player in the lowest free slot as Guest "Player N". Holding Back+Start for 2 s removes that player (P1 can't leave this way). Start on P2..P4 no longer opens UT's menu. Options: `-utsplit_joinhold=`, `-utsplit_joinbutton=`, `-utsplit_leavehold=`, `-utsplit_max=`, `-utsplit_joinhint=0|1|2`.
- Test commands: `utsplit.key/inject <pad> <Key> <0|1>`, `utsplit.hold <pad> <ms> <Key[+Key]>`, `utsplit.axis`, `utsplit.players`.

## 0.0.0.3-overlay (branch m1-overlay, M1 T3; merged into 0.0.0.4)
- Per-player overlay menu drawn in each player's own view (AUTHUD::PostRender hook). Start on a player's pad opens a "Player N" pause page with Resume, Switch team (team games), Suicide, Leave game (P2+, with a confirm page; the actual removal is still a stub) and End game (P1, with a confirm page). Profile, Controls, Splitscreen and Match options rows say "coming soon". Also adds transient notes, a join-hint plate, and the `utsplit.okey/oaxis/note/hint/opage` test commands.

## 0.0.0.2
- Pads: with `-utsplit` the plugin sets `bOffsetPlayerGamepadIds` on the GameMapsSettings default object (no ini edit): keyboard/mouse = P1, pad 0 = P2, ... `-utsplit_p1=pad` turns it off (pad 0 = P1). Extra players are named "Player 2".."Player 4" (`-utsplit_names=a,b,c`).
- Agent runs: `-utsplit_start=1` closes the pre-match menu (it pauses standalone games), readies every local player and spawns late joiners; `-utsplit_cmds=c1,c2,...` runs console commands after the match starts.

## 0.0.0.1
- S1 spike: first UTSplit plugin (header-free DLL + funchook). `-utsplit=2` adds a 2nd local player via CreateLocalPlayer once a match is up; `-utsplit_map=<URL>` opens a match from the menu (shipping ignores command-line maps); `-utsplit_shot=1` takes engine screenshots; console `utsplit.add/remove/shot`.

## 0.0.0.0
- Investigation: route = native plugin (REA + research in work/), Q3e UX reference in docs/.
