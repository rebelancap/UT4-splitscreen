# UT4-splitscreen - local splitscreen for Unreal Tournament 4

https://github.com/rebelancap/UT4-splitscreen

2-4 player local splitscreen with gamepads (per-player views, profiles and menus) for the free
Unreal Tournament 4 alpha (UE 4.15, build CL 3525360), as a UE4 plugin in
`UnrealTournament\Plugins\UT4-splitscreen\`. No game file is changed.

## Get Unreal Tournament 4

Epic no longer distributes the game; the community keeps it available at **https://ut4ever.org**.

1. Download the UT4 Installer from https://ut4ever.org/installer, unzip it and run `UT4_Installer.exe`.
2. Pick an install folder and click Install. It includes the UT4UU patch and makes a desktop shortcut
   that starts the game without the Epic launcher.
3. For online play only: register at https://ut4.timiimit.com, click "Get Code" and paste the code
   into the game's login dialog.

Prefer to do it by hand? See https://ut4ever.org/manual_installation.

## Install

From a GitHub release (close Unreal Tournament first):

Unzip `UT4-splitscreen-<version>-windows-x86_64.zip` and copy its `UT4-splitscreen` folder into
`<game>\UnrealTournament\Plugins\` (`<game>` is the folder with `Engine` and `UnrealTournament` inside;
delete an old `Plugins\UTSplit\` folder if you have one). Nothing else in the game is touched.

Then launch Unreal Tournament as usual. To remove, delete
`<game>\UnrealTournament\Plugins\UT4-splitscreen\`. Logs:
`Documents\UnrealTournament\Saved\Logs\UT4-splitscreen.log`. Settings and profiles:
`Documents\UnrealTournament\Saved\UT4-splitscreen\` (copied once from an older `Saved\UTSplit\`, which is kept).

## Play

Start on your pad at the main menu = Player 1 and the Splitscreen page. Other players hold A in a
match to join. Back+Start = your menu (Player 2-4: hold 2 s to leave).

## Build (developers)

- `scripts\build.ps1` - the plugin DLL into `build\UT4-splitscreen\` (MSVC 14.29 x64, VS 2019).
- `scripts\install.ps1 [-Uninstall] [-GameDir <dir>]` - dev install of `build\UT4-splitscreen\` (removes an old `Plugins\UTSplit\`).
- `scripts\package.ps1 [-Rebuild] [-Setup]` - the release asset for `VERSION`: `build\UT4-splitscreen-<v>-windows-x86_64.zip`
  (`UT4-splitscreen\` + `README.txt` from `scripts\release\`). `-Setup` also builds the optional one-file installer
  `build\UT4-splitscreen-<v>-setup.exe` (`src\Setup`), which is not shipped.
- Internal names stay `UTSplit`: `-utsplit_*` switches, `utsplit.*` console commands, `src\UTSplit\`.
