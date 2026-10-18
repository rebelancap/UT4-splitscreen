# STATUS

## Current state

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

M1 T4 profiles v1 (2026-10-17, Opus executor), branch `m1-profiles` merged into `main`, build 0.0.0.5.

- **Code:** new `profiles.cpp/.h` (store, slots, UT apply, save guards). `players.cpp`: hold A reserves the slot and
  opens the picker; `FinishJoin` runs on the next tick (name set before `CreateLocalPlayer`, then the profile
  duplicate). `overlay.cpp`: picker, 5x10 keyboard, Profile/Delete pages, scrolling for long lists, a reserved slot's
  picker drawn by P1's HUD. `input.cpp`: a pad with an open picker is routed to it. `UTSplit.cpp`:
  `UTSplit_SetSlotName` bridge into the existing GetNickname/SetPlayerName name path.
- **Run1** (windowed, about 4 min, no crash, no engine errors), all passed:
  - picker at join; New profile -> keyboard -> "Ann" -> P2 joined as Ann (scoreboard shows Ann);
  - the log shows UT's own profile object replaced by the duplicate, and ApplyAllSettings done;
  - Profile page: Invert On and FOV 110 applied at once, and `ann.txt` was autosaved after each;
  - Leave, then hold A: the picker preselects Ann. B cancels (no player). Hold A, then Guest: "Player 2".
  - `user_profile_2.local` hash and mtime did not change.
- **DESIGN corrections** (written into §3.1/§3.3):
  - UT already gives every extra local player its own profile object, loaded from `user_profile_2.local`, so the
    "null pointer crash" premise was wrong. The real risk was P2 saving over P1's file.
  - `AUTBasePlayerController::SetName` is an empty stub.
  - `SetGamepadSensitivityRight` and the `FOV` exec both write global ini files, so neither is used.
  - Field offsets come from UE reflection, not Ghidra.
  - The `PlayerAdded` hook was not needed.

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
2. Known gap: a rejoiner is appended to the engine's LocalPlayers array, so its view cell can differ from its slot
   number. The menu follows the player, but the cell order does not follow the slot. Decide in §8 (layout).
3. M2 (DESIGN §10): match options, splitscreen settings, Controls/Buttons pages. Profile fields grow with them (the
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

## Live claims

- `Plugins\UTSplit` **0.0.0.5** is installed (BUILD-INFO names the merge commit). It is inert without the
  `-utsplit*` switches.
- `Documents\UnrealTournament\Saved\UTSplit\profiles\_guest.txt` exists (the guest defaults, created on the first
  run). The test profile `ann.txt` and `_padlast.txt` were deleted; a copy of `ann.txt` is in `work/m1/t4/run1/`.
- No game is running: run1 was killed and schtasks task `utsplit-t4` was deleted. No agents are in flight. The tree
  is committed on `main`; branch `m1-profiles` is kept.
