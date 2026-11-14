# STATUS

## Current state

**M1, M2 and M3 are complete on `main` (build 0.0.0.9, installed in `Plugins\UTSplit`).** The plugin is **on by
default**: a plain launch behaves like vanilla UT until a pad is used; hold A on a free pad in a match to join (picker:
Guest / profiles / New profile with on-screen keyboard). `-utsplit=0` turns it off for a run, Splitscreen settings
"Splitscreen: Disabled (next launch)" for good. Start opens that player's own menu in its own view (Resume, Switch team,
Controls, Profile, Splitscreen settings (P1), Match options (P1), Suicide, Leave / End game). M2: match options (one
restart via `open`), layouts, Controls / Button bindings, profiles, leave/rejoin. **M3 aim:** pad players aim with our
own right-stick model (320/200 deg/s, radial deadzones, Linear/Standard/Dynamic/Custom curve, turn boost, zoom
sensitivity, smoothing) and optional per-player **aim assist** Off/Low/Standard (local games only, host switch "Allow aim
assist", "+" marker in the view and after the name); Splitscreen settings has Menu size and Allow aim assist. **M3 LAN:**
on a LAN **client** (joined someone's listen server) hold A still joins: the extra player joins the server as its own
player (engine split-join), with its name, own view, Suicide / Switch team over the network, leave/rejoin; as a LAN
**host** (listen server) local players pass UT's login check, Match options use ServerTravel so clients follow, and the
player cap is kept >= 10. Both halves run in one build since this round (net mode has one reader, `Net_Mode()`).

**Known problem:** "GameThread timed out waiting for RenderThread after 30 s" (engine fatal) seen in M2 runs; not seen
in any M3 run (M3A five runs, LAN four, this round three). Next steps 3.

## Last round (m4-matchopts)

Match options round 0.0.0.10-mo (2026-11-13, executor, branch `m4-matchopts` in `build/wt-mo`; not merged). Austin's
request after his first test: all Quake 3 / AQtion match options UT can do, a quick match on a random map, small maps easy
to find.

- **Quick match (random map):** first row of P1's pause page (the menu still opens on the row below) and of Match options;
  console `utsplit.quick`; `-utsplit_quick=1` (from the main menu: a random small DM map). Random map of the current game
  type, Small maps first when 2+ players are in (or from the menu), never the current map; current options kept.
- **New rows** (DESIGN §6.6 has the levers and the parity table): Weapons (Default / Random / one weapon only), Player
  weapons at spawn (All weapons), Infinite ammo, Player health, Self-damage, Falling damage, God mode, Spawn protection,
  Power-ups, Weapon stay, Low gravity, Player speed, Mercy rule (team), Overtime. They have no URL option: the plugin keeps
  them in force on every match world once the page / a quick match / `-utsplit_map=last` applied them; saved in
  matchopts.txt and the sets.
- **Map sizes:** maps grouped Small / Medium / Large / Other by the level summary's player counts (asset registry tags read
  header-free); 6 / 10 = UT's defaults = "Other (no size set)" for 68 of Austin's 129 maps (Epic's Duel maps count as
  Small).
- **Verified** (`work/m4/matchopts/SHOTS.txt`, runA-C): quick match from the menu, the pause page and the console (random
  small maps, current excluded); the map list with headers; every new row applied with log proof (health 50 on every
  spawn, god mode P1, gravity -2154 -> -1077, spawn protection 5, infinite ammo, speed 1.5, weapon stay off, overtime,
  9 spawn weapons, self damage zeroed, UDamage removed, mercy 3); saved set + reload; `-utsplit_map=last` with the extras;
  two ~4 min runs with 3 travels each, no crash. Two crashes found and fixed on the way (menu game mode read; a log
  format bug).
- **Not verified:** falling damage (no fall happened), real pads, LAN host with the new rows, Overtime / Mercy actually
  ending a match.
- Merge notes: overlay.cpp (+include, `A_Quick`, first pause row for P1, Start opens on row 1) and UTSplit.cpp (one line
  `MatchOpts_PrepareHooks(gHooks)` after `MatchOpts_Init()`) are the only edits outside matchopts.*.

## Last round

M3 integration (2026-10-31, Opus executor, on `main`): merged `m3-lan` into `main` as **0.0.0.9** (merge commit
18c21d2), review fixes, one integration run set.

- **Merge:** conflicts in build.ps1 (compiles aim.cpp and net.cpp), UTSplit.cpp (both includes; Exec bridge = kinject +
  `Net_Exec || ... || Aim_Exec`; init order Profiles -> Net_Init -> ... -> Settings/Net hooks -> Aim_Init), DESIGN §1.5
  (both offset tables; main's verified `PlayerInput` row kept), CHANGELOG (one `## 0.0.0.9`), STATUS (rewritten).
  overlay.cpp / players.cpp auto-merged; Suicide / Switch team go through net.cpp (`_Implementation` standalone/host,
  RPC on a client). aim.cpp now reads `Net_Mode()` (its own `GetNetMode` call did not mask the enum byte; one reader).
- **Fixes (review findings):** `ComposeName` cuts the base name to 18 chars when " +" is appended (UT clamps at 20;
  matches what `ValidatePlayerName` remembers). net.cpp: client leave decides `IsRemotePC` before `RemoveLocalPlayer`
  (no read of a destroyed PC); queued server leaves are dropped in `Logout` and on world change; the listen host's
  `MaxPlayers >= 10` check runs every tick (offsets cached) instead of once per world pointer; client P2-P4 names are
  re-sent after a world or server-connection change; the RPC helpers log "NOT CALLED: export missing" instead of doing
  nothing silently (they never depended on `gReady`: each export resolves on its own). P1's name on a LAN client is
  intentionally not pushed (UT's own login name; commented).
- **Verified by run** (`work/m3/integration/SHOTS.txt`): run1 (7.6 min, no crash): P2 + P3 join by hold A as Guest; P2
  sweep 101.3 deg/s, rotation +100.41; Controls aim rows (shot02/03); P1 Splitscreen settings Menu size and Allow aim
  assist rows (shot04/05); aim assist marker "+" and "Player 2 +"; P2 **Suicide** (pawn gone, respawn, score -1); P2
  Leave game and rejoin. run3: assist factor down to 0.53 near a visible bot (74 frames). run2 (plain launch, no
  `-utsplit*` switch except test drivers): "default (installed = on)", `net mode -1 -> 0 (standalone)`, P2 **Switch
  team** in TDM (Blue -> Red). net init "ready; offsets ok" in every run, no mismatch.
- **Not verified this round:** LAN after the merge (the m3-lan run4 evidence stands; the net.cpp fixes touch the
  client-leave, server-leave, cap and name paths and were not run over LAN), real pads.
- **M3 aim (0.0.0.8, earlier today):** `aim.cpp` - InputAxis hook centres the right stick for pad players, the viewport
  Tick applies the model per frame via `AddYawInput/AddPitchInput`; assist via PlayerArray + `LineOfSightTo`. Verified
  curves/boost/zoom/assist/host switch/plain launch (`work/m3/aim/SHOTS.txt`). Not verified: real pads, weapon-wheel
  pass-through, `-utsplit_aimassist=0`, "Splitscreen: Disabled" across a relaunch, P1-on-pad Controls page.
- **M3 LAN (0.0.0.8-lan, branch `m3-lan`):** `net.cpp/.h`. This box as a LAN client: P2/P3 join a remote listen server
  as separate players (P1's net id, name pushed), Suicide over the network, Match options "host only", host restart
  moves everyone, P2 leave/rejoin, 5 min stable (`work/m3/lan/run4/NOTES.txt`). Host: `?VersionCheck=1` for local
  players, ServerTravel for match options, `?BotFill=N` login cap raised to 10 (it dropped the whole client in run3).
  Test limits: two instances on one box (headless `-nullrhi` listen host + windowed client; a `-nullrhi` UT host
  asserts in Canvas.cpp:260 unless its HUD is hidden). Not verified: a windowed listen host with remote clients, a host
  without UTSplit, a logged-in P1, a second PC.
- Real pad 0 activity was seen during unattended runs by both M3 executors (stick + A press during loading).

## Next steps

0. **Austin: is a real or virtual gamepad active on this PC?** Both M3 executors saw pad 0 send stick motion and an A
   press during unattended runs (M3A run3 00:45, m3-lan run2 00:39). Tell us if a controller is connected / something
   (Steam Input, Parsec, Sunshine virtual pad) emulates one; it shows the join hint and can interfere with agent runs.
1. **Austin, pad pass for 0.0.0.9 (about 50 min).** Connect 2-3 pads. Add `-playoffline` to your shortcut first
   (2026-10-31: Epic's UT4 login backend is gone, the game shows "account expired / Renew"; `-playoffline` or the
   login dialog's "Play Offline" button skips it). Launch with that shortcut (no other switches) and check the
   "plain launch" items; then `work\m2\integration\run1\run.cmd` with the
   `-utsplit_cmds=...`, `-utsplit_cmddelay` and `-utsplit_cmdgap` args deleted for the pad-P1 items.
   - [ ] Plain launch (no switches): UT's menu and a match with keyboard + mouse feel exactly like before; no hint until
     you touch a pad; then "Player 2: hold A to join".
   - [ ] Join: hold A ~0.7 s on a free pad -> picker -> Guest -> Player 2 joins. Third pad -> Player 3 (3 views).
   - [ ] Picker: "New profile..." -> keyboard (D-pad/stick moves and wraps, A types, X deletes, Y space, L3 shift, Start
     done); B -> back; B/Start in the picker cancels the join. Your name shows on the scoreboard.
   - [ ] **Aim feel (P2):** right stick turns at 320 deg/s at full tilt and 200 up/down; small tilts are fine (Standard
     curve); holding the stick at the edge speeds up to 1.5x within ~0.25 s; no drift at rest (inner deadzone 15 %),
     full speed from ~95 % tilt. Try Aim curve Linear / Dynamic / Custom (exponent row only active on Custom), Turn
     boost 1.0x / 3.0x, Turn boost ramp 0 / 1000 ms, Aim smoothing On, Invert, Look speed rows.
   - [ ] **Zoom:** with the sniper rifle zoomed, the stick turns proportionally slower (Zoom sensitivity 100 %); 50 % /
     200 % change it.
   - [ ] **Weapon wheel:** open UT's weapon wheel on P2's pad (D-pad up) -> the right stick selects in the wheel and the
     view does not turn; close it -> the stick aims again.
   - [ ] **Aim assist (P2 Controls > Aim assist Standard):** a green "+" in P2's view, "Player 2 +" on the scoreboard;
     near a visible bot the aim slows and follows a little while you move (check the follow is not too strong on close
     targets: run3 logged up to ~16 deg/s); a fast flick is not slowed; Low = yellow "+", weaker. Off -> marker and " +"
     gone. A long profile name with " +" is cut to stay within 20 characters. Your profile name never gets the "+".
   - [ ] P1 Splitscreen settings: Allow aim assist Off -> P2's row greyed "Aim assist - host: not allowed", "+" gone;
     On again. Menu size 0.50x / 1.50x resizes every menu and note. Splitscreen: Disabled -> next launch is vanilla
     (no hint, no join); `-utsplit=1` brings it back to switch it to Enabled.
   - [ ] P1 on a pad (`Player 1 uses: Gamepad`, next launch): P1's Start menu has Controls with the aim rows (crouch/
     FOV/buttons say "UT's own"); its aim settings survive a relaunch (`profiles\_p1.txt`).
   - [ ] Menus: Start on each joined pad opens only that player's menu in its own view; A select, B back, Start closes;
     the pawn stops while the menu is open; Esc still opens UT's menu.
   - [ ] Suicide respawns only that player. TDM: Switch team moves that player.
   - [ ] Leave: Leave game -> confirm -> that view closes; Back+Start 2 s leaves too. Hold A again -> rejoins with the
     pad's last profile. P2 leaves while P3 stays, then rejoins: P2's menu opens in P2's own cell.
   - [ ] Profile page (P2+): Invert, Field of view, Look speed rows take effect at once; Switch / Save as new / Delete
     profile; a profile in use is greyed "(player N)" in another pad's picker. Guest defaults apply to a new Guest.
   - [ ] Splitscreen settings (P1): Two players Side by side / Top-bottom, Three players wide view top/bottom, Join by
     Press, Max players 2 blocks a third pad.
   - [ ] Match options (P1): change map + game type + Bots + Instagib -> one restart, everyone back with their views and
     profiles. In DM, Time limit / Goal / Bots apply at once. Save / Select / Delete a set; Reset to defaults.
   - [ ] P2 Controls > Button bindings: A on Jump, press B -> swapped; B now jumps for P2 only; Reset buttons. Crouch
     Toggle works.
   - [ ] 10-minute DM with 2-3 players: no crash, no stuck buttons; **watch for the render-thread timeout** (freeze
     ~30 s then close): note the time and keep `Saved\Logs\UnrealTournament.log` + `UTSplit.log`.
   - [ ] P1's own UT settings (Esc menu) are unchanged after the session.
1b. **Austin, match options 0.0.0.10-mo (about 20 min, after the merge).**
   - [ ] Start -> first row "Quick match (random map)" (the menu opens on Resume) -> A: a different small map, same options, everyone stays.
   - [ ] Match options -> Change map: the list is grouped "Small / Medium / Large / Other maps"; are the Small ones really small to you? (Name any map in the wrong group.)
   - [ ] Weapons: Random / Rocket launcher only; Player weapons at spawn: All weapons; Infinite ammo On.
   - [ ] Player health 50 (HUD 50 after a respawn); God mode: Player 2 (P2 takes no damage); Self-damage Off (rocket jump, no health lost); Falling damage Off.
   - [ ] Low gravity Medium / High; Player speed 150 %; Spawn protection 5 s; Weapon stay Off; Power-ups Off (no UDamage on the next map).
   - [ ] TDM/CTF: Mercy rule 3 ends the match at a 3 lead; Overtime Off: a tie at the time limit ends as a draw.
   - [ ] Save a set, change rows, Select the set: all rows come back. Relaunch plain: vanilla until you open Match options (by design).
2. **Austin, LAN check with a second PC (0.0.0.9, ~30 min).** Both PCs need UT4 with UTSplit 0.0.0.9 in
   `Plugins\UTSplit` for the full test; then repeat the join/leave items with PC B on stock UT (no UTSplit) to see the
   stock-host behaviour. Allow UT4 through Windows Firewall (UDP 7777) on PC B.
   - [ ] PC B: start UT, host a listen game (UT's Create game, or console `open DM-Chill?listen?Game=DM`). Note PC B's
     LAN IP.
   - [ ] This PC: launch (pads connected), console `open <PC B IP>` (or UT's LAN server list). Expect: you are in PC B's
     match.
   - [ ] Hold A on a second pad -> picker -> Guest or a profile -> your view splits; PC B's scoreboard shows the new player
     with its name (on a stock PC B a space is dropped: "Player2"). Third pad: three views.
   - [ ] Each extra player moves, shoots, dies and respawns; Start opens its own menu; Suicide works; Match options on
     this PC are greyed "host only"; Splitscreen settings still work; aim assist is not offered ("not a local game").
   - [ ] P2 Leave game (or Back+Start 2 s): only P2's view closes, P1/P3 stay connected. With UTSplit on PC B, P2 also
     leaves PC B's scoreboard at once; with stock UT on PC B it stays there idle until the next map (expected).
   - [ ] Hold A again: P2 rejoins in its own view. On a stock PC B, more than 5 joins per map shows "Server limit: no
     more joins until the next map" (by design).
   - [ ] PC B changes map / restarts: this PC follows, the extra players come back by themselves **with their names**.
   - [ ] Swap roles: this PC hosts (console `open DM-Chill?listen?Game=DM`), join P2 locally, PC B joins from its menu;
     play 5 min; this PC's Match options change map (with Bots 1-2) -> both PCs travel, nobody is dropped.
   - [ ] If anything drops the connection, keep both PCs' `Saved\Logs\UnrealTournament.log` and `UTSplit.log`.
3. **Render-thread timeout** (`work/m2/t2t3/run1-hang`, `work/m2/integration/run1-hang`, `run2/watchdog.txt`): not seen
   in any M3 run. Next: compare plugin-free vs. installed runs of 20+ min while Austin is at the PC, and take a full
   process dump at the stall (watchdog + `rundll32 comsvcs.dll,MiniDump`). If Austin's passes never show it, treat it
   as an agent-launch/environment artefact.
4. Tuning after Austin's pass: assist bubble/strengths and follow on close targets, the "+" position (it overlaps UT's
   small player list top right in a 2-player split), flick threshold.
5. Optional agent LAN re-run of the merged build (`work/m3/lan/launch.ps1` with a 0.0.0.9 client/server pair) to cover
   the net.cpp review fixes (client leave, server leave, cap after travel, names after travel).

## Open questions

- ~~EULA~~, ~~Launching~~, ~~Source access~~: answered 2026-10-17 (see memory).
- ~~Join only with `-utsplit=1`?~~ answered: **on by default** since 0.0.0.8.
- **Gamepad on this PC?** (Next steps 0.) *Default: assume a real/virtual pad may be active; agent runs ignore it.*
- **Pad in keyboard+mouse mode:** a solo player who uses a pad while "Player 1 uses" is Keyboard + mouse no longer
  drives P1 with it (the pad is held for joining). *Default: keep; such players set "Player 1 uses: Gamepad".*
- **Aim assist marker for P1:** P1 (pad) shows the "+" glyph but its scoreboard name (UT/Epic name) gets no " +".
  *Default: leave it.*
- **LAN split-join net id:** extra players on a LAN client log in with P1's net id (like UT's casting guide), so a host
  without `-Lan` cannot refuse them. Side effect on the host: they share P1's id. *Default: keep P1's id;
  `-utsplit_splitid=own` restores the stock id.*
- **LAN host player cap:** a listen host with UTSplit raises UT's BotFill-based cap to at least 10. *Default: keep.*
- **Extras on a plain launch** (0.0.0.10-mo): the new rows (health, god mode, gravity, ...) stay off in a fresh process until
  the page, a quick match or `-utsplit_map=last` applies them. *Default: keep (a plain launch stays vanilla).*
- **Player speed vs. UT's speed boosts:** while Player speed is not 100 % it overrides UT's own speed boosts. *Default: keep.*
- **Map size groups:** most community maps never set their player counts, so they are "Other". *Default: keep; Austin may
  name maps to move into Small.*
- **settings.txt changed outside this round:** Austin's `Saved\UTSplit\settings.txt` now says `p1_uses "kbm"` (written
  17:16, not by this round's runs; the earlier copy with "pad" is in `work/m4/matchopts/austin-saved-backup/`). *Default:
  left as is.*
- **Online servers:** nothing changed for Epic/online/hub play; split-join to an internet server is untested and not
  intended. *Default: LAN/listen only; Austin decides before any online use.*
- **Keep UT4UU installed?** *Default: keep it.* No conflict so far.
- **Leave `Plugins\UTSplit` installed between rounds?** *Default: yes* (uninstall with `scripts\install.ps1
  -Uninstall`).
- **Test profiles / match sets in your Documents?** *Default: agent runs delete what they create* (this round created
  nothing). A `settings.txt` (stock values, 00:48 today) is there from an earlier agent run today; left as is.
- **Map list size:** up to 63 maps per game type on the list page. *Default: leave it.*

## Live claims

- `build/wt-mo` worktree (branch `m4-matchopts`, 0.0.0.10-mo) waits for the lead's merge; do not remove it before.
- `Plugins\UTSplit` = main's build again after this round (reinstalled from the main tree; check `BUILD-INFO.txt`).
- No game or scheduled task left running by this round.
