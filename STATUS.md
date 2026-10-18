# STATUS

## Current state

**M1 T1+T2 passed (2026-10-17, build 0.0.0.3, branch `m1-join`).** This round adds the
`UGameViewportClient::InputKey/InputAxis` hooks, per-pad state, and the join/leave state machine to the S2 plugin
(`src/UTSplit/input.cpp`, `players.cpp`).

- **How it works:** with `-utsplit=1` and a match running, holding A for 700 ms on a pad that has no player adds a
  Guest "Player N" in the lowest free slot. Holding Back+Start for 2000 ms removes that player.
- **Verified in a windowed run:** synthetic input was sent through the real engine `InputKey` entry. Join, leave,
  a 500 ms tap (did not join), rejoin and travel all passed, with no crash.
- **Not verified:** real pads (Austin's checklist below).
- **Menus:** UT's pre-match menu and the Start menu stay P1's.
- **In parallel:** the overlay (T3) is being built on `m1-overlay`.

S1/S2 facts still hold:
- RCDATA 191 resource;
- `Exec` uses `this = GEngine+0x28`;
- shipping ignores command-line maps;
- `bOffsetPlayerGamepadIds` is set on the GameMapsSettings CDO.

## Last round

M1 T1+T2 (2026-10-17, Opus executor), commits on `m1-join`.

- **Input hooks** (installed always; they pass through unless `-utsplit>=1`):
  - Gamepad keys are matched by FName (`FName(L"Gamepad_*", FNAME_Find)`, 30 keys).
  - Every press and release is logged at Display level (max 25/s) with the pad, the effective ControllerId and the
    owner. Axes are logged when they cross 0.3.
  - The hook sees the RAW pad id, before the kbm offset. The engine adds +1 only when NumLocalPlayers > 1, so with
    P1 alone pad 0 would drive P1. In kbm mode we now swallow unowned pads in a match.
  - Start on P2..P4 is swallowed. It is UT's `ShowMenu` binding and would open P1's full-window menu and pause.
- **Join/leave/travel:**
  - Slots P1..P4 are sparse; a joiner gets the lowest free slot.
  - Names come from the slot, through the GetNickname hook.
  - A join needs three things: `!IsMenuGame`, a GameState, and a world at least 2 s old. Otherwise it is refused:
    the refusal is logged and `UTSplit_Note(1, ...)` is set.
  - The A latch works as in reference §1.1. Leave arms only when both Back and Start are down on an owned pad.
  - Local players **persist across `open` travel**: the log says "travel: P2 kept its local player". The re-add
    path (re-create on the next match) exists but was not needed.
  - The menu world frees slots 2..4.
  - `-utsplit=N` still pre-joins N-1 players; they are adopted into slots.
  - New options: `-utsplit_joinhold=`, `-utsplit_joinbutton=`, `-utsplit_leavehold=`, `-utsplit_max=`,
    `-utsplit_joinhint=0|1|2`, `-utsplit_join=0`.
- **Overlay API** (`players.h`):
  - `UTSplit_Note(slot,text,s)` / `UTSplit_NoteText(slot)`;
  - `UTSplit_JoinHintText(pad)` (pad -1 = the mode-2 level-start hint);
  - a bridge in UTSplit.cpp: `UTSplit_Log` / `UTSplit_AddPlayer` / `UTSplit_RemovePlayer`.
- **Console commands:**
  - `utsplit.key <pad> <Key> <0|1>`: calls the handler directly;
  - `utsplit.inject <pad> <Key> <0|1>`: calls the engine's hooked `InputKey` with the real FViewport, which is
    FSceneViewport+8 (verified at runtime via the vtable);
  - `utsplit.hold <pad> <ms> <Key[+Key]> [direct]`: goes through the engine path by default;
  - `utsplit.axis <pad> <Key> <v>` and `utsplit.players`.
- **run1 crashed.** It was the first time an injected event reached the original `InputKey`. `InputKey`'s `this` is
  the FViewportClient sub-object at UObject+0x28 (the disassembly shows `lea rcx,[this-0x28]`). Fixed.
- **run2 passed.** Files are in `work/m1/t1t2/run2/`; `run.cmd` is the launch line; logs and PNGs stay local.
  - Pad 1, hold A 800 ms: P2 joined as ControllerId 2. `ScreenShot00001` shows 2 views.
  - Back+Start held 2100 ms: P2 left at 2000 ms. `ScreenShot00002` shows 1 view.
  - A 500 ms tap did not join.
  - A direct `utsplit.key` hold rejoined P2 (`ScreenShot00003`).
  - `open DM-Chill`: P2 was kept. `ScreenShot00004` shows 2 views.
  - The hint log went "Player 2: hold A to join" -> (none) on join -> back after the leave -> (none) after 10 s idle.
- **Test-harness limit:** after travel the match stays Pre-Game, because `-utsplit_start` readies players only once
  per process.

## Next steps

1. **Austin, pad check for 0.0.0.3 (10 min).** Connect 2 pads and run `work\m1\t1t2\run.cmd`, but first delete the
   `-utsplit_cmds=...`, `-utsplit_cmddelay` and `-utsplit_cmdgap` args (keep `-utsplit=1 -utsplit_start=1`).
   - [ ] pad 0: hold A for about 1 s -> a bottom view "Player 2" appears; a short tap does nothing
   - [ ] pad 1: hold A -> "Player 3" (3 views)
   - [ ] Start on pad 0 does NOT open UT's menu or pause; Esc on the keyboard still opens P1's menu
   - [ ] pad 0: hold Back+Start for 2 s -> Player 2 leaves; pad 0 hold A -> rejoins as Player 2
   - [ ] with only P1 in the game, pad 0 does not move P1 (kbm mode)
   - [ ] `Saved\Logs\UTSplit.log` has `input: pad N ...` lines without `[synthetic` (real events reach the hook)
2. Merge `m1-join` with `m1-overlay` (T3). The overlay reads `UTSplit_JoinHintText` and `UTSplit_NoteText`. If both
   branches added a `UTSplit_Log` bridge to UTSplit.cpp, keep one.
3. T4 (profile picker) goes in `DoJoin` in `players.cpp`: reserve the slot, open the picker, and call
   `UTSplit_AddPlayer` on accept.
4. Known gap: a rejoiner is added at the end of the engine's LocalPlayers array, so its view cell can differ from its
   slot number after a leave in the middle (P2 leaves while P3 stays; the new P2 is drawn in the 3rd cell). Decide in
   T3/§8.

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

- This round's runs are stopped: run2 was killed, schtasks task `utsplit-t1t2` deleted, and run1's
  CrashReportClient killed.
- `Plugins\UTSplit` **0.0.0.3** (m1-join build, sha256 6c4b61fb...) is installed. The overlay executor (worktree
  `.claude/worktrees/agent-a63f1f1f11f87a1b6`, branch `m1-overlay`) installs its own `0.0.0.3-overlay` build into
  the same folder and may be running UT4 at any time.
- `work/m1/t3/` in this tree is untracked and not from this round (left untouched).
