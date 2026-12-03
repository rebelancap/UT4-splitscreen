# STATUS

## Current state

**Build 0.0.0.15 on `main`, installed in `Plugins\UTSplit`.** 0.0.0.12's features were agent-run (as 0.0.0.13 = 0.0.0.12
+ three review fixes) on 2026-12-02: the main-menu "Splitscreen" page draws over UT's main menu and works (Match options
in next-match mode, Profiles create/delete, Start match travels with the chosen map), and in a match Back+Start opens the
player's own menu without UT's pause menu (AreMenusOpen stays 0); P2's chord menu and 2.6 s leave work; Start hints show
once per player. New since: **Game volume** (Splitscreen settings, first row, 0-150 %, default 50 %), fixed in 0.0.0.15
after 0.0.0.14 compounded to silence; checked headless only (log), **not heard yet**. M1-M3 and 0.0.0.10/11 as before.

**Known problem:** "GameThread timed out waiting for RenderThread after 30 s" (engine fatal) seen in M2 runs only; not
seen since. Next steps 3.

## Last round

2026-12-02 (2), **verification of 0.0.0.12 + 0.0.0.13 review fixes + 0.0.0.14/15 Game volume** (commits 827b997, 5c2234d,
02a75c0, then docs/STATUS). Evidence: `work/m5/SHOTS.txt`, `work/m5/run1/`, `run1b/`, `run2/`, `vol-nullrhi/` (pngs/logs
local, gitignored).

- Waited 17:37-17:53 for `totk.exe` to exit, then run1 + run1b (windowed, -utsplit_menu=1, 73 commands each, no crash,
  no fatal). **Agent-verified:** page draws over UT's main menu (only `utsplit.shot showui` captures it; a plain `Shot` is
  black at the main menu); B closes / Start reopens; Match options footer "Not in a game: they apply to the next one." +
  map change shown on the Start match row; Profiles New profile "Test" by the on-screen keyboard, then Delete; Start match
  -> `open DM-DeckTest?Game=...UTDMGameMode?TimeLimit=10?GoalScore=25?...` (the changed map); in the match pad 0 Start ->
  "Player 1", Back+Start -> "Player 1" with `AreMenusOpen(P1) = 0`; P2 joins (hold A), Back+Start -> P2's menu, held
  2.6 s -> leaves; Start hint note once for P1 and P2. **Our panel is drawn on top of UT's menu** (UT's tiles show
  faintly through it), readable, so the HideMenu fallback was not built.
- **0.0.0.13** (coordinator's review): main-menu page stick input for ownerless pads (swallowed from UT's menu), no draw
  without the AUTHUD default object, `gLiveOk` reset at the main menu.
- **0.0.0.14 Game volume** (Austin: "UT4 is too loud"): RE (`work/rea-m5.md` §4): `FApp::VolumeMultiplier` is written only
  by Core `FWindowsPlatformMisc::PumpMessages(true)` (focused 1.0 / UnfocusedVolumeMultiplier) and read by Engine
  `FActiveSound::UpdateWaveInstances` and XAudio2. Hooked PumpMessages and scaled after it. run2 showed the bug: scaling
  after calls that did not write compounded to 0 (silence). **0.0.0.15**: scale only after the main-loop call (the one
  that writes) and apply a menu change at once (the engine does not rewrite it every frame: headless check
  `vol-nullrhi`, one write in 30 s). UT's own audio settings are never touched.
- **run2 (Quick match from the page) invalid:** a real pad 0 was in use (43 non-synthetic stick events; someone at the
  PC) and moved the selection to Close; then `totk.exe` was back. No further windowed launches this round.
- Austin's `Saved\UTSplit` restored: settings.txt / _guest.txt byte-identical to `work/m5/austin-saved-backup/`, our
  matchopts.txt deleted, profile "Test" deleted in-run.

## Next steps

1. **Austin, pad pass for 0.0.0.15 (about 45 min).** Launch with your shortcut (`-playoffline` or logged in), no other
   switches. Keep `Saved\Logs\UTSplit.log` + `UnrealTournament.log` if anything is off.
   - [ ] **UT4UU login once:** in UT4UU's login dialog select "rebelancap", press **Toggle Default** ("Is Default:" ->
     true), sign in. Next launch should sign in by itself (an expired account still needs "Renew").
   - [ ] **Game volume** (new): Game volume defaults to 50 %, slider changes loudness at once, 100 % = stock. (Start ->
     Splitscreen settings, first row; also from the main-menu page. Alt-Tab away: the game still goes quiet as before.)
   - [ ] **Main menu, Splitscreen page** (agent-verified: draws over UT's menu, B/Start, readable in a `showui` shot): at UT's main menu press Start (also try Back+Start) on pad 0 -> a "Splitscreen"
     panel in the middle of the screen. In the agent shots our panel is on top and UT's tiles show faintly through it: tell us if that is too busy. B closes,
     Start reopens; UT's menu must not react to that Start; the pad cursor stays off while the page is open.
   - [ ] **Match options from there** (agent-verified: footer, map change, Start match travels to it): footer "Not in a game: they apply to the next one."; change map / game type /
     Health etc., B back -> the "Start match" row shows the new map -> A -> that map with those options.
   - [ ] **Quick match** from the page -> a random small map (NOT agent-verified: run2 disturbed). **Profiles**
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
2. **Agent re-run when nobody is at the PC** (no game running, no real pad input): `python work\m5\mkrun.py run2`,
   `powershell -File work\m5\launch.ps1 -Run run2 -MaxMin 4`: Quick match from the page, `utsplit.volume` before/after
   the travel (multiplier must stay engine x scale), shot of the Game volume row, 100 % -> engine value untouched.
   Check `input: pad ... ` lines without `[synthetic]` afterwards: any = disturbed run.
3. **Render-thread timeout** (`work/m2/t2t3/run1-hang`, `work/m2/integration/run1-hang`, `run2/watchdog.txt`): compare
   plugin-free vs. installed runs of 20+ min, full process dump at a stall (watchdog + `rundll32 comsvcs.dll,MiniDump`).
   If Austin's passes never show it, treat it as an agent-launch artefact.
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
- **Pads at the main menu with a kbm P1:** any pad opens player 1's page. *Default: keep.*
- **Keep UT4UU installed?** *Default: keep* (we only call AreMenusOpen; UT4UU hooks it).
- **Leave `Plugins\UTSplit` installed between rounds?** *Default: yes* (`scripts\install.ps1 -Uninstall` removes it).
- **Map list size:** up to 63 maps per game type on the list page. *Default: leave it.*

## Live claims

- `Plugins\UTSplit` = **0.0.0.15** (BUILD-INFO "built 2026-12-02 18:19:44 from commit 02a75c0"; later commits are
  docs/STATUS only).
- Nothing running from this round: our UT instances (run1, run1b, run2, headless vol-nullrhi) stopped; scheduled task
  `utsplit-m5` deleted after each run; no SteamVR. `totk.exe` (not ours, session 0) was running at the end; not touched.
- `Documents\UnrealTournament\Saved\UTSplit` = Austin's files, unchanged (hashes equal to `work/m5/austin-saved-backup/`).
  `Saved\Logs\UnrealTournament.log` / `UTSplit.log` are from our runs (copies in `work/m5/run2/`).
- **Agent coordination rule:** only one agent may install or launch the game at a time; `work/m5/launch.ps1` refuses
  unless BUILD-INFO matches `VERSION` and while any UE4-Win64-Shipping.exe runs.
