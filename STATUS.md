# STATUS

## Current state

**S1 passed (2026-10-17, build 0.0.0.1, branch `s1-plugin`).** A header-free
native plugin (`Plugins\UTSplit\`, plain MSVC DLL + vendored funchook) loads
in the shipped UT4 (with UT4UU + MonkeyPatch present), opens an offline DM
from the menu, calls `UGameInstance::CreateLocalPlayer(1, Err, true)`, and
the viewport splits horizontally into two views, each with its own HUD
(`work/s1/run4-windowed/ScreenShot0000{0,1,2}.png`). The game stayed up 79 s
after the add with no errors, then the agent killed it. The plugin is
currently installed in the game's Plugins dir. R0 evidence:
`work/rea-ut4-splitscreen-findings.md`, `work/research-ut4-sources-and-prior-art.md`,
`docs/REFERENCE-Q3E-UX.md`. Sparse UT4 source (`release` branch, CL 3436913)
is in `work/ut4-src/` (gitignored; see `work/ut4-src-PROVENANCE.md`).

## Last round

S1 (2026-10-17, Opus executor). Built `src/UTSplit/UTSplit.cpp`
(`scripts\build.ps1` -> `build\UTSplit\`; `scripts\install.ps1 [-Uninstall]`).
Switches: `-utsplit=N` (2..4), `-utsplit_map=<URL>`, `-utsplit_shot=1`,
`-utsplit_delay=<ticks>`; console `utsplit.add <id>`, `utsplit.remove <id>`, `utsplit.shot`.
Key facts:
- A header-free 4.15 module needs the `InitializeModule` export (an object with
  the `IModuleInterface` vtable) **and an RCDATA resource id 191 = "3525109\0"**
  (module API version check, `FModuleManager::CheckModuleCompatibility`).
- **Shipping ignores a command-line map** (`UGameInstance::StartGameInstance`
  blanks it under `UE_BUILD_SHIPPING`), so the plugin issues `open <URL>` from the
  menu world (`-utsplit_map=DM-Chill?Game=DM?BotFill=2?TimeLimit=0`).
  `-playoffline` was not needed.
- `UEngine::Exec`/`UUTGameEngine::Exec` are FExec overrides: `this` =
  `GEngine + 0x28`. Run 2 crashed when `GEngine` was passed; fixed after a REA
  decompile of `UEngine::Exec` (0x180a5bd00).
- Runs (logs/PNGs in `work/s1/run*/`; gitignored, kept locally):
  run1 nullrhi (plugin + hooks OK, landed in menu), run2 nullrhi (crash, wrong
  `this`), run3 nullrhi (P2 added, 75 s stable), run4 windowed in session 1 via
  schtasks (2 views + 2 HUDs, 79 s stable). Run4 waited until Austin's HITMAN3
  had exited.
- Seen: both players get the same name (`rebelancap`); a bot left when P2
  joined (BotFill counts humans); P2's MCP AutoLogin fails (harmless offline);
  UT's in-game menu (`showui` shot) covers the whole window; the match stayed in
  Pre-Game because nobody pressed START MATCH. The `utsplit.*` console commands
  are implemented but untested, because agent runs have no input.
- `bOffsetPlayerGamepadIds` is `UPROPERTY(config)` on `UGameMapsSettings`:
  user Engine.ini `[/Script/EngineSettings.GameMapsSettings]`
  `bOffsetPlayerGamepadIds=True`. Not set yet.

## Next steps

1. **Austin (optional, 5 min):** run `work\s1\run4-windowed\run.cmd` with
   2 pads connected, then press START MATCH and check:
   - [ ] pad 1 moves the bottom player; pad 0 / keyboard moves the top one
   - [ ] both views render gameplay
   - [ ] console (`~`): `utsplit.remove 1` then `utsplit.add 1` work
   - [ ] no crash for 5 min
2. **S2: pads, match start, P2 identity (Opus).** Add `bOffsetPlayerGamepadIds`
   handling: a plugin option that sets the user Engine.ini key, or sets the
   CDO byte `GameMapsSettings+0x5b`. Start the match automatically for agent
   runs (find the START MATCH path in the `UTPlayerController`/`UTGameMode`
   source). Give P2 a distinct name (`Name=` URL option on `SpawnPlayActor`, or
   SetName). Verify with a windowed run that both players spawn and a bot fight
   renders in both views. Watch for profile-null crashes once P2 actually
   plays: the source has 3 unchecked `GetProfileSettings()->` callers
   (`SUTPlayerInfoDialog.cpp:958`, `UTLocalPlayer.cpp:5602`, `:5857`).
3. **M1 design** (lead): per-player join (hold A), profiles, pause menu and
   server options, from `docs/REFERENCE-Q3E-UX.md`. Also per-player menus:
   UT's menus are full-window Slate overlays owned by P1.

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
  installed.* It does nothing without the `-utsplit*` switches (its two hooks
  pass through). `scripts\install.ps1 -Uninstall` removes exactly that folder.

## Live claims

- No game process is running. `Plugins\UTSplit\` (0.0.0.1) is installed in the
  game folder (it only adds files). Agent runs left `UTSplit.log` and the usual
  log backups in `Documents\UnrealTournament\Saved\Logs`; screenshots were moved
  into `work/s1/`. R0 also left two extra log backups and two CrashReport
  folders there.
