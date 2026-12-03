# STATUS

## Current state

**Build 0.0.0.12 on `main`, installed in `Plugins\UTSplit` — compiled and reviewed by reading only; NOT run by an agent**
(another game, `totk.exe`, ran on Austin's desktop for the whole 20-minute wait, so no launch was allowed). M1-M3 and
0.0.0.10/11 as before: hold A on a free pad joins with a profile picker, per-player Start menus, profiles, Controls /
Buttons, match options with one restart, Quick match, layouts, right-stick aim + aim assist, LAN split-join / listen
host, pad cursor in UT's menus. Austin's second pad test (0.0.0.11) confirmed: settings migrated to P1 = pad; pads 1 and
2 joined as P2/P3; P2's Start menu; the pad cursor moved and clicked in UT's menus. New in 0.0.0.12: Back+Start = that
player's menu (UT's pause menu never opens from a pad), a "Splitscreen" page at UT's main menu (Quick match, Start
match, Match options for the next match, Splitscreen settings, Player 1 controls, Profiles), a main-menu join hint and a
one-time Start hint per pad player.

**Known problem:** "GameThread timed out waiting for RenderThread after 30 s" (engine fatal) seen in M2 runs only; not
seen since. Next steps 2.

## Last round

2026-12-02, **0.0.0.12** (commits 72e8a51 code, 403afbf docs/drivers, then STATUS).

- **Austin's 2nd test (0.0.0.11) diagnosed** (`Saved\Logs\UTSplit.log` 16:51): all three of his pad 0 Start presses were
  with Back held -> the leave chord swallowed Start's *press* but passed its *release*; UT binds ShowMenu on
  **IE_Released** (`UTBasePlayerController.cpp:89`), so UT's pause menu opened (and paused everyone).
- **Fix (input.cpp):** a release follows its press (`gSwallowedDown` / `gPassedDown` per pad). Back+Start opens that
  player's menu at once (an open menu stays open); P1 never arms the leave; P2..P4 still leave after holding 2 s with a
  "Keep holding Back+Start to leave (2 s)" note. Back alone = UT's scoreboard (passed); when Start joins it UTSplit hands
  UT the Back release at once (`Input_ReleaseToGame`). Log lines `chord: ...`, `leave: ...`.
- **Main-menu page (overlay.cpp, DESIGN §4.6 / §5.2):** new draw path = hook `UUTGameViewportClient::PostRender(UCanvas*)`
  (whole-window canvas every frame); draws player 1's overlay in the menu world through a stand-in HUD block (the AHUD
  draw functions read only Canvas +0x3d0: capstone over the exports, `work/rea-m5.md` §2) and UT's SmallFont from the
  AUTHUD class default object. Start / Back+Start on pad 0 (any pad with a kbm P1) opens "Splitscreen": Quick match,
  Start match ("<map>, <game type>"), Match options in "next match" mode (first line + footer "Not in a game: they apply
  to the next one.", Restart -> "Start match", leaving saves matchopts.txt), Splitscreen settings, Player 1 controls,
  Profiles (list, New profile... keyboard, Delete), Close. `-utsplit_menu=1`, `utsplit.menu`, `utsplit.shot showui`,
  `utsplit.cursormenus` (AreMenusOpen now) added for tests. Pads touched at the main menu: "Player N: joins in the match
  (hold A when the game starts)".
- **Start hint (players.cpp):** first pawn of each pad player per launch -> 5 s note (P1 without the leave part); none with
  Join hint Off.
- **UT4UU account selection (read-only, `work/rea-m5.md` §3):** UT4UU's login dialog has **"Toggle Default"** ("you will
  automatically be signed into it when game boots up"); accounts live encrypted in `Saved\UU\SensitiveInfo.bin`. No ini
  key / switch. UT's own remember-me path needs `LastEpicIDLogin` (empty on this box) and would bypass UT4UU's account
  store, so **no plugin auto-login was built** (default off = nothing).
- **Not verified (no run):** everything above at runtime. Prepared drivers: `work/m5/mkrun.py` (run1: main-menu page
  shots incl. `showui`, B/Start, Match options footer + map change, Profiles create/delete "Test", Start match travel,
  in-match Start / Back+Start with `utsplit.cursormenus`, P2 chord + 2.6 s leave; run2: Quick match from the page) and
  `work/m5/launch.ps1` (VERSION guard; counts menu + match commands). Austin's `Saved\UTSplit` was backed up to
  `work/m5/austin-saved-backup/` (gitignored) and is unchanged (hashes equal; no run touched it).

## Next steps

1. **Austin, pad pass for 0.0.0.12 (about 45 min).** Launch with your shortcut (`-playoffline` or logged in), no other
   switches. Keep `Saved\Logs\UTSplit.log` + `UnrealTournament.log` if anything is off.
   - [ ] **UT4UU login once:** in UT4UU's login dialog select "rebelancap", press **Toggle Default** ("Is Default:" ->
     true), sign in. Next launch should sign in by itself (an expired account still needs "Renew").
   - [ ] **Main menu, Splitscreen page:** at UT's main menu press Start (also try Back+Start) on pad 0 -> a "Splitscreen"
     panel in the middle of the screen. Tell us if UT's own menu covers it (our drawing is under UT's menus). B closes,
     Start reopens; UT's menu must not react to that Start; the pad cursor stays off while the page is open.
   - [ ] **Match options from there:** footer "Not in a game: they apply to the next one."; change map / game type /
     Health etc., B back -> the "Start match" row shows the new map -> A -> that map with those options.
   - [ ] **Quick match** from the page -> a random small map. **Profiles:** New profile... -> type a name -> listed;
     Delete it again (or keep names for your friends: the join picker lists them).
   - [ ] **Main-menu hint:** touch pad 1 at the main menu -> "Player 2: joins in the match (hold A when the game starts)".
   - [ ] **In a match, pad 0:** Start alone -> "Player 1"; **Back+Start -> "Player 1" and UT's pause menu does NOT open**,
     nobody is paused; Back alone still shows the scoreboard; keyboard Esc still opens UT's menu.
   - [ ] **Pad 1 (P2):** Back+Start -> P2's menu at once; hold it 2 s -> "Keep holding..." then P2 leaves; hold A rejoins.
   - [ ] **Start hint:** the first spawn of each pad player shows "Start: your menu | Back+Start: your menu ..." for 5 s.
   - [ ] Carried over (not yet confirmed by you): look up/down + Invert, RB = next / LB = previous weapon, the pad cursor
     in UT's lobby / map vote / "Play again" and its Alt-Tab safety, the new match-option rows and map groups, aim feel /
     aim assist, LAN two-PC pass (0.0.0.11 list in git history `aa7c7a9:STATUS.md`).
2. **Agent run of 0.0.0.12** when no other game runs: `python work\m5\mkrun.py run1`, then
   `powershell -File work\m5\launch.ps1 -Run run1 -MaxMin 4` (and run2); evidence + `work/m5/SHOTS.txt`. Check first:
   the page draws at the main menu (`overlay: main-menu draw path ... ready`, shot01 vs shot02 `showui`), no crash in the
   viewport PostRender hook, `chord:` lines and `menus: UT AreMenusOpen(P1) = 0` after the chord, P2 leave after 2.6 s.
   If UT's main menu covers the panel: hide UT's menu while ours is open (`UUTLocalPlayer::HideMenu`, then `ShowMenu`).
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
- **Our main-menu panel vs. UT's Slate menu:** drawn into the game viewport, under UT's menus. *Default: keep; hide UT's
  menu while ours is open only if Austin reports it covered.*
- **Pads at the main menu with a kbm P1:** any pad opens player 1's page. *Default: keep.*
- **Keep UT4UU installed?** *Default: keep* (we only call AreMenusOpen; UT4UU hooks it).
- **Leave `Plugins\UTSplit` installed between rounds?** *Default: yes* (`scripts\install.ps1 -Uninstall` removes it).
- **Map list size:** up to 63 maps per game type on the list page. *Default: leave it.*

## Live claims

- `Plugins\UTSplit` = **0.0.0.12** (BUILD-INFO "built 2026-12-02 17:34:54 from commit 403afbf"; later commits are
  STATUS only).
- Nothing running from this round: no UT process, no scheduled task (`utsplit-m5` never created), no SteamVR.
  `totk.exe` (Austin's, `C:\Users\austi\dev\totk-coop\builds\0.0.0.8`) was running throughout; not touched.
- `Documents\UnrealTournament\Saved\UTSplit` unchanged (settings.txt / profiles\_guest.txt hashes equal to the backup in
  `work/m5/austin-saved-backup/`, gitignored).
- **Agent coordination rule:** only one agent may install or launch the game at a time; the launchers'
  VERSION check (`work/m5/launch.ps1`) refuses unless BUILD-INFO matches `VERSION` and while any UE4-Win64-Shipping.exe runs.
