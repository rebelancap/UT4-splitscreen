# STATUS

## Current state

**Build 0.0.0.18 on `main`, installed in `Plugins\UTSplit`** (0.0.0.17 + three review fixes, see Last round). New in 0.0.0.17, agent-verified with synthetic input
(`work/m6/SHOTS.txt`): (1) **main-menu pad input by XInput polling** (UT's Slate menu eats pad events before the viewport
hooks): Start on any pad opens the Splitscreen page, d-pad / stick / A / B drive it, and a **Slate gate** keeps those
events from UT's own menu while our page is open; (2) **dynamic Player 1 pad**: the first pad to press Start or A is
Player 1 whatever its XInput slot (slot 2 -> engine ControllerId 0 via a slot map; P1's pawn walks on slot 2's stick,
slot 0 joins as P2 with id 2; slot-0-first still behaves as before); (3) non-host menus hide the host rows; the "Player 1
uses Esc" row is gone; (4) **auto-start**: every match this PC hosts starts by itself after a 5 s "Match starts in N..."
countdown (Splitscreen settings "Auto-start match: 5 s / 10 s / Off"). Real pads, Steam Input and the Slate gate with a
real pad are **not** verified (agent windows are never in front; no hands on pads). 0.0.0.16 Game volume and earlier
features as before.

**Known problems:** "GameThread timed out waiting for RenderThread" (M2 runs only); run3 of 0.0.0.16 hung right after
"Current Audio Device ... was removed" (Next steps 3).

## Last round

2026-12-02 (5), **0.0.0.18** (code 49fbdbf; run6 driver 062a9fc; this STATUS), three fixes from a Sonnet review of
8a96719..061b5e1:

- UTSplit.cpp `MonitorMatch`: the match state is read first; the countdown, the ready-up fallback (`ServerToggleWarmup`)
  and the unpause/HideMenu path run only in a pre-match state (`EnteringMap` / `WaitingToStart`; without the state reader:
  not in progress and not latched). Any other state (PlayerIntro, CountdownToBegin, InProgress, WaitingPostMatch,
  MapVoteHappening, ...) latches `gCountDone` + `gWarmupFallbackDone` for that world, so a match already running at the
  first sample never gets a countdown / ready-up on its post-match screen. One countdown per world.
- input.cpp: per-pad-per-key record of the engine id a passed press went to (`gPressCid`); the id is computed after
  `HandleKey` (a claiming Start/A swaps the slot map in `AssignP1`), and repeat / release (and `Input_ReleaseToGame`) use
  the press's id.
- input.cpp `HandleAxis`: an unowned pad that `Players_ShouldSwallowPad` covers (pad mode: the slot holding id 0 while no
  pad is P1) is swallowed first and logged `[swallowed: no player]`. (The old final return already swallowed it in a
  match, so the reviewer's "sticks still drive P1" did not hold in code; now explicit and logged.)
- run6 (`work/m6/SHOTS.txt`, log only): Quick match from the main-menu page with P1 unassigned, no `-utsplit_start`:
  countdown once, InProgress; slot 0 stick swallowed; slot 2 A claimed P1 with press and release both to engine id 0;
  time limit 1 -> WaitingPostMatch -> MapVoteHappening with no countdown / warmup toggle / HideMenu afterwards. Not
  covered: the "InProgress at the very first sample" path itself (needs a fast start / travel; the post-match state gate
  is what protects it either way), and a claiming **Start** through the engine (it opens P1's menu and is swallowed, so
  it never reaches UT; A is the claim that passes through). Waited ~15 min for `totk.exe` (another agent's) to exit.

Previous round (0.0.0.17):

2026-12-02 (4), **0.0.0.17** (commits e3f867d, 72709e3, 20801cf, 5b2965e + docs/runs d5b0af4 and this STATUS), from
Austin's third test (0.0.0.16, 19:55): no pad event reached our hooks at the main menu; his pad was XInput slot 2 while
"P1 = pad 0"; host rows greyed on P2's menu; a confusing "Player 1 uses Esc" row. Mid-round addition (Austin): matches
must start without P1 pressing Enter.

- input.cpp: `Input_XTick` polls XInput 0..3 every frame; at the main menu its edges / left stick feed the same handler
  as the hooks (real pads only while UT is the foreground window; synthetic `utsplit.xkey/xaxis/xclear/xstate` always);
  in a match synthetic XInput goes through the engine path (`utsplit.injectaxis` too). Slate gate = hooks on the exported
  `FSlateApplication::OnControllerButtonPressed/Released/OnControllerAnalog` (`this` = app + 0xB8, DESIGN §1.5);
  `utsplit.slatekey` drives it. Hook remap: pad keys go to the engine as `Players_EngineControllerId(slot)`.
- players.cpp: slot map (`gCidOfSlot`), P1 claim on Start/A, release on disconnect, settings row "Player 1 pad" (First to
  press Start | Controller 1..4, `p1_pad`), `-utsplit_p1pad=`; hints "Press Start to play as Player 1"; host = P1 with a
  pad, else lowest joined pad player. cursor.cpp reads P1's slot. overlay: host rows hidden, Game menu row dropped, main
  page footer "Player 1: controller N".
- UTSplit.cpp: auto-start default for standalone / listen host (`auto_start`, `-utsplit_start=0` off, `=1` immediate).
- Runs `work/m6/run1..run5` (logs + pngs local): run1 slot 2 claims P1 at the menu, page/nav/B/Slate gate, Quick match,
  P1 menu with host rows, P2 (slot 0) menu without, settings row shot; run2 slot-0-first regression + P1 walks; run3 no
  start switch: countdown 5..1, ready-up, InProgress with no keyboard, slot-2 stick walks P1, ~3.4 min no fatal; run4
  `-utsplit_start=0`: WaitingToStart + paused for 90 s; run5 keyboard W walks P1. Waited for totk.exe (another agent's,
  session 0) about 40 min in total.

## Next steps

1. **Austin, pad pass for 0.0.0.17 (about 45 min).** Prefer a plain shortcut: `UE4-Win64-Shipping.exe UnrealTournament
   -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal` (optional `-playoffline`), not Steam with Steam Input: Steam's
   virtual controller takes an XInput slot and shifts the real pads. With 0.0.0.17 that is harmless either way (Player 1
   = whichever pad presses first), but a plain launch avoids a phantom pad. Keep `Saved\Logs\UTSplit.log` +
   `UnrealTournament.log` if anything is off.
   - [ ] **Press Start on YOUR pad first at the main menu: it becomes Player 1 and the Splitscreen page opens** (note /
     footer "Player 1: controller N"). Before that the bottom hint says "Press Start to play as Player 1".
   - [ ] On the page: d-pad and left stick move the selection (hold = repeat), A selects, B closes, Start reopens. **UT's
     menu behind it must not react** (no UT button activated by your A/B). Tell us if it does (log lines `slate:`).
   - [ ] **Quick match** from the page: a random small map; **the match starts by itself after "Match starts in 5..."**;
     nobody presses Enter. Same for UT's own "Start LAN match" and for Start match / Match options restarts.
   - [ ] In the match: your pad moves/aims Player 1; Start -> "Player 1" with Quick match, Match options, Splitscreen
     settings; keyboard + mouse still drive Player 1.
   - [ ] A second pad: hold A -> picker -> Player 2; its Start menu shows **no** Quick match / Match options / Splitscreen
     settings rows.
   - [ ] P1's menu has no "Game menu ... Player 1 uses Esc" row any more.
   - [ ] Pad cursor in UT's own menus follows your pad (right stick, A click), not slot 0.
   - [ ] Splitscreen settings: "Auto-start match" (5 s / 10 s / Off) and "Player 1 pad" (First to press Start / Controller
     1-4) rows exist; Game volume still 50 % and steady (0.0.0.16 items: volume, alt-tab).
   - [ ] Carried over: UT4UU "Toggle Default" login; Back+Start = your menu; P2 leave by holding Back+Start 2 s; Start
     hints; look up/down + Invert, RB/LB weapons, aim feel, LAN two-PC pass (0.0.0.11 list in `aa7c7a9:STATUS.md`).
2. **If the page still does not open with a real pad:** read `UTSplit.log` for `xinput: game window ... not in front`
   (the poll ignores real pads when UT is not the foreground window), `xinput: slot N connected`, and `slate:` lines.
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

- **Real pads at the main menu only while UT is the foreground window** (0.0.0.17 poll). *Default: keep (protects agent
  runs and other games); `xinput: game window ...` is logged.*
- **First press = A or Start** claims Player 1 (A also does its normal action). *Default: keep both; drop A if Austin's
  first A press triggers something unwanted.*
- **"First to press" keeps the current Player 1 pad until it disconnects** (choosing it in settings does not release it).
  *Default: keep.*
- **Force feedback** still follows the engine id (P1's rumble goes to the slot that was id 0, e.g. Steam's virtual pad).
  *Default: not addressed until Austin notices.*
- **Auto-start 5 s default for every hosted match** (also UT's own "Start LAN match", where remote players may still be
  joining). *Default: 5 s; Austin can pick 10 s or Off.*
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
- **Pads at the main menu:** any pad opens player 1's page (pad mode: the first press also claims P1). *Default: keep.*
- **Keep UT4UU installed?** *Default: keep* (we only call AreMenusOpen; UT4UU hooks it).
- **Leave `Plugins\UTSplit` installed between rounds?** *Default: yes* (`scripts\install.ps1 -Uninstall` removes it).
- **Map list size:** up to 63 maps per game type on the list page. *Default: leave it.*

## Live claims

- **Round 7 in flight (2026-12-02 late):** Opus executor A on `main` (P2 join routing + aim assist, builds/installs 0.0.0.19,
  launches runs under `work/m7`, task `utsplit-m7`); Opus executor B in a git worktree (P1 profile / "Player Settings"
  rename / name marker, compile only). Austin's 0.0.0.18 test logs: `work/m7/austin-test-0.0.0.18/` (gitignored copies).

- `Plugins\UTSplit` = **0.0.0.18** (BUILD-INFO "from commit 49fbdbf"; later commits are run driver / STATUS only).
- Nothing running: run6 instance stopped by launch.ps1 (ours only), scheduled task `utsplit-m6` deleted (query: not
  found); no SteamVR. `totk.exe` (another agent's) was never touched.
- `Documents\UnrealTournament\Saved\UTSplit` = Austin's files, unchanged (settings.txt / profiles/_guest.txt hash-equal
  to `work/m6/austin-saved-backup/`; our matchopts.txt deleted). `Saved\Logs\UTSplit.log` / `UnrealTournament.log` are
  from run6 (copies in `work/m6/run6/`, gitignored).
- **Agent coordination rule:** only one agent may install or launch the game at a time; `work/m6/launch.ps1` refuses
  unless BUILD-INFO matches `VERSION` and while any UE4-Win64-Shipping.exe runs.
