// UTSplit M2 T2 — host "Splitscreen settings" page (P1) and the layout hook (DESIGN.md §7/§8, reference §5).
//
// Stored in Documents\UnrealTournament\Saved\UTSplit\settings.txt (`keyword "value"` lines). The command-line switches
// (-utsplit_joinbutton, -utsplit_joinhold, -utsplit_joinhint, -utsplit_max, -utsplit_p1, -utsplit_layout2=stack|side,
// -utsplit_layout3=top|bottom) override the file for that run; a value edited in the menu is used and saved.
//
// Layout: hook UUTGameViewportClient::UpdateActiveSplitscreenType, run the original, then rewrite
// UGameViewportClient::ActiveSplitscreenType (uint8 at +0x78; ESplitScreenType 1 TwoPlayer_Horizontal, 2 TwoPlayer_Vertical,
// 3 ThreePlayer_FavorTop, 4 ThreePlayer_FavorBottom, 5 FourPlayer). A change re-lays at once via UGameViewportClient::
// LayoutPlayers (the engine only calls it when a player is added or removed).
#pragma once

struct funchook;

void* UTSplit_ViewportClient();               // bridge (UTSplit.cpp): the UUTGameViewportClient from the Tick hook

void Settings_Init(const wchar_t* CmdLine);   // load settings.txt (only with -utsplit)
bool Settings_P1UsesPad();
bool Settings_LostPadRemove();                  // 0.0.0.21: "Lost pad": Remove after 30 s (else wait for a pad)
int  Settings_ViewBorder();                     // 0.0.0.21: "View borders": 0 Off, 1 Thin, 2 Thick (0 when the plugin is off)
int  Settings_AutoStartSeconds();              // 0.0.0.17: "Auto-start match" 5 / 10 s, -1 = Off
int  Settings_P1PadChoice();                   // 0.0.0.17: "Player 1 pad": -1 first to press Start/A, 0..3 that XInput slot
bool  Settings_Enabled();                      // M3: "Splitscreen: Enabled / Disabled (next launch)" from settings.txt (default on)
void  Settings_Disable();                      // M3: this run is off (settings.txt said disabled)
float Settings_MenuSize();                     // M3: overlay scale 0.5..1.5 ("Menu size")
float Settings_CursorSpeed();                  // 0.0.0.10: P1 pad cursor in UT's menus, 0.5..2.0 ("Cursor speed", default 1.0)
bool  Settings_AimAssistAllowed();             // M3: host switch "Allow aim assist (local games)" (-utsplit_aimassist=0 forces off)                     // the saved "Player 1 uses" (read at launch when -utsplit_p1 is absent)
void Settings_ApplyToPlayers();                // push the join options into players.cpp (after Players_Init)
int  Settings_PrepareHooks(funchook* Hooks);   // UpdateActiveSplitscreenType hook (0 = ok)
void Settings_InitPages();                     // register the page (after Overlay_Prepare)
bool Settings_TwoPlayerSideBySide();
bool Settings_Exec(const wchar_t* Rest);       // utsplit.settings: log the live values
void Settings_Tick();                         // 0.0.0.16: Game volume write (viewport Tick, every frame)
