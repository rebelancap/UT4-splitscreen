// UTSplit 0.0.0.10 (fixes 0.0.0.11) — pad cursor for UT's own menus. See cursor.h and docs/DESIGN.md §2.1.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <math.h>

#include "cursor.h"
#include "players.h"
#include "overlay.h"
#include "settings.h"
#include "input.h"

namespace
{
// XInput without its header: the documented XINPUT_STATE layout
struct FXGamepad { WORD wButtons; BYTE bLeftTrigger, bRightTrigger; SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY; };
struct FXState { DWORD dwPacketNumber; FXGamepad Gamepad; };
typedef DWORD (WINAPI* XGetState_t)(DWORD Index, FXState* State);
typedef bool (*AreMenusOpen_t)(void* LP);
const WORD XB_A = 0x1000, XB_B = 0x2000;

XGetState_t pXGetState;
AreMenusOpen_t pAreMenusOpen;
bool gReady = false, gP1Pad = false;
int  gMode = 1;               // 0 off, 1 SendInput, 2 PostMessage to the game window, 3 detect + log only (test)
HWND gWnd = nullptr;
ULONGLONG gWndCheckMs = 0, gMenuCheckMs = 0;
bool gMenusOpen = false, gActive = false;
int  gWhyLogged = -1;
float gAccX = 0.f, gAccY = 0.f;  // sub-pixel remainder
bool gPrevA = false, gPrevB = false, gPrevRT = false, gPrevLT = false;
bool gDownL = false, gDownR = false;
unsigned gMoves = 0, gClicks = 0;
POINT gLastLogged = { -1, -1 };
ULONGLONG gLastPosLogMs = 0;
// test overrides (utsplit.cursortest / cursorbtn)
struct FTest { bool Stick; float RX, RY; ULONGLONG EndMs; int Btn; int BtnPhase; ULONGLONG BtnMs; POINT Before; } gT;

BOOL CALLBACK FindWnd(HWND H, LPARAM P)
{
    DWORD Pid = 0;
    GetWindowThreadProcessId(H, &Pid);
    if (Pid != GetCurrentProcessId() || !IsWindowVisible(H) || GetWindow(H, GW_OWNER)) return TRUE;
    wchar_t Cls[64] = L"";
    GetClassNameW(H, Cls, 64);
    if (_wcsicmp(Cls, L"UnrealWindow") != 0) return TRUE;
    RECT R; GetClientRect(H, &R);
    HWND* Best = (HWND*)P;
    if (!*Best) { *Best = H; return TRUE; }
    RECT B; GetClientRect(*Best, &B);
    if ((R.right - R.left) * (R.bottom - R.top) > (B.right - B.left) * (B.bottom - B.top)) *Best = H;
    return TRUE;
}

HWND GameWnd()
{
    ULONGLONG Now = GetTickCount64();
    if (gWnd && IsWindow(gWnd) && Now - gWndCheckMs < 5000) return gWnd;
    gWndCheckMs = Now;
    HWND H = nullptr;
    EnumWindows(&FindWnd, (LPARAM)&H);
    if (H != gWnd) UTSplit_Log(L"cursor: game window %p (was %p)", H, gWnd);
    gWnd = H;
    return gWnd;
}

bool Foreground(HWND W)
{
    HWND F = GetForegroundWindow();
    return W && F && (F == W || GetAncestor(F, GA_ROOTOWNER) == W);
}

void SendMove(HWND W, int X, int Y)   // screen coordinates, already clamped to the client area
{
    if (gMode == 2)
    {
        POINT C = { X, Y }; ScreenToClient(W, &C);
        SetCursorPos(X, Y);
        PostMessageW(W, WM_MOUSEMOVE, (gDownL ? MK_LBUTTON : 0) | (gDownR ? MK_RBUTTON : 0), MAKELPARAM(C.x, C.y));
        return;
    }
    int VX = GetSystemMetrics(SM_XVIRTUALSCREEN), VY = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int VW = GetSystemMetrics(SM_CXVIRTUALSCREEN), VH = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (VW <= 1 || VH <= 1) return;
    INPUT I = {};
    I.type = INPUT_MOUSE;
    I.mi.dx = (LONG)(((double)(X - VX) * 65535.0) / (VW - 1) + 0.5);
    I.mi.dy = (LONG)(((double)(Y - VY) * 65535.0) / (VH - 1) + 0.5);
    I.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    SendInput(1, &I, sizeof(I));
}

void SendButton(HWND W, bool Right, bool Down)
{
    if (Right) gDownR = Down; else gDownL = Down;
    ++gClicks;
    POINT P; GetCursorPos(&P);
    UTSplit_Log(L"cursor: %s %s at %ld,%ld (%s)", Right ? L"right" : L"left", Down ? L"down" : L"up", P.x, P.y,
                gMode == 2 ? L"PostMessage" : L"SendInput");
    if (gMode == 2)
    {
        POINT C = P; ScreenToClient(W, &C);
        UINT Msg = Right ? (Down ? WM_RBUTTONDOWN : WM_RBUTTONUP) : (Down ? WM_LBUTTONDOWN : WM_LBUTTONUP);
        WPARAM Wp = (gDownL ? MK_LBUTTON : 0) | (gDownR ? MK_RBUTTON : 0);
        PostMessageW(W, Msg, Wp, MAKELPARAM(C.x, C.y));
        return;
    }
    INPUT I = {};
    I.type = INPUT_MOUSE;
    I.mi.dwFlags = Right ? (Down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP) : (Down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP);
    SendInput(1, &I, sizeof(I));
}

void SendEscape(HWND W)
{
    UTSplit_Log(L"cursor: B -> Escape (%s)", gMode == 2 ? L"PostMessage" : L"SendInput");
    if (gMode == 2)
    {
        PostMessageW(W, WM_KEYDOWN, VK_ESCAPE, 0x00010001);
        PostMessageW(W, WM_KEYUP, VK_ESCAPE, (LPARAM)0xC0010001);
        return;
    }
    INPUT I[2] = {};
    I[0].type = I[1].type = INPUT_KEYBOARD;
    I[0].ki.wVk = I[1].ki.wVk = VK_ESCAPE;
    I[0].ki.wScan = I[1].ki.wScan = (WORD)MapVirtualKeyW(VK_ESCAPE, MAPVK_VK_TO_VSC);
    I[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, I, sizeof(INPUT));
}

void ReleaseAll(HWND W)
{
    // 0.0.0.11: always send the up for a button we put down, in front or not. A synthetic SendInput LEFTDOWN is
    // system-wide: skipping its up after a focus loss left the button latched for whatever window was active.
    if (gDownL) SendButton(W, false, false);
    if (gDownR) SendButton(W, true, false);
    gDownL = gDownR = false;
}

// 0.0.0.11: a press is emitted only while the Windows cursor is inside the game window's client area and that point
// belongs to the game window (not the title bar / close button, another monitor or a window on top).
bool CursorInGame(HWND W, POINT* At)
{
    POINT P = {}; GetCursorPos(&P);
    if (At) *At = P;
    if (!W) return false;
    RECT CR; GetClientRect(W, &CR);
    POINT C = P; ScreenToClient(W, &C);
    if (!PtInRect(&CR, C)) return false;
    HWND H = WindowFromPoint(P);
    return H && (H == W || GetAncestor(H, GA_ROOT) == W);
}

void PressButton(HWND W, bool Right)
{
    POINT P;
    if (!CursorInGame(W, &P))
    {
        UTSplit_Log(L"cursor: %s click skipped: the cursor (%ld,%ld) is outside the game window's client area",
                    Right ? L"right" : L"left", P.x, P.y);
        return;   // no down sent -> no up owed (gDown stays false)
    }
    SendButton(W, Right, true);
}

// 0 active; else why not (logged on change)
int WhyOff(void* World, HWND W)
{
    if (!gReady || gMode == 0) return 1;
    if (!gP1Pad) return 2;
    if (Players_SlotPad(1) < 0 || Players_SlotPad(1) > 3) return 10;   // 0.0.0.17: no Player 1 pad yet
    if (!W) return 3;
    if (UTSplit_OverlayIsOpen(1)) return 5;
    void* LP = Players_SlotLP(1);
    if (!LP || !World) return 6;
    ULONGLONG Now = GetTickCount64();
    if (Now - gMenuCheckMs >= 100) { gMenuCheckMs = Now; gMenusOpen = pAreMenusOpen(LP); }   // walks UMG widgets: 10 Hz
    if (!gMenusOpen) return 7;
    if (!Foreground(W)) return 4;   // checked last so the log shows "UT menu open, but not in front"
    if (gMode == 3) return 9;       // -utsplit_cursor=log: detection only, never emits (agent runs while Austin is at the PC)
    CURSORINFO CI = { sizeof(CI) };
    if (GetCursorInfo(&CI) && !(CI.flags & CURSOR_SHOWING)) return 8;
    return 0;
}

const wchar_t* WhyText(int W)
{
    switch (W)
    {
    case 0: return L"ACTIVE (UT menu open, P1 on a pad, game window in front)";
    case 1: return L"off (disabled / not ready)";
    case 2: return L"off (Player 1 uses keyboard + mouse)";
    case 3: return L"off (no game window found)";
    case 4: return L"idle (UT menu open, but the game window is not the foreground window: nothing is emitted)";
    case 5: return L"idle (our player 1 menu is open)";
    case 6: return L"idle (no player 1 / world)";
    case 7: return L"idle (no UT menu open)";
    case 8: return L"idle (UT menu open but the Windows cursor is hidden)";
    case 9: return L"WOULD BE ACTIVE (UT menu open, game window in front) - detection-only mode, nothing emitted";
    case 10: return L"idle (no Player 1 pad yet: the first pad to press Start or A)";
    }
    return L"?";
}
} // namespace

void Cursor_Init(const wchar_t* CmdLine, bool P1Pad)
{
    gP1Pad = P1Pad;
    const wchar_t* M = wcsstr(CmdLine, L"-utsplit_cursor=");
    if (M)
    {
        M += wcslen(L"-utsplit_cursor=");
        if (!_wcsnicmp(M, L"0", 1) || !_wcsnicmp(M, L"off", 3)) gMode = 0;
        else if (!_wcsnicmp(M, L"post", 4)) gMode = 2;
        else if (!_wcsnicmp(M, L"log", 3)) gMode = 3;
        else gMode = 1;
    }
    HMODULE X = LoadLibraryW(L"xinput1_4.dll");
    if (!X) X = LoadLibraryW(L"xinput1_3.dll");
    if (!X) X = LoadLibraryW(L"xinput9_1_0.dll");
    pXGetState = X ? (XGetState_t)GetProcAddress(X, "XInputGetState") : nullptr;
    HMODULE UT = GetModuleHandleW(L"UE4-UnrealTournament-Win64-Shipping.dll");
    pAreMenusOpen = UT ? (AreMenusOpen_t)GetProcAddress(UT, "?AreMenusOpen@UUTLocalPlayer@@UEAA_NXZ") : nullptr;
    gReady = pXGetState && pAreMenusOpen;
    LASTINPUTINFO LI = { sizeof(LI) };
    if (GetLastInputInfo(&LI)) UTSplit_Log(L"cursor: desktop input idle %lu s at launch", (unsigned long)((GetTickCount() - LI.dwTime) / 1000));
    UTSplit_Log(L"cursor: %s; mode %s; P1 %s; XInputGetState %p, UUTLocalPlayer::AreMenusOpen %p", gReady ? L"ready" : L"OFF (missing)",
                gMode == 0 ? L"off" : gMode == 2 ? L"PostMessage" : gMode == 3 ? L"detect-only (log)" : L"SendInput",
                P1Pad ? L"pad (cursor on in UT's menus)" : L"keyboard+mouse (cursor off)", pXGetState, pAreMenusOpen);
}

void Cursor_Tick(void* World, float Dt)
{
    if (!gReady) return;
    HWND W = GameWnd();
    int Why = WhyOff(World, W);
    if (Why != gWhyLogged)
    {
        gWhyLogged = Why;
        POINT P = {}; GetCursorPos(&P);
        UTSplit_Log(L"cursor: %s; cursor at %ld,%ld", WhyText(Why), P.x, P.y);
    }
    bool On = Why == 0;
    ULONGLONG Ms = GetTickCount64();
    if (gT.Stick && Ms >= gT.EndMs)
    {
        gT.Stick = false;
        POINT P; GetCursorPos(&P);
        UTSplit_Log(L"cursortest: end: cursor %ld,%ld -> %ld,%ld (delta %ld,%ld); %u moves so far", gT.Before.x, gT.Before.y, P.x, P.y,
                    P.x - gT.Before.x, P.y - gT.Before.y, gMoves);
    }
    // P1's pad: 0.0.0.17 whichever XInput slot is Player 1's (the first to press Start or A), read by input.cpp's poll
    int Pad = Players_SlotPad(1);
    FUTSXPad S = {};
    bool Have = gP1Pad && Pad >= 0 && Pad <= 3 && Input_XPad(Pad, &S);
    float RX = Have ? S.RX / 32767.f : 0.f, RY = Have ? S.RY / 32767.f : 0.f;
    bool A = Have && (S.Buttons & XB_A), B = Have && (S.Buttons & XB_B);
    bool RT = Have && S.RT > 77, LT = Have && S.LT > 77;   // trigger threshold 0.3
    if (gT.Stick) { RX = gT.RX; RY = gT.RY; }
    if (gT.Btn)
    {
        bool Down = gT.BtnPhase == 1;   // synthetic press for ~100 ms, then release
        if (gT.Btn == 1) A = A || Down; else if (gT.Btn == 2) B = B || Down; else if (gT.Btn == 3) RT = RT || Down; else LT = LT || Down;
        if (gT.BtnPhase == 1 && Ms - gT.BtnMs >= 100) gT.BtnPhase = 2;
        else if (gT.BtnPhase == 2) { gT.Btn = 0; gT.BtnPhase = 0; }
    }
    if (On != gActive)
    {
        gActive = On;
        if (!On) ReleaseAll(W);
        gAccX = gAccY = 0.f;
        // buttons already held when the cursor turns on do not click (e.g. the A that started the match)
        gPrevA = A; gPrevB = B; gPrevRT = RT; gPrevLT = LT;
        if (gT.Btn) gPrevA = gPrevB = gPrevRT = gPrevLT = false;
    }
    if (!On) return;
    // stick -> cursor: radial inner deadzone 0.15 with rescale (full from 0.95), mild power curve (exponent 1.6)
    float Mag = sqrtf(RX * RX + RY * RY);
    float M = Mag <= 0.15f ? 0.f : fminf(1.f, (Mag - 0.15f) / (0.95f - 0.15f));
    RECT CR; GetClientRect(W, &CR);
    POINT TL = { CR.left, CR.top }, BR = { CR.right - 1, CR.bottom - 1 };
    ClientToScreen(W, &TL); ClientToScreen(W, &BR);
    if (M > 0.f && Dt > 0.f && Dt < 0.25f)
    {
        float C = powf(M, 1.6f);
        float H = (float)(CR.bottom - CR.top);
        // reference: 500 menu units/s on a 480-unit-high menu x cursor speed -> about one window height per second
        float Speed = (H > 100.f ? H : 720.f) * (500.f / 480.f) * Settings_CursorSpeed();
        gAccX += RX / Mag * C * Speed * Dt;
        gAccY -= RY / Mag * C * Speed * Dt;   // XInput: + = up; screen: + = down
        int DX = (int)gAccX, DY = (int)gAccY;
        if (DX || DY)
        {
            gAccX -= (float)DX; gAccY -= (float)DY;
            POINT P; GetCursorPos(&P);
            int X = P.x + DX, Y = P.y + DY;
            if (X < TL.x) X = TL.x;
            if (X > BR.x) X = BR.x;
            if (Y < TL.y) Y = TL.y;
            if (Y > BR.y) Y = BR.y;
            SendMove(W, X, Y);
            ++gMoves;
        }
    }
    if ((A || RT) != (gPrevA || gPrevRT))
    {
        if (A || RT) PressButton(W, false);
        else if (gDownL) SendButton(W, false, false);   // only release what we pressed (a skipped click owes no up)
    }
    if (LT != gPrevLT)
    {
        if (LT) PressButton(W, true);
        else if (gDownR) SendButton(W, true, false);
    }
    if (B && !gPrevB) SendEscape(W);
    gPrevA = A; gPrevB = B; gPrevRT = RT; gPrevLT = LT;
    if (Ms - gLastPosLogMs >= 500)
    {
        POINT P; GetCursorPos(&P);
        if (P.x != gLastLogged.x || P.y != gLastLogged.y)
        {
            UTSplit_Log(L"cursor: at %ld,%ld (client %ld,%ld..%ld,%ld; stick %.2f,%.2f; %u moves)", P.x, P.y, TL.x, TL.y, BR.x, BR.y, RX, RY,
                        gMoves);
            gLastLogged = P;
        }
        gLastPosLogMs = Ms;
    }
}

// Console (after "utsplit."):
//   cursor                        status
//   cursortest <rx> <ry> <ms>     hold P1's right stick (synthetic; ry + = up) and log the cursor before/after
//   cursorbtn <a|b|rt|lt>         synthetic press + release of that button (acts only while the cursor is active)
//   cursorto <fx> <fy>            move the cursor to that fraction of the game window (test; only while active)
bool Cursor_Exec(const wchar_t* Rest)
{
    if (_wcsnicmp(Rest, L"cursor", 6) != 0) return false;
    const wchar_t* A = Rest + 6;
    HWND W = GameWnd();
    POINT P = {}; GetCursorPos(&P);
    if (!_wcsnicmp(A, L"test ", 5))
    {
        float RX = 0, RY = 0; int Ms = 0;
        if (swscanf_s(A + 5, L"%f %f %d", &RX, &RY, &Ms) != 3) { UTSplit_Log(L"usage: utsplit.cursortest <rx> <ry> <ms>"); return true; }
        gT.Stick = true; gT.RX = RX; gT.RY = RY; gT.EndMs = GetTickCount64() + (ULONGLONG)(Ms > 0 ? Ms : 0); gT.Before = P;
        UTSplit_Log(L"cursortest: stick %.2f,%.2f for %d ms; cursor %ld,%ld; %s", RX, RY, Ms, P.x, P.y, WhyText(gWhyLogged));
        return true;
    }
    if (!_wcsnicmp(A, L"btn ", 4))
    {
        const wchar_t* B = A + 4;
        int K = !_wcsicmp(B, L"a") ? 1 : !_wcsicmp(B, L"b") ? 2 : !_wcsicmp(B, L"rt") ? 3 : !_wcsicmp(B, L"lt") ? 4 : 0;
        if (!K) { UTSplit_Log(L"usage: utsplit.cursorbtn <a|b|rt|lt>"); return true; }
        gT.Btn = K; gT.BtnPhase = 1; gT.BtnMs = GetTickCount64();
        UTSplit_Log(L"cursorbtn: %s at %ld,%ld; %s", B, P.x, P.y, WhyText(gWhyLogged));
        return true;
    }
    if (!_wcsicmp(A, L"menus"))   // 0.0.0.12: utsplit.cursormenus = UUTLocalPlayer::AreMenusOpen on P1 now (test evidence)
    {
        void* LP = Players_SlotLP(1);
        bool Open = LP && pAreMenusOpen && pAreMenusOpen(LP);
        UTSplit_Log(L"menus: UT AreMenusOpen(P1) = %d; our P1 overlay open %d", Open ? 1 : 0, UTSplit_OverlayIsOpen(1) ? 1 : 0);
        return true;
    }
    if (!_wcsnicmp(A, L"to ", 3))
    {
        float FX = 0, FY = 0;
        if (swscanf_s(A + 3, L"%f %f", &FX, &FY) != 2 || !W) { UTSplit_Log(L"usage: utsplit.cursorto <fx> <fy>"); return true; }
        if (gWhyLogged != 0) { UTSplit_Log(L"cursorto: not active (%s); nothing sent", WhyText(gWhyLogged)); return true; }
        RECT CR; GetClientRect(W, &CR);
        POINT T = { (LONG)(CR.right * FX), (LONG)(CR.bottom * FY) };
        ClientToScreen(W, &T);
        SendMove(W, T.x, T.y);
        UTSplit_Log(L"cursorto: %.2f,%.2f -> screen %ld,%ld (was %ld,%ld)", FX, FY, T.x, T.y, P.x, P.y);
        return true;
    }
    UTSplit_Log(L"cursor: %s; mode %s; window %p foreground %d; menus open %d; cursor %ld,%ld; %u moves, %u button events; speed %.2f",
                WhyText(gWhyLogged), gMode == 0 ? L"off" : gMode == 2 ? L"PostMessage" : gMode == 3 ? L"detect-only (log)" : L"SendInput", W, Foreground(W) ? 1 : 0,
                gMenusOpen ? 1 : 0, P.x, P.y, gMoves, gClicks, Settings_CursorSpeed());
    return true;
}

// 0.0.0.16 Game volume: 1 = UT's game window (or a window it owns) is the foreground window, 0 = not, -1 = no game window yet.
int Cursor_GameWindowForeground()
{
    HWND W = GameWnd();
    if (!W) return -1;
    return Foreground(W) ? 1 : 0;
}
