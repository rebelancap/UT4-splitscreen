# ut4-splitscreen — project charter

`~/dev/CLAUDE.md` applies unless overridden here. Versioning follows the
program-wide rules (dev builds `0.0.0.N` until Austin picks a release
number; the version lives in `VERSION` at repo root). `STATUS.md` at repo
root is kept current at the end of every round.

## What this is

Local splitscreen (2–4 players, gamepads, per-player profiles and menus,
match/server options) for **Unreal Tournament 4** (the free UE 4.15 game,
final build CL 3525360 "++UT+Release-Next", with the community UT4UU
plugin installed). The user-facing design replicates
`~/dev/Quake3e-splitscreen` as far as UT4 allows; see
`docs/REFERENCE-Q3E-UX.md`.

Preferred route: native (in-process) local players, ideally as a UE4
plugin DLL in `UnrealTournament/Plugins/` (precedent: UT4UU, MonkeyPatch).
Fallback: multiple instances via a Nucleus Co-op handler. The route is
decided in STATUS.md once the investigation (`work/*.md`) is in.

## Game paths (read-only install)

- Install: `C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament`
- Exe: `Engine\Binaries\Win64\UE4-Win64-Shipping.exe`, launched as
  `UE4-Win64-Shipping.exe UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal`
- Game module: `UnrealTournament\Binaries\Win64\UE4-UnrealTournament-Win64-Shipping.dll`
- Per-user data: `%USERPROFILE%\Documents\UnrealTournament\Saved` (logs,
  config, screenshots). Not `%LOCALAPPDATA%`.
- Agent shells run in **session 0** (no desktop): D3D cannot create a swap
  chain there. A windowed run needs Austin to launch, or an approved
  `schtasks /it` launch into the interactive session (see got-splitscreen).
  `-nullrhi -unattended` works headless for log-only checks.

## Overrides of ~/dev/CLAUDE.md

- **Testing:** not a VR project; ignore SteamVR/null-driver/simulator.
  Agents test with a windowed run (`-windowed -ResX=1280 -ResY=720 -log`),
  evidence via the engine's own `Shot`/`HighResShot` console commands and
  `Saved\Logs\UnrealTournament.log`, copied into `work/`. Real multi-pad
  checks are Austin's — put them in STATUS.md Next steps as a checklist.
  The "one game instance", "don't interrupt Austin's screen", and
  cleanup rules still apply.
- **Delivery:** the install script only adds files under
  `UnrealTournament\Plugins\<ours>\` (plus `BUILD-INFO.txt`) and never
  touches existing game files.

## Reverse engineering

Use REA (Ghidra provider) per `~/.claude/CLAUDE.md`. Findings go in
`work/rea-*.md`; address tables and our own code only are committed —
never game binaries or paks.
