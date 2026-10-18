# STATUS

## Current state

**S2 passed (2026-10-17, build 0.0.0.2, branch `s2-pads`).** The `Plugins\UTSplit` plugin
(installed, 0.0.0.2) opens an offline DM, adds P2 via `CreateLocalPlayer`, and with
`-utsplit_start=1` closes UT's pre-match menu (it pauses standalone), readies both players, and the
match goes WaitingToStart -> PlayerIntro -> CountdownToBegin -> InProgress with both local pawns
spawned. Gameplay renders in both views (`work/s2/run4-windowed/ScreenShot0000{0,1,2}.png`), P2 is
named "Player 2", the pad offset is on (keyboard/mouse = P1, pad 0 = P2), and `utsplit.remove 1` /
`utsplit.add 1` work mid-match. The run stayed up 2.5 min InProgress with deaths/respawns and no
errors. Real pads are untested (Austin's checklist below). S1 facts still hold (RCDATA 191,
`Exec` `this = GEngine+0x28`, shipping ignores command-line maps). Sparse UT4 source in `work/ut4-src/`.

## Last round

S2 (2026-10-17, Opus executor), commits on `s2-pads`.
- **Pads:** the plugin sets `UGameMapsSettings` CDO byte `+0x5b` (`bOffsetPlayerGamepadIds`) at
  startup and after each add, via the exported `UGameMapsSettings::StaticClass` and
  `UClass::GetDefaultObject`. The layout was checked against `GameMapsSettings.h` (`bUseSplitscreen`
  at +0x58 reads 1). `UGameViewportClient::InputKey/InputAxis` read it live, and only when
  NumLocalPlayers > 1. `-utsplit_p1=kbm` (default, offset on) or `pad` (offset off). The mode is
  logged as `pads(...)`. No ini edit is needed, so `install.ps1` is unchanged.
- **Auto start:** `?ForceWarmup=1` (InitGame option) did NOT start the match. Run2 showed
  `ReadyToStartMatch` is never called because UT's pre-match menu (`UUTLocalPlayer::ShowMenu`)
  pauses the standalone world. `-utsplit_start=1` now does three things:
  1. calls `HideMenu` on every local player, then `AGameModeBase::ClearPause` if the world is still paused;
  2. after 3 s calls `AUTPlayerController::ServerToggleWarmup_Implementation` (standalone: ready);
  3. calls `ServerRestartPlayer_Implementation` once for a late joiner that has no pawn.
  Logged: `match state`, `world: PAUSED/running`, and per-slot pawns.
- **Names:** hooks on `UUTLocalPlayer::GetNickname` (ControllerId >= 1 gets "Player N", or
  `-utsplit_names=a,b,c`), `AUTPlayerState::SetPlayerName` (logs every name; URL options drop
  spaces, so "Player2" is restored to "Player 2"), and `ValidatePlayerName` (puts the name back if
  UT swaps in the Epic account name).
- **Profile:** P2 gets its own non-null `CurrentProfileSettings`
  (`UUTLocalPlayer::PostInitProperties` -> `LoadLocalProfileSettings` loads `user_profile_2.local`, the
  same file P1 uses offline). There was no crash, so I added no getter hook. Risk: if P2 ever
  calls `SaveProfileSettings`, it writes that shared local file.
- **Bots:** `BotFill=N` counts humans (BotFill=4 + 2 humans = 2 bots; one bot joins when P2 is
  removed). `?Bots=N` also counts only one human. Not changed; use `BotFill = humans + bots`.
- **Scripted commands:** `-utsplit_cmds=c1,c2,...` (quoted arg may contain spaces) runs through the
  Exec hook `-utsplit_cmddelay` s (default 20) after InProgress, `-utsplit_cmdgap` s apart. Shots:
  `-utsplit_shot=1` takes one 5 s after all pawns exist and another 60 s later.
- Runs (`work/s2/`, logs/PNGs local only): run1/run2 nullrhi (match stuck, paused); run3 nullrhi
  (match started, then a **nullrhi-only** `Canvas.cpp:260 RenderTarget` assert in PlayerIntro, so
  don't use nullrhi past WaitingToStart); run4 windowed via schtasks (`run.cmd`, full pass). Run4
  waited ~5 min for two RDR2.exe instances (not ours) to exit.

## Next steps

1. **Austin, pad check (10 min).** Connect 2 pads, run `work\s2\run4-windowed\run.cmd` (or drop
   `-utsplit_start`/`-utsplit_cmds` to use the menus yourself). Check:
   - [ ] keyboard/mouse moves the TOP player only; pad 0 moves the BOTTOM player (Player 2)
   - [ ] pad 1 does nothing (no P3); with `-utsplit_p1=pad`, pad 0 = top and pad 1 = bottom
   - [ ] bottom scoreboard/kill feed say "Player 2"
   - [ ] `~` console: `utsplit.remove 1` then `utsplit.add 1` work, and P2 respawns
   - [ ] 5+ min of play, no crash; check whether pad menu navigation (Esc/Start) pauses both views
   - [ ] after the run, is your offline profile (crosshair/binds) unchanged? (shared `user_profile_2.local`)
2. **M1 design (lead):** per-player join (hold A on a pad gives `CreateLocalPlayer(padId+1)`),
   per-player menus (UT's Slate menus are full-window, owned by P1, and pause the game), a
   per-player profile file (avoid sharing `user_profile_2.local`), and BotFill accounting.
3. Optional: drop the diagnostic `ReadyToStartMatch`/`ShowMenu` logging hooks once M1 has its own.

## Open questions

- ~~EULA~~ answered 2026-10-17: Austin OK'd; `bFirstRun=False` set in
  `Documents\UnrealTournament\Saved\Config\WindowsNoEditor\Engine.ini`.
- ~~Launching~~ answered 2026-10-17: Austin OK'd agent launches into the
  desktop session via the one-shot `schtasks /it` pattern (windowed only).
- ~~Source access~~ answered 2026-10-17: Austin linked Epic and GitHub;
  `EpicGames/UnrealTournament` and `UnrealEngine` are readable with `gh`.
  The build stays header-free (the source is used for reading layouts).
- **Keep UT4UU installed?** *Default: keep it.* S1 ran with UT4UU 10.1.6 +
  MonkeyPatch loaded and had no conflict. We hook `UUTGameViewportClient::Tick`
  and `UUTGameEngine::Exec`, which UT4UU does not.
- **Leave `Plugins\UTSplit` installed between rounds?** *Default: leave it
  installed.* It does nothing without the `-utsplit*` switches (its hooks
  pass through). `scripts\install.ps1 -Uninstall` removes exactly that folder.

## Live claims

- No game process is running (run4 killed; schtasks task `utsplit-s2` deleted). `Plugins\UTSplit\`
  **0.0.0.2** is installed in the game folder (it only adds files; it does nothing without `-utsplit*`).
  No ini or system settings were edited. Agent runs left `UTSplit.log` and log backups in
  `Documents\UnrealTournament\Saved\Logs`; screenshots were moved to `work/s2/run4-windowed/`.
- `docs/DESIGN.md`, `work/rea/engine-exports.txt`, and `work/rea/ut-exports.txt` are untracked and
  not from S2 (left untouched).
