# STATUS

## Current state

**M1 T1–T3 are integrated on `main` (2026-10-17, build 0.0.0.4, installed in `Plugins\UTSplit`).** Join/leave
(`input.cpp`, `players.cpp`) and the per-player overlay (`overlay.cpp`) now run as one build.

- **Join and leave:** with `-utsplit=1` in a match, holding A on a free pad adds Guest "Player N". Start on a joined
  pad opens that player's own pause page in its own view: Resume, Switch team (team games), Suicide, and Leave game
  (P2+) or End game (P1).
  - "Leave game" removes the player through the players module, deferred to the next tick.
  - Back+Start (2 s) still leaves, even with the menu open.
- **Notes and hint:** join/leave notes draw in the views. "Player N: hold A to join" draws at the bottom centre of
  P1's view while the join decision allows it.
- **P1:** P1's pad Start (`-utsplit_p1=pad`) opens our page for P1. Esc still opens UT's own menu.
- **Verified in windowed runs:** scenarios 1–8 below, using the engine-path injection.
- **Not verified:** real pads, and real stick input (Austin's checklist below).

S1/S2/T1 facts still hold:
- RCDATA 191 resource;
- `Exec` uses `this = GEngine+0x28`;
- InputKey/InputAxis `this` is the FViewportClient at UObject+0x28;
- `bOffsetPlayerGamepadIds` is set on the GameMapsSettings CDO.

## Last round

M1 integration (2026-10-17, Opus executor), on `main`. Commits c16fdd8 (merge and wiring) and c81a9c6 (runs and log
fix).

- **Merge:**
  - `m1-join` fast-forwarded. `m1-overlay` was merged with conflicts in UTSplit.cpp (includes, Exec chain,
    StartupModule), build.ps1 (source list) and CHANGELOG, all resolved additively. There is one `UTSplit_Log`
    bridge.
  - Both branches defined `UTSplit_Note`/`UTSplit_JoinHintText`. Notes now live only in players.cpp, and the
    overlay's hint wrapper became internal.
  - The worktree was removed; branches `m1-join`/`m1-overlay` are kept.
  - The untracked `work/m1/t3` copies that blocked the merge were CRLF duplicates of the committed ones. They were
    moved to the session scratchpad.
- **Wiring:**
  - The input hook runs the join/leave state machine first, then `UTSplit_OverlayKey/Axis` for pads that own a slot.
    Back pressed before Start counts as the leave gesture and does not toggle the menu.
  - While a menu is open, presses and repeats are swallowed. Releases still reach the game (no stuck buttons), and
    axes reach the game as 0 (the pawn stops).
  - The overlay no longer treats `Gamepad_LeftStick_*` virtual buttons as navigation, because the LeftX/LeftY axis
    already navigates and the stick would otherwise move two rows.
  - `gUTSplitSlotForLocalPlayer` = `Players_SlotForLocalPlayer`. It maps by LP pointer, then ControllerId, so a
    rejoiner whose cell differs from its slot still gets its own menu.
  - `gUTSplitLeaveHandler` = `Players_RequestLeave`, deferred to Tick. `FreeSlot` closes that slot's menu on every
    path.
  - The hint provider shows the decision text in slot 1 only.
  - The dev test page is reachable only with `utsplit.opage <slot> dev`.
  - The S2 `ShowMenu`/`ReadyToStartMatch` diagnostic hooks were removed; nothing used them.
- **Runs** (`work/m1/integration/`; `SHOTS.txt` indexes the shots, PNGs and logs stay local):
  - **runA** (kbm mode, up 3 min 15 s), all passed:
    1. Hint after a stick/B tap.
    2. Hold A: P2 joins.
    3. Start opens P2's page in P2's cell only.
    4. Leave game, confirm: P2 removed.
    5. Rejoin.
    6. Suicide: P2 -1 on the scoreboard, menu closed.
    7. Back+Start 2100 ms with the menu open: left at 2000 ms.
  - **runB** (`-utsplit_p1=pad`, 2 players):
    8. Pad 0 Start opens "Player 1" in the top cell. UT's menu did not open.
  - No crash and no engine errors (only UT4UU's known login error).
  - runA1 was a harness mistake: taps were 3 s holds, so they auto-repeated. It shows that the 400/100 ms repeat works.
- **Review fixes:**
  - The `input:` log format had 9 specifiers for 10 args, so `[swallowed]` never printed. This was a log-only bug
    from T1, and the swallowing itself worked. Fixed after the runs, compile-only.
  - The other review items held without changes:
    - null LP/PC after a leave: the overlay re-resolves the LP every frame, and actions check the PC;
    - removal inside the input hook: now deferred;
    - command bounds: 64 commands × 160 chars, token arrays bounded, slot and pad ranges checked.

## Next steps

1. **T4, profiles v1** (DESIGN §3).
   - Do it in `DoJoin` in `players.cpp`: reserve the slot, open the picker as an overlay page (reserved-slot cell, see
     DESIGN §2.2/§4.4), and call `UTSplit_AddPlayer` on accept.
   - Give P2..P4 their own `UUTProfileSettings` (duplicate P1's, §3.3). Never save it to `user_profile_2`.
   - Wire the Profile row on the pause page.
2. **Austin, pad pass for 0.0.0.4 (about 20 min).**
   - **Setup:** connect 2–3 pads. Run `work\m1\integration\runA\run.cmd`, but first delete the `-utsplit_cmds=...`,
     `-utsplit_cmddelay` and `-utsplit_cmdgap` args (keep `-utsplit=1 -utsplit_start=1`).
   - [ ] Touch pad 0: "Player 2: hold A to join" shows at the bottom of your view. A short A tap does nothing; hold A
     for about 1 s and Player 2 joins (bottom view).
   - [ ] Pad 1: hold A -> Player 3 (3 views).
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
3. Known gap: a rejoiner is appended to the engine's LocalPlayers array, so its view cell can differ from its slot
   number. The menu follows the player, but the cell order does not follow the slot. Decide in §8 (layout).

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

## Live claims

- `Plugins\UTSplit` **0.0.0.4** (sha256 4e527bf3...) is installed. Its BUILD-INFO says commit c16fdd8; the build adds
  the log-format fix from c81a9c6. It is inert without the `-utsplit*` switches.
- No game is running: runs A/B were killed and schtasks task `utsplit-int` was deleted. No agents are in flight. The
  tree is committed on `main`.
