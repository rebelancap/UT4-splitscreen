# UT4-splitscreen changelog

Local splitscreen for Unreal Tournament 4: https://github.com/rebelancap/UT4-splitscreen

## 1.0.0 (first GitHub release, 2026-12-15)
First public release of UT4-splitscreen: everything below (dev builds 0.0.0.1 - 0.0.0.21). Install: unzip
`UT4-splitscreen\` from the zip into `<game>\UnrealTournament\Plugins\` (one release asset; the setup exe is not shipped).

## 0.0.0.21
- Weapon hand "Left" is labelled "(no effect in UT)": UT's weapon code re-centres a left-handed gun every frame; Right / Centre / Hidden work.
- **New name: UT4-splitscreen** (was UTSplit). The plugin folder is now `UnrealTournament\Plugins\UT4-splitscreen\` (`UT4-splitscreen.uplugin`, `UE4-UT4-splitscreen-Win64-Shipping.dll`); the setup exe and `install.ps1` remove the old `Plugins\UTSplit\` folder (two copies would both load).
- Settings and profiles move to `Saved\UT4-splitscreen\`: on the first launch the old `Saved\UTSplit\` is copied there once (log: "migrated Saved\UTSplit -> Saved\UT4-splitscreen"); the old folder is kept. The log is now `Saved\Logs\UT4-splitscreen.log` (engine log category `LogUT4Splitscreen`).
- Release files: `UT4-splitscreen-<version>-setup.exe`, `-windows-x86_64.zip` (folder `UT4-splitscreen\`), `-SHA256.txt`. Console commands (`utsplit.*`) and test switches (`-utsplit_*`) keep their names.
- **A player whose pad disconnects (players 2-4) is not stuck any more:** after 2 s without the pad their view says "Controller disconnected: press any button on a free pad"; any button on a pad nobody uses (or the same pad coming back) gives them control again (no join, no menu). New Splitscreen settings row "Lost pad: Wait for a pad / Remove after 30 s" (default Wait). Player 1 keeps "next Start or A takes over".
- **Thin borders between the views** (top/bottom, side by side, three and four players, following the actual layout). New Splitscreen settings row "View borders: Off / Thin / Thick" (default Thin).
- **F1 at UT's main menu opens the Splitscreen page** (F1 again closes it), so it works without a pad; arrows, Enter and Esc drive the page. The main-menu hint says "or press F1" while no pad is connected.
- Test drivers: `utsplit.xdisconnect <slot> [ms]` (a pad reads as unplugged), `utsplit.slatevk <vk> <0|1>` (a key through Slate, F1 = 112).
- **Per-player HUD and character:** the Profile page (pause menu > Profile) now has Weapon hand (Right / Left / Centre / Hidden), HUD size (50-150%), HUD opacity, Crosshair (one crosshair for every weapon, from UT's 22 stock ones), Crosshair size and colour, and Character (UT's 24 stock models). "UT's" on a row = whatever UT's own profile has. Players 2-4 finally get their own; Player 1 too on Guest or a profile (UT's own saved profile is never changed). The same rows are on Guest defaults (Splitscreen settings > Guest defaults) for new Guests and profiles. Saved in the profile file.
- **Rename...** on the Profile page (named profiles): the on-screen keyboard starts with the name; the file, the pad memory and the name in game follow. A name another profile has becomes "Name 2".

## 0.0.0.20
- **Aim assist level on the name:** Low shows "Player 1 +", Standard shows "Player 1 ++" (UT names cannot be coloured like Quake3e's). The corner mark (Player 1 on "UT's own") is a yellow "+" for Low and a green "++" for Standard.
- **More match options apply at once** instead of "when you leave": Bot skill (every bot in the match changes level right away), Force respawn, Respawn wait, Start with armor (from the next spawn), and in team games Balance teams and Team damage. Map, game type, instagib, weapons, game speed, big head and power-ups still restart the match.
- **Bot skill "Mixed":** each bot gets its own random level (Novice to Godlike); new bots too, and it stays for the next matches.
- **No "Max players" setting any more:** up to 4 players can always play (the game reads at most 4 pads). An old setting is ignored.
- Splitscreen settings in a match: the "Player 1 profile" row now works (Guest, your profiles or UT's own), as on the main-menu Splitscreen page.
- Test drivers: `utsplit.mo bots` (every bot's skill), `-utsplit_realpads=0` (ignore real pads; for agent runs beside another game).
- **One-file install:** `UTSplit-<version>-setup.exe` finds Unreal Tournament (Epic launcher, or the folder it is in) or asks for the game folder, and adds only `UnrealTournament\Plugins\UTSplit\` (with an `INSTALL-LOG.txt`). Run it again to Update or Remove; `/quiet`, `/uninstall`, `/dir=`. The release zip (`UTSplit\` folder + README.txt) is the manual alternative. Built by `scripts\package.ps1`.

## 0.0.0.19
- **A real second pad can join as Player 2:** in a match UE hands each pad to its own Slate "user", and UT only ever pointed user 0 (Player 1) at the game, so every button and stick of pads 2-4 was dropped before the plugin saw it (no "Player 2: hold A to join" hint, no join). Now users 1-3 are pointed at the game when a match starts and when players join/leave, and any pad event that still gets dropped is re-sent (logged as "slate: pad N ... did not reach the game").
- The log now gets one "pads: census" line at every match start: per controller slot connected or not, which player it is, vendor/product id (a Steam virtual pad shows as Valve 28DE), and whether Steam / the Steam overlay is running.
- **Aim assist is noticeable now:** it only worked on enemies within 1500 units and a very narrow cone, so most fights got nothing. Range 1500 -> 3000 units, target bubble 72 -> 100 units wide (about 1.4x wider at any distance), Standard slowdown x0.45 -> x0.40 and follow 0.60 -> 0.75 (Low unchanged). With `utsplit.aimlog 1` the log also says why there is no target ("nearest 3692 UU away", "12 deg off", "no line of sight", "flick", ...).
- Test drivers: `utsplit.slateaxis`, `utsplit.padcensus`, `utsplit.slatefocus`, `-utsplit_slatefocus=0`.
- **Player 1 has a profile like everyone else.** Default is Guest ("Player 1"); pick one of your profiles, or "UT's own (<your UT name>)" for the old behaviour (UT's name and binds). Pause menu "Profile" row, or "Player 1 profile" on the main-menu Splitscreen page. The choice is remembered; your old Player 1 aim settings (aim assist etc.) carry over to the Guest.
- On Guest or a profile, Player 1 gets the full **Player Settings** page (crouch, field of view, auto switch, deadzones) and the **Buttons** page, and the name shown in game is the profile's. UT's own saved profile is never changed by it.
- "Controls" is now called **Player Settings** in every menu ("Player 1 settings" on the main-menu page).
- Aim assist "+" now goes on the player's name (as in Quake3e) instead of the corner of the view; the corner "+" is only left for Player 1 on "UT's own" or on a LAN client.
- Guest is the Player 1 default only with a pad; a keyboard + mouse Player 1 keeps "UT's own" (Epic name, field of view, binds) until a profile is picked. When UT saves its profile while Player 1 is a Guest or a profile, UT's own name (not "Player 1") is what gets saved.

## 0.0.0.18
- Auto-start only on the pre-match screen: a match that was already running when first seen no longer gets a "Match starts in..." countdown or a forced ready-up on its end-of-match screen (one countdown per match, never after it ends).
- A pad press that makes that pad Player 1 (first Start / A) now reaches the game and is released under the same player, so no button stays stuck down on the pad's old id.
- Until a pad is Player 1, the pad that would drive Player 1 is kept from the game for its sticks and triggers as well as its buttons (checked first now, and logged as "swallowed: no player").

## 0.0.0.17
- **Your pad is Player 1:** with "Player 1 uses: Gamepad", the first pad to press **Start or A** becomes Player 1 (a note says "Player 1: controller N"), whichever slot Windows/Steam gave it. Other pads still join with hold A. If Player 1's pad disconnects, the next pad to press Start takes over. New Splitscreen settings row "Player 1 pad" (First to press Start, or a fixed Controller 1-4). Until then the hint reads "Press Start to play as Player 1".
- **Splitscreen page at UT's main menu works with a pad now:** UT's menu swallowed every pad button before the plugin saw it; the plugin now reads the pads itself there (only while UT is the active window). Start opens the page, d-pad/stick/A/B drive it, and while it is open UT's menu behind it no longer reacts to the pad.
- Other players' menus no longer show Player 1's rows (Quick match, Match options, Splitscreen settings) at all; the confusing greyed "Game menu ... Player 1 uses Esc" row is gone. Notes now also show while a menu is open.
- **Matches start by themselves:** a match this PC hosts (Quick match, Start match, UT's own "Start LAN match", after a match-options restart) shows "Match starts in 5..." and then starts; nobody presses Enter, and UT's pre-match screen no longer pauses the game. New Splitscreen settings row "Auto-start match: 5 s / 10 s / Off" (default 5 s). On a LAN client the host decides. `-utsplit_start=0` turns it off for a run.
- Pad cursor in UT's menus follows Player 1's pad (was always slot 0). Test drivers: `utsplit.xkey`, `utsplit.xaxis`, `utsplit.xclear`, `utsplit.xstate`, `utsplit.injectaxis`, `utsplit.slatekey`, `-utsplit_p1pad=`.

## 0.0.0.16
- Game volume reworked so it can never fade to silence: the plugin no longer reads the engine's volume back; every frame it writes Game volume x (UT window in front ? 1.0 : the engine's background volume, 0 by default). 100 % in front = exactly UT's own volume; a setting change applies at once; with Splitscreen disabled nothing is hooked or written. Test switch `-utsplit_volfront=1` (treat the window as in front). Run evidence: STATUS / `work/m5/SHOTS.txt` run3, run3b.

## 0.0.0.15
- Game volume fix: 0.0.0.14 scaled the volume again on every engine message pump that had not reset it, so the game went silent within a second of starting. Now it scales only after the engine has written its own value (startup, loading) and applies a menu change at once.

## 0.0.0.14
- **Game volume** (Splitscreen settings, first row): 0-150 % in steps of 10, **default 50 %** (UT4 was too loud). Changes the loudness of the whole game at once and is saved in `settings.txt` (`game_volume`); 100 % = UT's own volume. UT's own audio settings are not changed; the game still goes quiet in the background as before. Console: `utsplit.volume [0..150]` (this run only).

## 0.0.0.13
- Review fixes for 0.0.0.12 (no new features): the left stick of a pad without a player moves the main-menu Splitscreen page (and no longer also UT's menu behind it); the main-menu page is not drawn if UT's HUD defaults are missing (was a memory read past our stand-in); the "Start match" row at the main menu no longer uses a finished match's options.

## 0.0.0.12
- **Splitscreen menu at UT's main menu:** Start (or Back+Start) on pad 0 opens a "Splitscreen" page over UT's menu: Quick match (random map), Start match (shows the map / game type it will use), Match options (edits the options of the next match: "Not in a game: they apply to the next one."), Splitscreen settings, Player 1 controls, Profiles (create / delete names before friends join), Close. B closes. With P1 on keyboard + mouse any pad opens it. A pad touched at the main menu shows "Player N: joins in the match (hold A when the game starts)".
- **Back+Start = your menu** (like our other games): opens that player's menu at once; Player 2-4 still leave by holding it 2 s (a "Keep holding Back+Start to leave" note shows). UT's own pause menu no longer opens from a pad (0.0.0.11 swallowed Start's press but passed its release, and UT opens its menu on the release). Back alone still shows the scoreboard; it closes when Start joins it. Keyboard Esc still opens UT's menu.
- Start hint: the first time each pad player spawns, a 5 s note "Start: your menu | Back+Start: your menu (hold 2 s to leave)" (off with Join hint Off).
- UT4UU login: no code change; use UT4UU's own "Toggle Default" in its login dialog (STATUS).
- Test drivers: `-utsplit_menu=1` (opens the main-menu page), `utsplit.menu`, `utsplit.shot showui`, `utsplit.cursormenus`.

## 0.0.0.11
- Pad look up/down was inverted with Invert off (the engine hands the right stick's Y to the game negated; 0.0.0.9 did not undo that). Fixed: stick up looks up. **If you turned Invert on to fix 0.0.0.9, turn it off again** (Controls or Profile page; Guest defaults too).
- Shoulder buttons: RB = next weapon, LB = previous weapon for pad players (UT's own pad layout has them the other way round). Applies to players without their own button table, to "Reset buttons", and to P1 on a pad (live only; your UT profile is not changed). A saved custom table is kept.
- "Player 1 uses" now defaults to **Gamepad**: pad 0 is Player 1 (Start opens Player 1's menu with Match options and Splitscreen settings), keyboard + mouse still drive Player 1 too, pads 1-3 join as Player 2-4. A settings.txt from 0.0.0.9 or older (it always stored the old default) is switched to Gamepad once; a keyboard-only player sets "Player 1 uses: Keyboard + mouse" again (next launch) or launches with `-utsplit_p1=kbm`.
- Pad cursor for UT's own menus (main menu, lobby, Esc menu, end-of-match map vote): with P1 on a pad, P1's right stick moves the mouse cursor, A or RT = left click, LT = right click, B = Esc. Only while UT's game window is the active window and one of UT's menus is open; never in a match without a menu. New row "Cursor speed" (50-200 %, default 100 %) in Splitscreen settings. `-utsplit_cursor=0` turns it off, `-utsplit_cursor=post` uses window messages instead of SendInput.
- With "Player 1 uses: Keyboard + mouse", the lowest joined pad player's menu shows "Match options (host)" and "Splitscreen settings (host)" (P1 has no pad menu then).
- Test drivers: `-utsplit_menucmds=` / `-utsplit_menucmddelay=` / `-utsplit_menucmdgap=` (commands in the main menu), `utsplit.cursor`, `utsplit.cursortest`, `utsplit.cursorbtn`, `utsplit.cursorto`; `utsplit.aimtest` takes the physical stick (+y = up); `utsplit.aim` logs pawn locations.
- Quick match (random map): the first row on P1's pause page and on Match options, the console `utsplit.quick` and `-utsplit_quick=1` (from the main menu: a random small DM map with bots). It picks a random map of the current game type (Small maps when 2+ players are in, never the current map), keeps the current options and restarts at once.
- Match options parity with Quake 3 / AQtion: Weapons (Default / Random / one weapon only), Player weapons at spawn (All weapons), Infinite ammo, Player health (10-199), Self-damage, Falling damage, God mode (all / one player), Spawn protection, Power-ups (UDamage, Berserk, Invisibility, Jump boots off), Weapon stay, Low gravity, Player speed, Mercy rule (team games), Overtime. All saved in the last-used options and in saved sets; table in DESIGN §6.6.
- Change map list grouped under "Small / Medium / Large / Other maps" (from the maps' recommended player counts; maps without counts are Other).
- Merge of the input fixes (0.0.0.10) and the match options round (0.0.0.10-mo). Quick match is the first row of the host's pause page (P1, or the "(host)" pad player when P1 uses keyboard + mouse); Start still opens on the row below it. Pad cursor fixes: a held A/RT/LT is always released when the cursor stops (also after UT lost focus), and a click is skipped when the Windows cursor is outside UT's game window.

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
