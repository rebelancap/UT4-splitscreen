# UT4-splitscreen - local splitscreen for Unreal Tournament 4

https://github.com/rebelancap/UT4-splitscreen

2-4 player local splitscreen with gamepads (per-player views, profiles and menus) for the free
Unreal Tournament 4 alpha (UE 4.15, build CL 3525360), as a UE4 plugin in
`UnrealTournament\Plugins\UT4-splitscreen\`. No game file is changed.

## Install

From a GitHub release (close Unreal Tournament first):

- **Setup (one file):** run `UT4-splitscreen-<version>-setup.exe`. It finds the game through the Epic
  Games Launcher's install manifests, or a game folder it sits in (or under), and otherwise asks
  for the folder that has `Engine` and `UnrealTournament` inside. It writes only
  `<game>\UnrealTournament\Plugins\UT4-splitscreen\` (the plugin's three files plus `INSTALL-LOG.txt`),
  and removes an old `Plugins\UTSplit\` (this plugin's name up to 0.0.0.20). Run it again to Update or Remove. Switches: `/quiet`, `/uninstall`, `/dir=<game folder>`.
  If the game is under Program Files, Windows asks for administrator rights.
- **Manual:** unzip `UT4-splitscreen-<version>-windows-x86_64.zip` and copy its `UT4-splitscreen` folder into
  `<game>\UnrealTournament\Plugins\` (delete an old `Plugins\UTSplit\` folder if you have one).

Then launch Unreal Tournament as usual. To remove, run the setup again and pick Remove (or
`/uninstall`), or delete `<game>\UnrealTournament\Plugins\UT4-splitscreen\`. Logs:
`Documents\UnrealTournament\Saved\Logs\UT4-splitscreen.log`. Settings and profiles:
`Documents\UnrealTournament\Saved\UT4-splitscreen\` (copied once from an older `Saved\UTSplit\`, which is kept).

## Play

Start on your pad at the main menu = Player 1 and the Splitscreen page. Other players hold A in a
match to join. Back+Start = your menu (Player 2-4: hold 2 s to leave).

## Build (developers)

- `scripts\build.ps1` - the plugin DLL into `build\UT4-splitscreen\` (MSVC 14.29 x64, VS 2019).
- `scripts\install.ps1 [-Uninstall] [-GameDir <dir>]` - dev install of `build\UT4-splitscreen\` (removes an old `Plugins\UTSplit\`).
- `scripts\package.ps1 [-Rebuild]` - release candidate for `VERSION`: `build\UT4-splitscreen-<v>-setup.exe`
  (`src\Setup`, plugin files embedded as resources), `build\UT4-splitscreen-<v>-windows-x86_64.zip`
  (`UT4-splitscreen\` + `README.txt` from `scripts\release\`), and `build\UT4-splitscreen-<v>-SHA256.txt`.
- Internal names stay `UTSplit`: `-utsplit_*` switches, `utsplit.*` console commands, `src\UTSplit\`.
