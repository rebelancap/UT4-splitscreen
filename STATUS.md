# STATUS

## Current state

**Build 0.0.0.10 on `main`** (input fixes after Austin's first real pad test), on top of M1-M3 (0.0.0.9: join by hold A,
per-player menus/profiles/controls, match options, layouts, right-stick aim model + aim assist, LAN client/host). New in
0.0.0.10: pad look up/down is no longer inverted (the engine negates Gamepad_RightY at the viewport); RB = next weapon /
LB = previous for pad players; **"Player 1 uses" defaults to Gamepad** (pad 0 = P1 with its own Start menu, keyboard +
mouse still drive P1; a 0.0.0.9 settings.txt is migrated once); a **pad cursor for UT's own menus** (P1's right stick
moves the Windows cursor, A/RT click, LT right click, B = Esc, only while a UT menu is open and the game window is in
front); with a keyboard+mouse P1 the lowest pad player gets "Match options (host)" / "Splitscreen settings (host)".
Pitch, shoulders, P1-pad default and keyboard-in-pad-mode are verified by run; **the pad cursor's actual cursor
movement / clicks are NOT verified by an agent** (Austin was at the PC; the game window was never the foreground
window, so by design nothing was emitted) — it is in Austin's checklist.

**Known problem:** "GameThread timed out waiting for RenderThread after 30 s" (engine fatal) seen in M2 runs; not seen
since (M3, 0.0.0.10 runs). Next steps 4.

## Last round

0.0.0.10 input fixes (2026-11-13, Opus executor, on `main`; evidence `work/m4/input/SHOTS.txt`). Austin's first real pad
test of 0.0.0.9 (3 pads, his + a friend's): join/three views/menus worked; problems: UT's menus not drivable by pad (he
used the mouse), his kbm P1 sat idle top-left, pads looked inverted, LB/RB felt swapped, no Match options without a pad
P1, nobody could use UT's next-map screen.

- **Pitch:** `FSceneViewport::OnAnalogValueChanged` (UE 4.15) passes `-value` for Gamepad_RightY (XInput: up = +), and
  0.0.0.9's aim model used it as "+ = up". aim.cpp now negates it. run1: P2 stick up +15.31 deg pitch, down -15.31,
  Invert on: up -14.99; P1 (pad) up +15.31 / down -15.31. A real pad in run1-aborted logged "RS-Up pressed" with
  RightY -0.34 (live confirmation).
- **Shoulders:** UT's GetDefaultGameActions has NextWeapon = LB, PrevWeapon = RB. Finding: P1's *live* PlayerInput (stock
  UT) already has NextWeapon = RB; only our P2..P4, whose input is rebuilt by `ApplyInputSettings(GameActions)`, got LB =
  next. controls.cpp now swaps exactly that stock pair for players without their own table (and in "Reset buttons");
  run1: P2 "NextWeapon=RB PrevWeapon=LB; live pad mappings: NextWeapon=RB PrevWeapon=LB". P1 on a pad: a 1 Hz check
  swaps P1's live mappings only if they are the stock LB-next pair (no-op on this install).
- **P1 default pad:** settings default `p1_uses "pad"`; files without `settings_version "2"` that say "kbm" (0.0.0.9
  wrote it as the default) migrate once. run1 (no settings.txt): "P1 uses pad", CDO offset 0 at startup (same launch),
  pad 0 Start -> Player 1 page with Match options + Splitscreen settings (shot01), keyboard W moved P1 (pawn
  -400,-3300 -> -3115,-571), hold A on pad 1 -> P2.
- **Pad cursor (`cursor.cpp`):** XInputGetState for P1's pad, exported `UUTLocalPlayer::AreMenusOpen` (called at 10 Hz,
  not hooked), foreground check, `SendInput` absolute moves clamped to the client area; `-utsplit_cursor=0|post|log`.
  In run1 (a match): AreMenusOpen 0, nothing emitted; the window was never in front during any run.
- **Host fallback:** `Players_HostSlot()` (players.cpp) + overlay.cpp/settings.cpp; matchopts.cpp unchanged.
- **Incidents:** run1-aborted — Austin was playing Sifu with his pads; our background UT read them (his B cancelled a
  join, his Start opened our menu); killed, waited for Sifu to close. Austin later saw the 16:55 run stuck on UT's chat
  input after the driver's Esc injections; the driver no longer injects Esc and agent runs use `-utsplit_cursor=log`
  (detect only). The m4-matchopts agent installed its `0.0.0.10-mo` build into the same Plugins folder during my runs
  (one of my runs used its DLL: discarded); `work/m4/input/launch.ps1` now refuses to launch unless the installed
  BUILD-INFO matches VERSION.
- **Later runs (detect-only, `-utsplit_cursor=log`, <= 3 min):** run3: AreMenusOpen = 1 in UT's main menu and on the
  end-of-match map vote (MapVoteHappening), 0 in the match; nothing emitted. run4 (`-utsplit_p1=kbm`, Austin's 0.0.0.9
  settings copy): "migrated ... kbm -> pad" logged, P2 (pad 0) menu shows "Splitscreen settings (host)" and "Match
  options (host)" (shot02). No crash / render-thread timeout in any run (run1 8 min). At 17:08 the agent killed the
  m4-matchopts agent's UT instance (pid 16656) by mistake, believing it was its own; the orchestrator now serialises
  game runs between the two agents.
- **Not verified:** the pad cursor moving / clicking in UT's menus (window never in front while Austin used the PC), UT's
  Esc menu with a pad cursor, a real pad on any 0.0.0.10 item, P1's live shoulder swap path (no-op here: P1's stock
  mappings are already RB-next).

## Next steps

1. **Austin, pad pass for 0.0.0.10 (about 40 min).** Launch with your shortcut (`-playoffline`), no other switches. Your
   0.0.0.9 settings.txt switches to "Player 1 uses: Gamepad" on the first launch (once). If you turned **Invert** on in
   0.0.0.9 to fix the inverted look, turn it **off** (Controls / Profile page; Guest defaults too). Passed in your
   2026-11-13 test and not repeated here: hold-A join, three views, per-player menus.
   - [ ] **Pad cursor, main menu:** with a pad as P1, the right stick moves the mouse cursor over UT's main menu
     (speed: about one screen height per second at full tilt; small tilts are slow); A or RT clicks a button; LT =
     right click; B = Esc (backs out of a submenu/dialog). Start a match from the menu with the pad alone.
   - [ ] Cursor speed row (Splitscreen settings): 50 % / 200 % change the speed in UT's menu.
   - [ ] **Safety:** with UT's menu open, switch to another window (Alt-Tab / Parsec / Sifu): the pad must NOT move the
     Windows cursor or click anything while UT is not the active window. Back in UT it works again.
   - [ ] In a match without a UT menu the right stick only aims (no cursor). Our own Start menu open: no cursor either.
   - [ ] **End of match:** when the match ends, the map vote / next-map screen and "Play again" are clickable with P1's
     pad cursor. The pre-match lobby "Start" too (if your match shows one).
   - [ ] UT's Esc menu (keyboard Esc in a match): pad cursor works there too; tell us if Esc instead toggles the
     scoreboard/chat (agent runs saw Esc = interactive scoreboard).
   - [ ] **Look up/down:** Invert Off -> stick up looks up for P1 (pad) and P2..P4; Invert On reverses it.
   - [ ] **Shoulders:** RB = next weapon, LB = previous weapon for every pad player (P1 too). "Reset buttons" keeps that.
   - [ ] **P1 on pad by default:** pad 0 drives P1 (no idle top-left view); Start on pad 0 opens "Player 1" with Match
     options; keyboard + mouse still move P1; hold A on a second / third pad joins Player 2 / 3.
   - [ ] **Keyboard + mouse host fallback:** Splitscreen settings "Player 1 uses: Keyboard + mouse", relaunch: pad 0 joins
     as Player 2 and its Start menu shows "Splitscreen settings (host)" and "Match options (host)"; P3's menu does not.
     Switch back to Gamepad afterwards (next launch).
   - Still open from the 0.0.0.9 list (not covered by your test): aim feel / curves / boost / zoom, weapon wheel on
     D-pad up, aim assist + marker, Menu size, "Splitscreen: Disabled", Suicide / Switch team, Leave + rejoin, Profile
     page, Two/Three-player layouts, Match options restart with everyone, Button bindings, 10-minute DM without the
     render-thread freeze, P1's own UT settings unchanged.
2. **Agent (next round), pad cursor by run:** only when Austin is away (no other game running, desktop idle): launch
   `work\m4\input\run2\run.cmd` with `-utsplit_cursor=log` replaced by nothing, check "cursor: ACTIVE" and `utsplit.cursortest`
   deltas + a click via `utsplit.cursorbtn a` on a known main-menu button (screenshot). If SendInput does not reach
   Slate, retry with `-utsplit_cursor=post`.
3. **Austin, LAN check with a second PC (0.0.0.10, ~30 min).** Both PCs need UT4 with UTSplit 0.0.0.10 in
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
4. **Render-thread timeout** (`work/m2/t2t3/run1-hang`, `work/m2/integration/run1-hang`, `run2/watchdog.txt`): not seen
   in any M3 run. Next: compare plugin-free vs. installed runs of 20+ min while Austin is at the PC, and take a full
   process dump at the stall (watchdog + `rundll32 comsvcs.dll,MiniDump`). If Austin's passes never show it, treat it
   as an agent-launch/environment artefact.
5. Tuning after Austin's pass: assist bubble/strengths and follow on close targets, the "+" position (it overlaps UT's
   small player list top right in a 2-player split), flick threshold.
6. Optional agent LAN re-run of the merged build (`work/m3/lan/launch.ps1` with a 0.0.0.9 client/server pair) to cover
   the net.cpp review fixes (client leave, server leave, cap after travel, names after travel).

## Open questions

- ~~EULA~~, ~~Launching~~, ~~Source access~~: answered 2026-10-17 (see memory).
- ~~Join only with `-utsplit=1`?~~ answered: **on by default** since 0.0.0.8.
- ~~Player 1 input default~~: **decided 2026-11-13: Gamepad** (0.0.0.10). A 0.0.0.9 settings.txt saying "kbm" is
  migrated to pad once (0.0.0.9 always wrote "kbm" as the default, so a real choice cannot be told apart). *Default:
  keep the one-time migration; a keyboard-only player switches back in Splitscreen settings.*
- **Gamepad on this PC?** Answered in practice: Austin's real pads (2026-11-13). UT reads XInput pads even in the
  background, so a UT left open behind another pad game reacts to that game's input (Start opens our menu, B cancels a
  join picker). *Default: leave it (stock UE behaviour); agent runs only while no other game is running.*
- **Pad cursor input method:** SendInput with absolute moves (no pointer acceleration), only while UT is the
  foreground window. Unverified whether Slate reacts to it (it should: WM_MOUSEMOVE / button messages); fallback
  `-utsplit_cursor=post`. *Default: SendInput; switch the default to post if Austin's check fails and post works.*
- **Pad A also clicks in UT's menus:** UT's Slate might also treat pad A as "accept" on the focused widget (double
  action). *Default: keep A = click (reference); drop A if Austin sees double activations.*
- **Shoulders for a custom UT layout:** only UT's stock LB-next/RB-previous pair is swapped; a player who rebound
  weapons in UT's own menu keeps that. *Default: keep.*
- **Pad in keyboard+mouse mode:** a solo player who uses a pad while "Player 1 uses" is Keyboard + mouse does not drive
  P1 with it (the pad is held for joining). *Default: keep; such players use the (new default) Gamepad mode.*
- **Aim assist marker for P1:** P1 (pad) shows the "+" glyph but its scoreboard name (UT/Epic name) gets no " +".
  *Default: leave it.*
- **LAN split-join net id:** extra players on a LAN client log in with P1's net id. *Default: keep P1's id;
  `-utsplit_splitid=own` restores the stock id.*
- **LAN host player cap:** a listen host with UTSplit raises UT's BotFill-based cap to at least 10. *Default: keep.*
- **Online servers:** nothing changed for Epic/online/hub play. *Default: LAN/listen only; Austin decides before any
  online use.*
- **Keep UT4UU installed?** *Default: keep it.* No conflict so far (UT4UU hooks AreMenusOpen; we only call it).
- **Leave `Plugins\UTSplit` installed between rounds?** *Default: yes* (uninstall with `scripts\install.ps1 -Uninstall`).
- **Two agents, one game install:** parallel branch agents install into the same `Plugins\UTSplit` and share
  `Saved\UTSplit` and `UTSplit.log`. *Default: the orchestrator serialises game runs between agents; launchers check
  BUILD-INFO before launching.*
- **Map list size:** up to 63 maps per game type on the list page. *Default: leave it.*

## Live claims

- `Plugins\UTSplit` = **0.0.0.10** from `main` (BUILD-INFO "built 2026-11-13 17:10:09 from commit ab89317"; later
  commits change docs/`work/` only). The m4-matchopts agent's `0.0.0.10-mo` was installed over it once during this round;
  re-check BUILD-INFO before any test.
- No UT process, SteamVR or scheduled task of this round is running (task `utsplit-m4in` deleted).
- `Documents\UnrealTournament\Saved\UTSplit`: Austin's settings.txt and profiles\_guest.txt restored, hashes equal his
  originals (backup in `work/m4/input/austin-saved-backup/`, gitignored; his 0.0.0.9 test logs in
  `work/m4/input/austin-test-logs/`, gitignored). matchsets (empty) untouched.
