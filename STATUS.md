# STATUS

## Current state

**Build 0.0.0.11 on `main`, installed in `Plugins\UTSplit`.** M1-M3 complete (on by default; hold A on a free pad joins
with a profile picker; per-player Start menus, profiles, Controls / Button bindings; match options with one restart;
layouts; right-stick aim model + optional aim assist; LAN client split-join and listen host). 0.0.0.10 input fixes after
Austin's first pad test: pad look up/down no longer inverted, RB = next / LB = previous weapon, "Player 1 uses" defaults
to Gamepad (a 0.0.0.9 settings.txt is migrated once), a pad cursor for UT's own menus (P1's right stick, A/RT click, LT
right click, B = Esc; only with a UT menu open and the game window in front), and "(host)" menu rows for the lowest pad
player when P1 is keyboard+mouse. 0.0.0.10-mo match options (merged in 0.0.0.11): Quick match (random map; first row of the
host's pause page and of Match options, `-utsplit_quick=1`, `utsplit.quick`), map list grouped Small / Medium / Large /
Other, 14 new rows (weapons, spawn weapons, infinite ammo, health, self/fall damage, god mode, spawn protection,
power-ups, weapon stay, low gravity, player speed, mercy, overtime). 0.0.0.11 fixes: the pad cursor always releases a
button it pressed and never clicks outside UT's client area; Mercy rule "Default" (no forced `?MercyScore=0`); the
plugin-held match extras stop when the game returns to the main menu. **Not agent-verified:** the pad cursor actually
moving/clicking (the game window was never in front during agent runs), real pads on any 0.0.0.10/11 item.

**Known problem:** "GameThread timed out waiting for RenderThread after 30 s" (engine fatal) seen in M2 runs only; not
seen since (M3, 0.0.0.10, 0.0.0.10-mo, 0.0.0.11 runs). Next steps 2.

## Last round

2026-11-13, three pieces, merged on `main` as **0.0.0.11** (merge commit 12b0fbf).

- **Input fixes (0.0.0.10, `main`, evidence `work/m4/input/SHOTS.txt`):** pitch sign (the engine negates Gamepad_RightY;
  aim.cpp undoes it: P2 stick up +15.31 deg), RB/LB swap for players whose input we rebuild (P1's live stock mappings
  checked at 1 Hz), `p1_uses "pad"` default + `settings_version "2"` one-time migration, `cursor.cpp` (XInput for P1's
  pad, `UUTLocalPlayer::AreMenusOpen` at 10 Hz, foreground check, SendInput absolute moves; `-utsplit_cursor=0|post|log`),
  `Players_HostSlot()` "(host)" rows. Runs detected UT menus (main menu, end-of-match vote) but never emitted (window
  not in front). Incidents: an agent run read Austin's pads while he played Sifu; Esc injections left UT on its chat
  input; the two branch agents overwrote each other's installed build and one killed the other's UT -> launchers now
  check BUILD-INFO, runs use `-utsplit_cursor=log`, no Esc injection.
- **Match options (0.0.0.10-mo, branch `m4-matchopts`, evidence `work/m4/matchopts/SHOTS.txt` runA-C):** quick match
  (menu / pause page / console; random small maps, current excluded), map size headers (asset registry player counts),
  the 14 rows with runtime-reflected offsets and two hooks (ModifyDamage, CheckRelevance); each row verified by log
  (health 50 on every spawn, god mode, gravity -2154 -> -1077, spawn weapons, UDamage removed, mercy 3 ...). Two crashes
  found and fixed on the way. Not verified: falling damage, Overtime/Mercy ending a match, LAN host with the new rows.
- **Integration (this round):** conflicts in CHANGELOG / STATUS only; overlay.cpp auto-merged and was then combined by
  hand: Quick match is the first row of the **host slot** (P1, or `Players_HostSlot()` with a kbm P1), Start opens on
  the row below it, and `MatchOpts_Quick` lets the "(host)" pad player act for P1. Review fixes: `cursor.cpp`
  ReleaseAll always sends the up for a button we put down (in front or not); a press is skipped (and logged) when the
  Windows cursor is outside the game window's client area or over another window. `matchopts.cpp`: Mercy "Default"
  (-1: no `?MercyScore`, the row shows UT's CDO value, e.g. CTF 5); extras (`gForceOn`) cleared when the main menu is
  reached outside our own travel (`-utsplit_map=last` keeps them through its one menu). DESIGN §2.1 / §6.6 updated.
- **run1** (`work/m4/integration/SHOTS.txt`, 4 min, Austin's own settings.txt): migration "kbm -> pad" logged, "P1 uses
  pad", net ready / offsets ok, "matchopts: hooks prepared: ModifyDamage 1, CheckRelevance 1"; `-utsplit_quick=1` ->
  DM-Chiller (small); pad 0 Start -> Player 1 page with Quick match first and Resume selected (shot01); Match options
  page (shot02); P2 joined by hold A; P2 NextWeapon=RB; P2 pitch +15.31 / -15.31; health 50 -> `utsplit.quick` (our
  travel) -> every spawn 50, P1/P2 pawns Health 50 (shot04); `disconnect` -> "main menu: extras no longer in force". No
  crash. Austin's Saved\UTSplit restored byte-identical afterwards (the matchopts.txt the run created was deleted).
- **Not verified:** pad cursor moves/clicks and the two cursor fixes' emit paths (need the window in front), a match
  started from UT's own menu after the extras were cleared, Mercy Default in a team mode (compile + DM run only), the
  "(host)" Quick match row with a kbm P1 (code path only), real pads.

## Next steps

1. **Austin, pad pass for 0.0.0.11 (about 60 min), ordered by what your first test hit.** Launch with your shortcut
   (`-playoffline`), no other switches. Your settings.txt (still `p1_uses "kbm"` without a version) switches to
   "Player 1 uses: Gamepad" on this first launch, once. If you turned **Invert** on in 0.0.0.9, turn it **off**.
   - [ ] **Login:** UT4UU "account expired / Renew" = a stale token for the community master server
     (master-ut4.timiimit.com): in the login dialog remove the account and re-add it with a fresh code from
     ut4.timiimit.com ("Get Code"). Editing Engine.ini does not help. `-playoffline` skips the login for local play.
   - [ ] **Pad cursor in UT's menus** (P1's right stick moves the mouse cursor, A or RT = click, LT = right click, B =
     Esc): main menu -> start a game with the pad alone; pre-match lobby "Start"; end-of-match map vote / next-map
     screen; "Play again". Cursor speed row (Splitscreen settings) 50 % / 200 %.
   - [ ] **Cursor safety:** with UT's menu open, Alt-Tab to another window: the pad must not move the Windows cursor or
     click; holding A while switching away must not leave the mouse button stuck; a click with the cursor on UT's title
     bar / another monitor does nothing. In a match without a UT menu, and with our own Start menu open: no cursor.
   - [ ] **Look up/down:** Invert Off -> stick up looks up for P1 (pad) and P2..P4; Invert On reverses it.
   - [ ] **Shoulders:** RB = next weapon, LB = previous for every pad player (P1 too); "Reset buttons" keeps that.
   - [ ] **P1 on pad + Match options:** pad 0 drives P1 (no idle top-left view); Start opens "Player 1" with Match
     options and Splitscreen settings; keyboard + mouse still move P1; second / third pad hold A -> Player 2 / 3.
     (Optional: "Player 1 uses: Keyboard + mouse", relaunch: pad 0's menu shows "Quick match", "Splitscreen settings
     (host)", "Match options (host)"; switch back afterwards.)
   - [ ] **Quick match:** Start -> first row "Quick match (random map)" (menu opens on Resume) -> a different small map,
     same options, everyone stays.
   - [ ] **New rows:** Weapons Random / one weapon only; Player weapons at spawn All; Infinite ammo; Player health 50
     (HUD after a respawn, survives a Quick match); God mode P2; Self-damage Off (rocket jump); Falling damage Off; Low
     gravity; Player speed 150 %; Spawn protection 5 s; Weapon stay Off; Power-ups Off (next map); TDM/CTF Mercy rule
     3 ends at a 3 lead ("Default" shows UT's own value); Overtime Off -> a tie ends as a draw. Save / Select a set.
     Then End game and start a match from UT's own menu: it plays vanilla (no health 50 etc.).
   - [ ] **Map headers:** Change map list grouped Small / Medium / Large / Other; name any map in the wrong group.
   - [ ] **Aim feel** (320/200 deg/s, curves, turn boost, zoom sensitivity, smoothing) and the weapon wheel on D-pad up.
   - [ ] **Aim assist** Low / Standard (marker "+", slows near a visible bot, follow not too strong close up).
   - [ ] **Leave / rejoin:** Leave game or Back+Start 2 s closes only that view; hold A rejoins with the last profile.
   - [ ] **LAN, two PCs** (both with UTSplit 0.0.0.11, then PC B stock; firewall UDP 7777 on PC B): PC B hosts
     (`open DM-Chill?listen?Game=DM`), this PC `open <PC B IP>`, hold A -> P2 joins PC B's match with its name; each
     extra player moves/dies/respawns, Suicide works, Match options "host only"; P2 leave/rejoin; PC B map change ->
     extra players come back with names; swap roles: this PC hosts, Match options change map with bots -> both travel.
     Keep both PCs' `UnrealTournament.log` + `UTSplit.log` if anything drops.
   - [ ] **Online community server try** (your call, see Open questions): 2 local players on one community server;
     note what the server does and keep both logs.
2. **Render-thread timeout** (`work/m2/t2t3/run1-hang`, `work/m2/integration/run1-hang`, `run2/watchdog.txt`): compare
   plugin-free vs. installed runs of 20+ min, full process dump at a stall (watchdog + `rundll32 comsvcs.dll,MiniDump`).
   If Austin's passes never show it, treat it as an agent-launch artefact.
3. Optional agent re-runs, only when Austin is away (no game running, desktop idle): (a) pad cursor with emit on
   (`-utsplit_cursor=log` removed; `utsplit.cursortest`, `utsplit.cursorbtn a` on a main-menu button, a click with the
   cursor parked outside the client rect -> "click skipped"); retry `-utsplit_cursor=post` if SendInput does not reach
   Slate. (b) LAN pair (`work/m3/lan/launch.ps1`) for the net.cpp review fixes. (c) a TDM match with Mercy Default, and
   a match started from UT's own menu after `disconnect` (extras vanilla).
4. Tuning after Austin's pass: assist bubble/strengths, the "+" position, flick threshold, cursor speed.

## Open questions

- ~~EULA~~, ~~Launching~~, ~~Source access~~: answered 2026-10-17 (see memory).
- ~~Join only with `-utsplit=1`?~~ answered: **on by default** since 0.0.0.8.
- ~~Player 1 input default~~: **decided 2026-11-13: Gamepad.** A settings.txt without `settings_version "2"` saying
  "kbm" is migrated once. *Default: keep; a keyboard-only player switches back in Splitscreen settings.*
- **Austin's settings.txt** says `p1_uses "kbm"` (rewritten 17:16 by an agent run, then restored from his 0.0.0.9
  backup). It has no `settings_version`, so the migration switches it to pad on his next launch; the integration round
  left it unchanged. *Default: nothing to do.*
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
- **Keep UT4UU installed?** *Default: keep* (we only call AreMenusOpen; UT4UU hooks it).
- **Leave `Plugins\UTSplit` installed between rounds?** *Default: yes* (`scripts\install.ps1 -Uninstall` removes it).
- **Map list size:** up to 63 maps per game type on the list page. *Default: leave it.*

## Live claims

- `Plugins\UTSplit` = **0.0.0.11** from `main` (BUILD-INFO "built 2026-11-13 17:46:41 from commit 12b0fbf"; later
  commits change docs / `work/` only).
- Nothing running: no UT process, SteamVR or scheduled task of this round (`utsplit-m4int` deleted). Worktree
  `build\wt-mo` removed; branch `m4-matchopts` kept (merged).
- `Documents\UnrealTournament\Saved\UTSplit`: Austin's settings.txt and profiles\_guest.txt as before the run (hashes
  equal; backup `work/m4/integration/austin-saved-backup/`, gitignored); matchsets empty; no matchopts.txt.
- **Agent coordination rule:** only one agent may install or launch the game at a time (one Plugins dir, one Saved dir,
  one UTSplit.log). The guard is the launchers' VERSION check (`work/m4/input/launch.ps1`,
  `work/m4/integration/launch.ps1` refuse to launch unless the installed BUILD-INFO matches `VERSION`, and refuse while
  any UE4-Win64-Shipping.exe runs). A branch agent must not install or launch while another agent's build is installed
  or running, and never kills a UT process it did not start.
