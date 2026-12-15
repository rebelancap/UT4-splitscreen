UTSplit @VERSION@ - local splitscreen for Unreal Tournament 4 (the free 2017 alpha)
2-4 players on one PC with gamepads: each player gets their own view, profile and menu.
Source, changelog and help: https://github.com/rebelancap/ut4-splitscreen

INSTALL (either way; close Unreal Tournament first)
- Run UTSplit-@VERSION@-setup.exe. It finds your game (Epic launcher, or the folder it sits in)
  or asks for the folder that has Engine and UnrealTournament inside, then adds the plugin folder
  <game>\UnrealTournament\Plugins\UTSplit\. No game file is changed.
- Or unzip: copy the UTSplit folder from the zip into <game>\UnrealTournament\Plugins\
  so that you have <game>\UnrealTournament\Plugins\UTSplit\UTSplit.uplugin.
Then launch Unreal Tournament as usual.

PLAY
- At the main menu press Start on your pad: you are Player 1 and the Splitscreen page opens
  (Quick match, Start match, Match options, Splitscreen settings, profiles).
- In a match, the other players hold A on their pads to join.
- Back+Start opens your own menu (Player 2-4: hold it 2 s to leave).

REMOVE
- Run the setup exe again and pick Remove (or run it with /uninstall),
  or delete <game>\UnrealTournament\Plugins\UTSplit\.

LOGS
- Documents\UnrealTournament\Saved\Logs\UTSplit.log (and UnrealTournament.log beside it).
  Please attach them when you report a problem.
