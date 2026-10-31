# STATUS

## Current state

**M1 and M2 are complete on `main` (2026-10-18, build 0.0.0.7, installed in `Plugins\UTSplit`).** With `-utsplit=1`
in a match: hold A on a free pad to join (picker: Guest / profiles / New profile with on-screen keyboard); Start opens
that player's own menu in its own view (Resume, Switch team, Controls, Profile, Splitscreen settings (P1), Match
options (P1; P2..P4 greyed "host only"), Suicide, Leave game / End game). Profiles (`Saved\UTSplit\profiles`) carry
FOV, invert, look sensitivity, auto switch, inner deadzone, crouch hold/toggle and pad bindings. Splitscreen settings
(`Saved\UTSplit\settings.txt`): Two players top/bottom or side by side (live; survives the match-options travel and
join/leave), Three players wide view top/bottom, join button / hold time / hint, max players, Player 1 uses (next
launch), Guest defaults. Match options: map, game type, time, goal, bots, skill, respawn, armor, team rows, Instagib /
Weapon arena / Game speed / Big head, saved sets; leaving with changes restarts once via `open` and every player comes
back. Controls / Button bindings per player (P2..P4; a rebind swaps and applies to that player's PlayerInput only).
Leave by menu or Back+Start 2 s; rejoin by hold A. One overlay page API (`FUTSExtProvider`, DESIGN §5.4).

**Known problem:** "GameThread timed out waiting for RenderThread after 30 s" (engine fatal, the game closes), seen
three times on 2026-10-17/18 about 3-7 min into windowed agent runs, with or without a menu open. Next steps 3.

## Last round

M2 integration (2026-10-18, Opus executor): merged `m2-settings` (T2 splitscreen settings + layout hook, T3
Controls/Buttons) into `main` (T1 match options) as 0.0.0.7, merge commit fbc9c0b.

- **Conflicts:** overlay.cpp/.h had two page APIs. Kept main's `FUTSExtProvider` (string values + Change(dir), Left,
  keyboard, EntryReason) and extended it with what T2/T3 needed: bound CHOICE/SLIDER rows (the overlay steps the
  module's variable, then calls Change), an ACTION-row value column, `Key` (button capture) and `Capturing` hooks,
  `UTSplit_ExtAdd/OverlayTopPage/PageRegistered`. settings.cpp and controls.cpp ported onto it. Page ids no longer
  collide (both branches used 100+): match 100..119, settings 120, controls/buttons 130..133. UTSplit.cpp: one
  `UTS_MAX_CMDS = 192` / `UTS_CMDLIST_CHARS` constant, both Exec bridges and both init paths. build.ps1 builds all
  8 files. CHANGELOG folded into `## 0.0.0.7`. Worktree removed, branch `m2-settings` kept.
- **Review fix:** a Buttons-page capture is now cleared when its page leaves the stack (B, Start, leave, travel).
- **Sanity:** the layout hook re-applies on every `UpdateActiveSplitscreenType` (UT's virtual, run by every
  `LayoutPlayers`), so the split type survives travel and join/leave (verified). Files only under `Saved\UTSplit\`.
  Controls apply paths null-check LP/PC/PlayerInput; players.cpp closes a slot's menu before removing its player.
- **Verified by run** (`work/m2/integration/SHOTS.txt`): run2 drove all 67 steps: side by side; match options map +
  Bots 2->1 (applied now) -> one travel -> still side by side, 2 views, auto start fired; P2 Controls > Buttons:
  Jump -> B swapped, Reset; Profile page; Leave game -> rejoin by hold A -> P2's menu in P2's (right) cell. Then the
  render-thread timeout closed the game ~7 min in, idle, no menu open. run1 died the same way at ~3 min (P2's
  Controls page open). The ">= 5 min, no crash" criterion is NOT met.
- **Solo control** (one player, `-utsplit=1 -utsplit_start=1`, no joins, no menus, `work/m2/integration/control`):
  the same timeout after ~2.5 min (00:28). The old 0.0.0.6 build (main before this merge, which ran 6 min clean at
  23:24) hung too at 00:37, right after a 38 s load of UT-Entry (normally 0.6 s). A plugin-free main-menu run
  (`install.ps1 -Uninstall`) stayed up 7.5 min (weak control: no match). Conclusion: the machine/GPU state since
  ~23:35, not the M2 code; 0.0.0.7 reinstalled afterwards. Logs in `work/m2/integration/control/`.

## Last round (m3-lan)

M3.3 LAN (2026-10-31, Opus executor, branch `m3-lan`, worktree `build/wt-lan`, build `0.0.0.8-lan`). New module
`src/UTSplit/net.cpp/.h`; small hooks in UTSplit.cpp (add/remove/ready/name paths), players.cpp (join budget check),
matchopts.cpp (listen gate + ServerTravel, `utsplit.mo travel`), overlay.cpp (Suicide/Switch team via net.cpp).
- **Works (verified, `work/m3/lan/run4/NOTES.txt` + shots; run3 for the first half):** this box as a LAN **client**: hold A
  joins P2/P3 on the remote listen server as separate players (engine split-join, P1's net id, name pushed, no StatsID),
  own views and pawns, Suicide over the network, Match options greyed "host only"; the host's match restart moves the
  client and both split players come back; P2 "Leave game" removes only P2 on the host (a UTSplit host drops the child
  connection), P2 rejoins and binds correctly; 5 min stable with 3 local players. Connected via the LAN address
  10.0.1.174, not 127.0.0.1.
- **Host side:** listen-server local players needed `?VersionCheck=1` (UT refuses the login otherwise): fixed and verified
  (run1, PC + pawn). Host match options use `ServerTravel` (clients follow, verified). Found: UT's `?BotFill=N` caps
  logins at N, which refused the split players after the travel and dropped the whole client (run3); a listen host now
  keeps >= 10 slots (verified run4).
- **Test limits:** two instances on one box = headless `-nullrhi` listen host + windowed client. A `-nullrhi` UT match
  host crashes (`Assertion failed: RenderTarget`, Canvas.cpp:260: scoreboard minimap / Link+Shock weapon screens), so the
  test host ran with P1 as spectator, HUD hidden and rocket arena; `-server` does not work in the shipping exe. Not
  verified: a windowed listen host with remote clients, a host without UTSplit, a logged-in P1, a second PC.
- Shared install: the aim-feel agent installs `main`'s build before each of its runs; this branch installed
  `0.0.0.8-lan` right before each LAN run. At 00:39 someone used a real pad on the run2 client and quit it.

## Next steps

0. **Austin, LAN check with a second PC (m3-lan build, ~30 min).** Both PCs need UT4 with UTSplit `0.0.0.8-lan` (or later)
   in `Plugins\UTSplit` for the full test; then repeat the join/leave items with PC B on stock UT (no UTSplit) to see the
   stock-host behaviour. Allow UT4 through Windows Firewall (UDP 7777) on PC B.
   - [ ] PC B: start UT (`UE4-Win64-Shipping.exe UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal`),
     host a listen game (UT's Create game, or console `open DM-Chill?listen?Game=DM`). Note PC B's LAN IP.
   - [ ] This PC: launch with `-utsplit=1` (pads connected), console `open <PC B IP>` (or UT's LAN server list).
     Expect: you are in PC B's match.
   - [ ] Hold A on a second pad -> picker -> Guest or a profile -> your view splits; PC B's scoreboard shows the new player
     with its name (on a stock PC B a space is dropped: "Player2"). Third pad: three views.
   - [ ] Each extra player moves, shoots, dies and respawns; Start opens its own menu; Suicide works; Match options on
     this PC are greyed "host only"; Splitscreen settings still work.
   - [ ] P2 Leave game (or Back+Start 2 s): only P2's view closes, P1/P3 stay connected. With UTSplit on PC B, P2 also
     leaves PC B's scoreboard at once; with stock UT on PC B it stays there idle until the next map (expected).
   - [ ] Hold A again: P2 rejoins in its own view. On a stock PC B, more than 5 joins per map shows "Server limit: no
     more joins until the next map" (by design: one more could drop everyone on this PC).
   - [ ] PC B changes map / restarts: this PC follows and the extra players come back by themselves.
   - [ ] Swap roles: this PC hosts (`-utsplit=1`, console `open DM-Chill?listen?Game=DM`), join P2 locally, PC B joins
     from its menu; play 5 min; this PC's Match options change map -> both PCs travel, nobody is dropped.
   - [ ] If anything drops the connection, keep both PCs' `Saved\Logs\UnrealTournament.log` and `UTSplit.log`.

1. **Austin, pad pass for 0.0.0.7 (about 40 min).** Connect 2-3 pads. Launch `work\m2\integration\run1\run.cmd`
   with the `-utsplit_cmds=...`, `-utsplit_cmddelay` and `-utsplit_cmdgap` args deleted (keep `-utsplit=1
   -utsplit_start=1`; drop `-utsplit_p1=pad` for the keyboard-P1 items). Delete
   `Documents\UnrealTournament\Saved\UTSplit\settings.txt` first if one exists.
   - [ ] Join: touch a pad -> "Player 2: hold A to join" in your view; a short A tap does nothing; hold A ~0.7 s ->
     picker in the bottom half of your view; Guest -> Player 2 joins (bottom view). Third pad -> Player 3 (3 views).
   - [ ] Picker: "New profile..." -> keyboard (D-pad/stick moves and wraps, holding repeats, A types, X deletes,
     Y space, L3 shift, Start done); empty or existing name keeps the keyboard open with a note; B -> back to the
     picker; B/Start in the picker cancels the join. Your name shows on the scoreboard.
   - [ ] Menus: Start on each joined pad opens only that player's menu in its own view; D-pad/stick one row per
     flick, holding repeats; A select, B back, Start closes; the pawn stops while the menu is open; Esc still opens
     UT's menu; with `-utsplit_p1=pad`, pad 0 Start opens "Player 1" and UT's menu does not open.
   - [ ] Suicide respawns only that player. TDM (`?Game=/Script/UnrealTournament.UTTeamDMGameMode` in
     `-utsplit_map`): Switch team moves that player.
   - [ ] Leave: Leave game -> confirm -> that view closes; Back+Start 2 s (also with the menu open) leaves too. Hold A
     again -> rejoins with the pad's last profile preselected and its settings back. P2 leaves while P3 stays, then
     rejoins: P2's menu opens in P2's own cell.
   - [ ] Profile page (P2+): Invert look, Field of view, Look sensitivity take effect at once; Switch profile, Save as
     new profile, Delete a profile (own -> "You go on as a Guest"); a profile in use is greyed "(player N)" in
     another pad's picker. P1's Profile row is greyed "UT's own".
   - [ ] Guest defaults: P1 Splitscreen settings > Guest defaults > Invert On -> a new Guest starts inverted.
   - [ ] Splitscreen settings (P1): Two players Side by side re-lays at once (left/right), back to Top/bottom; with 3
     players, Three players wide view top/bottom; Join by Press joins on a tap; Max players 2 blocks a third pad.
   - [ ] Match options (P1): values match the running game; change map + game type + Bots + Instagib -> "On
     leaving: ..." -> B -> one restart, everyone back with their views and profiles, side by side kept. In DM, Time
     limit / Goal / Bots apply at once. Weapon arena + Game speed 150 %. Save / Select / Delete a set; Reset to
     defaults. CTF lists CTF- maps, Blitz FR- maps.
   - [ ] P2 Controls: Look sensitivity, Invert, Inner deadzone, Crouch Toggle (press to crouch, press again to
     stand), FOV, Auto switch, Reset. Button bindings: A on Jump, press B -> "Jump: B (swapped with A)"; B now jumps
     for P2 only (P1 unchanged); Start cancels a capture; Reset buttons.
   - [ ] 10-minute DM with 2-3 players: no crash, no stuck buttons after closing a menu, and **watch for the
     render-thread timeout** (the game freezes ~30 s, then closes): if it happens, note the time and what was on
     screen and keep `Saved\Logs\UnrealTournament.log`.
   - [ ] P1's own UT settings (Esc menu) are unchanged after the session.
2. **M3 per DESIGN §10:** right-stick aim feel (reference curves / boost / zoom in `InputAxis`), aim assist (local
   only, default Off), LAN listen-server join with extra local players.
3. **Render-thread timeout** (`work/m2/t2t3/run1-hang`, `work/m2/integration/run1-hang`, `run2/watchdog.txt`): three
   times in the integration runs plus every A/B control after 23:35 on 2026-10-17, including the pre-merge 0.0.0.6
   build that ran clean at 23:24 (and once at 23:37 in the T2/T3 run1); a 15-min run at 23:39 was clean. During
   the stall one thread spins at 100 % CPU while the game thread waits. Not tied to a page or to M2 code (Last
   round). Next: compare plugin-free (`install.ps1 -Uninstall`) vs. installed runs of 20+ min while
   Austin is at the PC (display awake), and take a full process dump at the stall (watchdog +
   `rundll32 comsvcs.dll,MiniDump`) to name the spinning thread's code. If Austin's pad pass never shows it, treat
   it as an agent-launch/environment artefact.

## Open questions

- ~~EULA~~ answered 2026-10-17: Austin OK'd; `bFirstRun=False` set in
  `Documents\UnrealTournament\Saved\Config\WindowsNoEditor\Engine.ini`.
- ~~Launching~~ answered 2026-10-17: Austin OK'd agent launches into the
  desktop session via the one-shot `schtasks /it` pattern (windowed only).
- ~~Source access~~ answered 2026-10-17: Austin linked Epic and GitHub;
  `EpicGames/UnrealTournament` and `UnrealEngine` are readable with `gh`.
  The build stays header-free (the source is used for reading layouts).
- **Keep UT4UU installed?** *Default: keep it.* No conflict so far. We hook Tick, Exec, `UGameViewportClient::InputKey`
  and `InputAxis`, and a few UT name and menu functions.
- **Leave `Plugins\UTSplit` installed between rounds?** *Default: leave it installed.* It does nothing without the
  `-utsplit*` switches (its hooks pass through). `scripts\install.ps1 -Uninstall` removes exactly that folder.
- **Join only with `-utsplit=1`?** *Default: yes for now* (installed = inert). Once M1 is done, decide whether join
  is on by default.
- **Test profiles in your Documents?** The agent runs create profiles in your real
  `Saved\UTSplit\profiles`. *Default: agent runs delete their test profiles afterwards (as done for "Ann").*

- **Match-options test files?** Agent runs delete their test sets and `matchopts.txt` from your Documents
  (done for run1; a copy is in `work/m2/t1/run1/`). *Default: keep doing that.*
- **Map list size:** your install has 129 maps; the list page shows up to 63 per game type (<> cycles all).
  *Default: leave it; add paging if you want.*
- **Menu size / Allow aim assist rows** (DESIGN §7) are not built. Needed? *Default: no until M3.*

- **LAN split-join net id** (m3-lan): extra players on a LAN client log in with P1's net id (like UT's casting guide),
  so a host without `-Lan` cannot refuse them as "NOTLOGGEDIN" (which would drop P1 too). Side effect on the host: they
  share P1's id (stats / inactive-player bookkeeping). *Default: keep P1's id; `-utsplit_splitid=own` restores the stock id.*
- **LAN host player cap** (m3-lan): a listen host with UTSplit raises UT's BotFill-based player cap to at least 10.
  *Default: keep (otherwise split players can be refused and the whole client dropped).*
- **Online servers** (m3-lan): nothing was changed for Epic/online/hub play; split-join to an internet server is
  untested and not intended. *Default: LAN/listen only; Austin decides before any online use.*

## Live claims

- `Plugins\UTSplit` = main's 0.0.0.8 (commit 7dc6792, built 00:48:57) reinstalled by the m3-lan agent at the end of its
  round; `0.0.0.8-lan` is NOT installed. No game processes or servers left running by m3-lan.
- Worktree `build/wt-lan` on branch `m3-lan`, committed and clean, waiting for the lead's merge (do not delete it first).
