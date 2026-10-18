# STATUS

## Current state

**M2 T1 match options is on `main` (2026-10-17, build 0.0.0.6, branch `m2-match`).** P1's pause page has "Match
options": map / game type / time / goal / bots / skill / respawn / armor / team rows / Instagib / Weapon arena / Game
speed / Big head, Reset to defaults and saved sets. Leaving with changes restarts once via `open <URL>`; Time limit,
Goal score (DM/TDM/Duel) and Bots apply at once. Verified in a windowed run (`work/m2/t1/SHOTS.txt`). Details: DESIGN §6.

**M1 T1–T4 are on `main` (2026-10-17, build 0.0.0.5, installed in `Plugins\UTSplit`).** Join/leave, the per-player
overlay and profiles v1 run as one build.

- **Join:** with `-utsplit=1` in a match, holding A on a free pad reserves the next slot and opens "Player N - who's
  playing?" in P1's view (bottom half while P1 is alone, else centred in P1's view). Rows: Guest, saved profiles (in
  use by another player: greyed "(player M)"), "New profile..." (on-screen keyboard). The pad's last profile is
  preselected. A creates the player on the next tick; B/Start cancels and nothing is created.
- **Profiles** (`profiles.cpp`): text files in `Documents\UnrealTournament\Saved\UTSplit\profiles\<key>.txt`,
  plus `_guest.txt` (guest defaults) and `_padlast.txt` (XInput slot -> key). Fields: name, invert_look, fov (80-120),
  look_sens (0.25-3), auto_weapon_switch. Guest = "Player N" with a copy of the guest defaults.
- **UT side:** each extra player gets a duplicate of P1's `UUTProfileSettings` (`StaticDuplicateObject`) and then
  `ApplyAllSettings`. FOV goes to ConfigDefaultFOV + camera, invert/look sensitivity to that player's right-stick
  axis properties, auto switch to the profile object. P2..P4 can never save `user_profile_2.local` (save hooks).
- **Pause page:** Resume, Switch team (team games), "Profile: <name>" (P2+), Suicide, Leave game / End game. The
  Profile page has Switch profile, Keep my settings as a profile / Save as new profile, Delete a profile (confirm),
  Invert look, Field of view, Look sensitivity, Auto weapon switch. Edits apply at once; named profiles autosave 1 s
  later. P1's Profile row is greyed ("UT's own (Esc menu)").
- **Leave:** "Leave game" from the menu, or Back+Start for 2 s (also with the menu open).
- **Verified in windowed runs:** integration scenarios 1–8 and T4 run1 (`work/m1/t4/SHOTS.txt`).
- **Not verified:** real pads and real stick input (Austin's checklist below); Delete, Save as and switching between
  two named profiles were built but not driven by the scripted run.

S1/S2/T1 facts still hold:
- RCDATA 191 resource;
- `Exec` uses `this = GEngine+0x28`;
- InputKey/InputAxis `this` is the FViewportClient at UObject+0x28;
- `bOffsetPlayerGamepadIds` is set on the GameMapsSettings CDO.

## Last round

M2 T1 match options (2026-10-17, Opus executor), branch `m2-match`, build 0.0.0.6, merged into `main`.

- **Code:** new `matchopts.cpp/.h`. `overlay.cpp/.h`: a small external-page API (`FUTSExtProvider`, pages >= 100,
  choice / choice-menu / submenu rows, a keyboard for providers, `Left` when a page leaves the stack); the pause page's
  "Match options" row. `UTSplit.cpp`: `UTSplit_EngineExec` bridge, `MatchOpts_Tick/Exec`, `-utsplit_start` re-armed
  after every travel, scripted commands held during a travel (resume 20 s after the next match starts), up to 192
  commands, `-utsplit_map=last`.
- **Run1** (windowed, about 6 min, no crash, no engine errors), all passed: P2 joined; page shows live values; TDM +
  DM-Chiller + Bots 2 + Instagib -> leaving gave exactly one `open DM-Chiller?Game=...UTTeamDMGameMode?...?BotFill=4
  ...?Mutator=Instagib`; P2 kept its local player, auto start readied both, 2 views, scoreboard 2 humans + 2 bots;
  page again shows "(now)" values; Save "test" -> file; Reset -> defaults; Select "test" -> values back; Delete.
- **DESIGN corrections** (written into §6): local players survive `open` (no re-add needed); exported "now" setters
  exist (`AUTGameState::SetTimeLimit/SetGoalScore/SetRemainingTime`, `AUTGameMode::SetBotCount`); `BotFill` 0 means UT
  auto-fills, so Off = `ForceNoBots=1`; `StartArmor` is a bool; Blitz maps are `FR-`; Duel Showdown/Showdown names
  were swapped; no C++ Elimination mode; Instagib/BigHead are blueprint mutators, the arena weapon is
  `?ArenaWeaponPath=<class>`; team damage has no URL option (field write after our travel); CTF halves TimeLimit.
- **Not verified by run:** Weapon arena and Game speed URLs (built, not driven), the "now" rows (Time/Goal/Bots
  applied live; the run's changes all went through the travel), Team damage 50/100 %, `-utsplit_map=last`.

## Next steps

1. **Austin, pad pass for 0.0.0.5 (about 25 min).**
   - **Setup:** connect 2–3 pads. Run `work\m1\t4\run1\run.cmd`, but first delete the `-utsplit_cmds=...`,
     `-utsplit_cmddelay` and `-utsplit_cmdgap` args (keep `-utsplit=1 -utsplit_start=1`). The test profile from the
     agent run was removed, so the store starts empty.
   - [ ] Touch pad 0: "Player 2: hold A to join" shows at the bottom of your view. A short A tap does nothing; hold A
     for about 1 s: the picker opens; pick Guest and Player 2 joins (bottom view).
   - [ ] Pad 1: hold A, Guest -> Player 3 (3 views).
   - [ ] Start on each joined pad opens only that player's "Player N" menu in its own view. The D-pad and the left
     stick move one row per flick (not two); holding repeats. A selects, B goes back, Start closes. The pawn stops
     moving while the menu is open. Esc on the keyboard still opens UT's own menu.
   - [ ] Player 2: Leave game -> confirm -> its view closes. Hold A again -> it rejoins.
   - [ ] Player 2 leaves while Player 3 stays, then rejoins: Player 2's menu opens in Player 2's own view, whichever
     cell that is.
   - [ ] Suicide from the menu respawns that player only.
   - [ ] Back+Start held 2 s (also with the menu open) -> that player leaves.
   - [ ] TDM (`?Game=/Script/UnrealTournament.UTTeamDMGameMode` in `-utsplit_map`): Switch team moves that player.
   - [ ] `-utsplit_p1=pad`: pad 0 Start opens "Player 1" in the top view, and UT's menu does not open.
   - [ ] 10-minute DM with 2–3 players: no crash, and no stuck buttons after closing a menu.
   - [ ] Profiles: hold A on a pad -> "Player 2 - who's playing?" appears in the bottom half of your view. "New
     profile..." -> keyboard: D-pad/stick moves (wraps, holding repeats), A types, X deletes, Y space, L3 shift (one
     letter), Start done. Type your name -> you join with that name (scoreboard).
   - [ ] An empty name or an existing name gives a note and keeps the keyboard open. B in the keyboard goes back to the
     picker; B or Start in the picker cancels the join.
   - [ ] Start -> Profile: change Invert look, Field of view, Look sensitivity: they take effect at once (look up/down
     flips; FOV visibly wider; stick turns faster). Leave and rejoin with the same pad: your profile is preselected and
     your settings are back.
   - [ ] Second pad: your profile shows greyed "(player 2)" in its picker. Switch profile, Save as new profile and
     Delete a profile (own -> "You go on as a Guest") work.
   - [ ] P1's own UT settings (Esc menu) are unchanged after a session with profiles.
2. **Austin, match options pass for 0.0.0.6 (about 10 min)** — in a match with `-utsplit=1`, pad 0 Start (or
   `-utsplit_p1=pad`) -> "Match options":
   - [ ] Values match the running game; P2's pause page shows "Match options" greyed "host only".
   - [ ] Change Game type + map + Bots + Instagib: "On leaving: ..." says what will happen; B -> one restart, all
     players come back with their views and profiles, Instagib on, the bot count right.
   - [ ] In DM: change Time limit / Goal score / Bots -> they apply at once (clock, bots join/leave), no restart.
   - [ ] Weapon arena (e.g. Rocket launcher) and Game speed 150 % -> restart -> only that weapon / faster game.
   - [ ] CTF: map list shows CTF- maps; Blitz shows FR- maps.
   - [ ] Save / Select / Delete a set; Reset to defaults.
3. Known gap: a rejoiner is appended to the engine's LocalPlayers array, so its view cell can differ from its slot
   number. The menu follows the player, but the cell order does not follow the slot. Decide in §8 (layout).
4. M2 (DESIGN §10): splitscreen settings, Controls/Buttons pages (branch `m2-settings`, in flight). Profile fields grow with them (the
   reference's feel settings, bindings).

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

## Live claims

- `Plugins\UTSplit`: the last install is **0.0.0.6-settings** (the other executor's `m2-settings` build, installed
  23:28 while their game was running). Main's 0.0.0.6 (match options) was installed for run1; reinstall it with
  `scripts\install.ps1` once no game is running, or after `m2-settings` merges.
- Documents: `Saved\UTSplit\profiles\_guest.txt` only (run1's `matchopts.txt` and `matchsets\test.txt` removed).
- My game run (task `utsplit-m2t1`) is killed and deleted. A UT4 instance started 23:30 by another session was left
  alone. Branch `m2-match` is kept.
