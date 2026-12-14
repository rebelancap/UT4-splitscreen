# UTSplit - local splitscreen for Unreal Tournament 4

2-4 player local splitscreen with gamepads (per-player views, profiles and menus) for the free
Unreal Tournament 4 alpha (UE 4.15, build CL 3525360), as a UE4 plugin in
`UnrealTournament\Plugins\UTSplit\`. No game file is changed.

## Install

From a GitHub release (close Unreal Tournament first):

- **Setup (one file):** run `UTSplit-<version>-setup.exe`. It finds the game through the Epic
  Games Launcher's install manifests, or a game folder it sits in (or under), and otherwise asks
  for the folder that has `Engine` and `UnrealTournament` inside. It writes only
  `<game>\UnrealTournament\Plugins\UTSplit\` (the plugin's three files plus `INSTALL-LOG.txt`).
  Run it again to Update or Remove. Switches: `/quiet`, `/uninstall`, `/dir=<game folder>`.
  If the game is under Program Files, Windows asks for administrator rights.
- **Manual:** unzip `UTSplit-<version>-windows-x86_64.zip` and copy its `UTSplit` folder into
  `<game>\UnrealTournament\Plugins\`.

Then launch Unreal Tournament as usual. To remove, run the setup again and pick Remove (or
`/uninstall`), or delete `<game>\UnrealTournament\Plugins\UTSplit\`. Logs:
`Documents\UnrealTournament\Saved\Logs\UTSplit.log`.

## Play

Start on your pad at the main menu = Player 1 and the Splitscreen page. Other players hold A in a
match to join. Back+Start = your menu (Player 2-4: hold 2 s to leave).

## Build (developers)

- `scripts\build.ps1` - the plugin DLL into `build\UTSplit\` (MSVC 14.29 x64, VS 2019).
- `scripts\install.ps1 [-Uninstall] [-GameDir <dir>]` - dev install of `build\UTSplit\`.
- `scripts\package.ps1 [-Rebuild]` - release candidate for `VERSION`: `build\UTSplit-<v>-setup.exe`
  (`src\Setup`, plugin files embedded as resources), `build\UTSplit-<v>-windows-x86_64.zip`
  (`UTSplit\` + `README.txt` from `scripts\release\`), and `build\UTSplit-<v>-SHA256.txt`.
