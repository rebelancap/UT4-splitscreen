# STATUS

## Current state

**Build 0.0.0.16 on `main`, installed in `Plugins\UTSplit`.** 0.0.0.12/13 features agent-verified (main-menu Splitscreen
page, Match options next-match mode, Profiles, Start match, Back+Start own menu, P2 chord leave, Start hints), and now
also **Quick match from the main-menu page** (random small DM map, run3/run3b/run3c). **Game volume** (Splitscreen
settings, first row, 0-150 %, default 50 %) reworked in 0.0.0.16 so it cannot compound: every frame it writes
Game volume x (UT window in front ? 1.0 : engine unfocused multiplier) and never reads the value back; agent-verified in
the log (0.50 constant across 2 travels and ~3 min, 100 % -> 1.00), **not heard yet**, alt-tab unverified. M1-M3 and
0.0.0.10/11 as before.

**Known problems:** "GameThread timed out waiting for RenderThread after 30 s" (engine fatal) seen in M2 runs only. New:
run3 hung right after UT logged "Current Audio Device ... was removed. Shutting down audio device." (Next steps 3).

## Last round

2026-12-02 (3), **0.0.0.16 Game volume rework + run3** (commits 4c389eb, 86d9587, 285c2e5, 91ce0e2 + SHOTS/STATUS).
Evidence: `work/m5/SHOTS.txt` run3/run3b/run3c, logs + pngs in `work/m5/run3*/` (local, gitignored).

- Review of 0.0.0.14/15 found the lever read `FApp::VolumeMultiplier` back and rescaled it (compounds whenever a pump
  call did not write). RE re-read (`work/rea-m5.md` §4): `PumpMessages(true)` writes it **on every main-loop call**
  (focus = the foreground window's process is UT); `PumpMessages(false)` never writes; the 0.0.0.15 "startup only"
  reading was a log-on-change artefact. Exports used: `?VolumeMultiplier@FApp@@0MA` (data) and
  `?GetUnfocusedVolumeMultiplier@FApp@@SAMXZ` (the `?UnfocusedVolumeMultiplier@FApp@@0MA` data export also exists;
  config `[Audio] UnfocusedVolumeMultiplier`, 0.0 here).
- **0.0.0.16:** `ApplyVolume` writes `GameVolume/100 * (in front ? 1.0 : GetUnfocusedVolumeMultiplier())` from the
  viewport Tick (`Settings_Tick`, every frame) and after every `PumpMessages` call (hook kept only for ordering and
  loading screens; `Depth` logic and read-back removed). "In front" = cursor.cpp's game HWND (or a window it owns) is the
  foreground window (`Cursor_GameWindowForeground`); no window yet = 1.0. Logs only on change. Plugin disabled: no hook,
  no write. Test switch `-utsplit_volfront=1` (agent-launched windows are never in front).
- **run3** (plain, sound on): window not in front -> 0.000 (correct: = stock background behaviour); Quick match picked
  DM-Unsaved (small) and travelled; then "audio device removed" + hang (totk.exe restarted at that moment), killed at
  244 s, no in-match commands. **run3b** (`-utsplit_volfront=1 -nosound`): startup 0.500; Quick match -> DM-Chiller
  (small); 100 % -> 1.000, 50 % -> 0.500; second travel by `utsplit.quick`; 34 samples over ~1.5 min after it, all
  0.500; only 3 change lines in the run. **run3c**: Quick match -> DM-Relic-v06 (small); shot of Splitscreen settings
  with "Game volume < 50 % >". No real pad input in any run. Waited ~50 min for totk.exe between run3 and run3b.
- Austin's `Saved\UTSplit` restored (settings.txt / _guest.txt hash-equal to the refreshed backup; our matchopts.txt
  deleted).

## Next steps

1. **Austin, pad pass for 0.0.0.16 (about 45 min).** Launch with your shortcut (`-playoffline` or logged in), no other
   switches. Keep `Saved\Logs\UTSplit.log` + `UnrealTournament.log` if anything is off.
   - [ ] **UT4UU login once:** in UT4UU's login dialog select "rebelancap", press **Toggle Default** ("Is Default:" ->
     true), sign in. Next launch should sign in by itself (an expired account still needs "Renew").
   - [ ] **Game volume** (reworked 0.0.0.16): defaults to 50 %, the slider changes loudness at once, 100 % = stock, and it
     **stays** at the setting through a whole match and map changes (no fading). (Start -> Splitscreen settings, first
     row; also from the main-menu page.)
   - [ ] **Alt-tab** (not agent-testable: agent windows are never in front): alt-tab away -> UT goes quiet as stock;
     back -> the volume is the setting again (not louder, not quieter).
   - [ ] **Main menu, Splitscreen page** (agent-verified: draws over UT's menu, B/Start, readable in a `showui` shot): at UT's main menu press Start (also try Back+Start) on pad 0 -> a "Splitscreen"
     panel in the middle of the screen. In the agent shots our panel is on top and UT's tiles show faintly through it: tell us if that is too busy. B closes,
     Start reopens; UT's menu must not react to that Start; the pad cursor stays off while the page is open.
   - [ ] **Match options from there** (agent-verified: footer, map change, Start match travels to it): footer "Not in a game: they apply to the next one."; change map / game type /
     Health etc., B back -> the "Start match" row shows the new map -> A -> that map with those options.
   - [ ] **Quick match** from the page -> a random small map (agent-verified run3/3b/3c: DM-Unsaved, DM-Chiller, DM-Relic-v06). **Profiles**
     (agent-verified: create "Test" by keyboard, delete): New profile... -> type a name -> listed;
     Delete it again (or keep names for your friends: the join picker lists them).
   - [ ] **Main-menu hint:** touch pad 1 at the main menu -> "Player 2: joins in the match (hold A when the game starts)".
   - [ ] **In a match, pad 0** (agent-verified: Start, Back+Start with UT's menu closed; still check Back alone and Esc):
     Start alone -> "Player 1"; **Back+Start -> "Player 1" and UT's pause menu does NOT open**,
     nobody is paused; Back alone still shows the scoreboard; keyboard Esc still opens UT's menu.
   - [ ] **Pad 1 (P2)** (agent-verified): Back+Start -> P2's menu at once; hold it 2 s -> "Keep holding..." then P2 leaves; hold A rejoins.
   - [ ] **Start hint** (agent-verified in the log, P1 + P2): the first spawn of each pad player shows "Start: your menu | Back+Start: your menu ..." for 5 s.
   - [ ] Carried over (not yet confirmed by you): look up/down + Invert, RB = next / LB = previous weapon, the pad cursor
     in UT's lobby / map vote / "Play again" and its Alt-Tab safety, the new match-option rows and map groups, aim feel /
     aim assist, LAN two-PC pass (0.0.0.11 list in git history `aa7c7a9:STATUS.md`).
2. **Audible Game volume check** is Austin's (item 1); agents can only read the log. If Austin reports fading or silence,
   collect `Saved\Logs\UTSplit.log` lines `volume (` (every change is logged with its reason and focus state).
3. **Render-thread timeout** (`work/m2/t2t3/run1-hang`, `work/m2/integration/run1-hang`, `run2/watchdog.txt`): compare
   plugin-free vs. installed runs of 20+ min, full process dump at a stall (watchdog + `rundll32 comsvcs.dll,MiniDump`).
   If Austin's passes never show it, treat it as an agent-launch artefact. Also run3's hang right after "Current Audio
   Device ... was removed" (`work/m5/run3/UnrealTournament.log`, 18:29:09; totk.exe restarted then): engine device-loss
   path; check whether a plugin-free UT also hangs when the default audio device disappears.
4. Optional agent re-runs, only when Austin is away (no game running, desktop idle): (a) pad cursor with emit on
   (`-utsplit_cursor=log` removed; `utsplit.cursortest`, `utsplit.cursorbtn a` on a main-menu button, a click with the
   cursor parked outside the client rect -> "click skipped"); retry `-utsplit_cursor=post` if SendInput does not reach
   Slate. (b) LAN pair (`work/m3/lan/launch.ps1`) for the net.cpp review fixes. (c) a TDM match with Mercy Default, and
   a match started from UT's own menu after `disconnect` (extras vanilla).
5. Tuning after Austin's pass: assist bubble/strengths, the "+" position, flick threshold, cursor speed.

## Open questions

- ~~EULA~~, ~~Launching~~, ~~Source access~~: answered 2026-10-17 (see memory).
- ~~Join only with `-utsplit=1`?~~ answered: **on by default** since 0.0.0.8.
- ~~Player 1 input default~~: **decided 2026-11-13: Gamepad.** A settings.txt without `settings_version "2"` saying
  "kbm" is migrated once. *Default: keep; a keyboard-only player switches back in Splitscreen settings.*
- ~~Austin's settings.txt~~: migrated to "Player 1 uses: Gamepad" on his 2026-12-02 launch (log).
- **Pads in the background:** UT reads XInput pads even when not in front (a UT behind Sifu reacted to its input).
  *Default: stock UE behaviour; agent runs only while no other game runs.*
- **Pad cursor input method:** SendInput absolute moves, foreground only; unverified that Slate reacts. *Default:
  SendInput; switch to `post` if Austin's check fails and post works.*
- **Pad A also clicks in UT's menus** (Slate may also treat A as accept: double action). *Default: keep A = click; drop A
  if Austin sees double activations.*
- **Clicks outside the client area** (0.0.0.11): skipped (logged), not clamped into the window. *Default: skip.*
- **Shoulders for a custom UT layout:** only UT's stock LB-next pair is swapped. *Default: keep.*
- **Pad in keyboard+mouse mode:** that pad is held for joining, not P1. *Default: keep.*
- **Extras lifetime** (0.0.0.11): the plugin-held rows stay in force across our travels and UT's own map changes and stop
  at the main menu; a plain launch is vanilla until the page / a quick match / `-utsplit_map=last`. *Default: keep.*
- **Player speed vs. UT's speed boosts:** while not 100 % it overrides UT's own boosts. *Default: keep.*
- **Map size groups:** most community maps set no player counts -> "Other". *Default: keep; Austin may name maps.*
- **Aim assist marker for P1:** "+" glyph but no " +" after the UT/Epic name. *Default: leave it.*
- **LAN split-join net id:** extra players use P1's net id. *Default: keep; `-utsplit_splitid=own` restores stock.*
- **LAN host player cap:** raised to at least 10. *Default: keep.*
- **Online servers:** nothing changed for Epic/online/hub play; a community-server try is in Austin's list. *Default:
  LAN/listen only until Austin decides.*
- **Join at the main menu** (pick players before the match): *Default: no* — reference §1.1 needs P1 in a game; the
  main menu shows a hint instead.
- **Auto-login by the plugin:** *Default: off / not built* — UT4UU's own "Toggle Default" covers it.
- **Our main-menu panel vs. UT's Slate menu:** agent shots show our panel on top, UT's tiles faintly through it.
  *Default: keep; hide UT's menu while ours is open (`UUTLocalPlayer::HideMenu`) only if Austin finds it too busy.*
- **Game volume default 50 %** of UT's own loudness, host-wide (not per player; one audio output). *Default: keep; it
  also scales the engine's quieter background volume.*
- **Game volume "in front" test** (0.0.0.16): UT's game window or a window it owns is the foreground window (the engine
  itself checks "any window of the UT process"). *Default: keep; same result in practice.*
- **Pads at the main menu with a kbm P1:** any pad opens player 1's page. *Default: keep.*
- **Keep UT4UU installed?** *Default: keep* (we only call AreMenusOpen; UT4UU hooks it).
- **Leave `Plugins\UTSplit` installed between rounds?** *Default: yes* (`scripts\install.ps1 -Uninstall` removes it).
- **Map list size:** up to 63 maps per game type on the list page. *Default: leave it.*

## Live claims

- `Plugins\UTSplit` = **0.0.0.16** (BUILD-INFO "built 2026-12-02 18:33:33 from commit 285c2e5"; later commits are
  run drivers / docs / STATUS only).
- Nothing running from this round: run3/run3b/run3c instances stopped by launch.ps1, scheduled task `utsplit-m5`
  deleted (query: not found); no SteamVR. `totk.exe` (not ours) comes and goes; never touched.
- `Documents\UnrealTournament\Saved\UTSplit` = Austin's files, unchanged (hashes equal to `work/m5/austin-saved-backup/`).
  `Saved\Logs\UnrealTournament.log` / `UTSplit.log` are from run3c (copies in `work/m5/run3c/`).
- **Agent coordination rule:** only one agent may install or launch the game at a time; `work/m5/launch.ps1` refuses
  unless BUILD-INFO matches `VERSION` and while any UE4-Win64-Shipping.exe runs.
