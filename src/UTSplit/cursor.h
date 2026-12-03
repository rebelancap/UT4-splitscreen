// UTSplit 0.0.0.10 — pad cursor for UT's own Slate menus (P1 on a pad only; reference §3.4 / §6).
//
// While UT's own menus are open (UUTLocalPlayer::AreMenusOpen on P1: main menu, pre-match lobby, Esc menu, map vote /
// end-of-match dialogs), P1 plays on a pad, the game window is the foreground window and our overlay menu is closed,
// pad 0's right stick moves the Windows cursor (clamped to the game window's client area) and A / RT = left click,
// LT = right click, B = Escape. The pad is read with XInputGetState (UE's ControllerId N = XInput user index N), the
// cursor and clicks go out with SendInput (absolute moves: no pointer acceleration). Nothing is ever emitted while the
// game window is not the foreground window.
#pragma once

void  Cursor_Init(const wchar_t* CmdLine, bool P1Pad);   // -utsplit_cursor=0|sendinput|post (default sendinput)
void  Cursor_Tick(void* World, float DeltaSeconds);      // viewport Tick (every frame)
bool  Cursor_Exec(const wchar_t* Rest);                  // utsplit.cursor* console commands
int   Cursor_GameWindowForeground();                     // 0.0.0.16: 1 game window in front, 0 not, -1 no window yet (Game volume)
