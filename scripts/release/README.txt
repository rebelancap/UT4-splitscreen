UT4-splitscreen @VERSION@ - local splitscreen for Unreal Tournament 4 (the free 2017 alpha)
2-4 players on one PC with gamepads: each player gets their own view, profile and menu.
Source, changelog and help: https://github.com/rebelancap/UT4-splitscreen

INSTALL (either way; close Unreal Tournament first)
- Run UT4-splitscreen-@VERSION@-setup.exe. It finds your game (Epic launcher, or the folder it sits in)
  or asks for the folder that has Engine and UnrealTournament inside, then adds the plugin folder
  <game>\UnrealTournament\Plugins\UT4-splitscreen\. No game file is changed.
  It also removes an old Plugins\UTSplit\ folder (this mod's name up to 0.0.0.20).
- Or unzip: copy the UT4-splitscreen folder from the zip into <game>\UnrealTournament\Plugins\
  so that you have <game>\UnrealTournament\Plugins\UT4-splitscreen\UT4-splitscreen.uplugin.
  Delete an old <game>\UnrealTournament\Plugins\UTSplit\ folder if there is one.
Then launch Unreal Tournament as usual.

PLAY
- At the main menu press Start on your pad: you are Player 1 and the Splitscreen page opens
  (Quick match, Start match, Match options, Splitscreen settings, profiles).
- In a match, the other players hold A on their pads to join.
- Back+Start opens your own menu (Player 2-4: hold it 2 s to leave).

REMOVE
- Run the setup exe again and pick Remove (or run it with /uninstall),
  or delete <game>\UnrealTournament\Plugins\UT4-splitscreen\.

LOGS
- Documents\UnrealTournament\Saved\Logs\UT4-splitscreen.log (and UnrealTournament.log beside it).
  Settings and profiles: Documents\UnrealTournament\Saved\UT4-splitscreen\ (copied once from an
  older Saved\UTSplit\, which is left as it was).
  Please attach them when you report a problem.
