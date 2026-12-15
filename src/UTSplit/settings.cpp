// UTSplit M2 T2 — Splitscreen settings page + layout hook. See settings.h.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <share.h>
#include <math.h>

#include "funchook.h"
#include "settings.h"
#include "players.h"
#include "input.h"
#include "overlay.h"
#include "cursor.h"
#include "net.h"
#include "profiles.h"

namespace
{
typedef void (*VCVoid_t)(void* VC);

VCVoid_t pOrigUpdateType;   // UUTGameViewportClient::UpdateActiveSplitscreenType (trampoline)
VCVoid_t pLayoutPlayers;    // UGameViewportClient::LayoutPlayers (UT does not override it)
// "Game volume" (0.0.0.14, reworked 0.0.0.16): FApp::VolumeMultiplier (Core data export) is read by Engine
// FActiveSound::UpdateWaveInstances and XAudio2; Core FWindowsPlatformMisc::PumpMessages(true) writes it (focused 1.0, else
// FApp::GetUnfocusedVolumeMultiplier(); work/rea-m5.md section 4). We never read it back: every write is computed from scratch,
// Game volume x (game window in front ? 1.0 : the engine's unfocused multiplier), so nothing can compound. Written from the
// viewport Tick (every frame) and after every PumpMessages call (closes the window between the engine's write and our Tick,
// and covers loading screens where the viewport does not tick). UT's saved audio settings are not touched.
typedef void (*PumpMessages_t)(bool bFromMainLoop);
typedef float (*GetUnfocusedVol_t)();
PumpMessages_t pOrigPump;
GetUnfocusedVol_t pGetUnfocusedVol;   // FApp::GetUnfocusedVolumeMultiplier (Core export; reads [Audio] UnfocusedVolumeMultiplier)
float* pAppVolume;                    // &FApp::VolumeMultiplier (Core data export); null = lever off (never written)
float gLoggedVolume = -1.f;
int gLoggedFocus = -2;
bool gVolFront = false;   // test driver -utsplit_volfront=1: treat the game window as in front (agent-launched windows never are)
const size_t OFF_UGVC_ActiveSplitscreenType = 0x78;   // shipped Engine 0x1805673a0 and UT 0x1802b7910 both write [this+0x78]

struct FVals { int TwoSide; int WideBottom; int JoinKey; int HoldMs; int Hint; int Max; int P1Pad; int MenuSize; int AimAllow; int Enabled; int Cursor; int Volume; int P1PadIdx; int AutoStart; int LostPad; int Border; };
FVals gFile, gLive;   // MenuSize = index into kMenuSizes; Enabled = "Splitscreen" (next launch, file only)
struct FOver { bool TwoSide, WideBottom, JoinKey, HoldMs, Hint, Max, P1Pad, AimAllow; } gOver;
bool gEnabled = false, gHookOk = false, gMigrated = false;
int gFileVersion = 0;   // 0.0.0.10: `settings_version "2"`; a file without it was written by <= 0.0.0.9
wchar_t gPath[MAX_PATH * 2];
int gLastBefore = -1, gLastAfter = -1;

const int kJoinKeys[] = { PK_A, PK_B, PK_X, PK_Y, PK_LB, PK_RB };
const wchar_t* const kJoinKeyNames[] = { L"A", L"B", L"X", L"Y", L"LB", L"RB" };
const int kHolds[] = { 0, 300, 500, 700, 1000, 1500 };
const wchar_t* const kHoldNames[] = { L"Press", L"Hold 0.3 s", L"Hold 0.5 s", L"Hold 0.7 s", L"Hold 1 s", L"Hold 1.5 s" };
const wchar_t* const kTwo[] = { L"Top / bottom", L"Side by side" };
const wchar_t* const kThree[] = { L"Wide view on top", L"Wide view on bottom" };
const wchar_t* const kHint[] = { L"Off", L"When a pad is used", L"10 s at start" };
const wchar_t* const kP1[] = { L"Keyboard + mouse", L"Gamepad" };
// 0.0.0.17 "Player 1 pad": 0 = the first pad to press Start or A, 1..4 = XInput slot 0..3
// 0.0.0.17 "Auto-start match": seconds before a match we host starts by itself
const int kAutoS[] = { 5, 10, -1 };
const wchar_t* const kAutoNames[] = { L"5 s", L"10 s", L"Off" };
const wchar_t* const kP1Pad[] = { L"First to press Start", L"Controller 1", L"Controller 2", L"Controller 3", L"Controller 4" };
const float kMenuSizes[] = { 0.5f, 0.75f, 1.f, 1.25f, 1.5f };
const wchar_t* const kMenuSizeNames[] = { L"0.50x", L"0.75x", L"1.00x", L"1.25x", L"1.50x" };
const wchar_t* const kOffOnS[] = { L"Off", L"On" };
const wchar_t* const kEnabled[] = { L"Disabled (next launch)", L"Enabled" };
// 0.0.0.21 "Lost pad" (players 2-4) and "View borders" (AQtion cl_splitBorder)
const wchar_t* const kLostPad[] = { L"Wait for a pad", L"Remove after 30 s" };
const wchar_t* const kBorder[] = { L"Off", L"Thin", L"Thick" };
const wchar_t* const kBorderKw[] = { L"off", L"thin", L"thick" };
const int kCursorPct[] = { 50, 75, 100, 125, 150, 175, 200 };
const wchar_t* const kCursorNames[] = { L"50 %", L"75 %", L"100 %", L"125 %", L"150 %", L"175 %", L"200 %" };
const int kNumVol = 16;   // 0.0.0.14 Game volume 0..150 % in steps of 10 (index * 10), default 50 %
const wchar_t* const kVolNames[kNumVol] = { L"0 %", L"10 %", L"20 %", L"30 %", L"40 %", L"50 %", L"60 %", L"70 %", L"80 %",
                                            L"90 %", L"100 % (UT's own)", L"110 %", L"120 %", L"130 %", L"140 %", L"150 %" };

// Choice indices shown on the page (rebuilt from gLive each frame)
int cTwo, cThree, cKey, cHold, cHint, cP1, cSize, cAim, cEnabled, cCursor, cVolume, cP1Pad, cAuto, cLostPad, cBorder;

void Defaults(FVals& V)
{
    // 0.0.0.10: Player 1 uses a gamepad by default (reference §1.3); keyboard + mouse still drive P1 at the same time.
    V.TwoSide = 0; V.WideBottom = 1; V.JoinKey = PK_A; V.HoldMs = 700; V.Hint = 1; V.Max = UTS_MAX_SLOTS; V.P1Pad = 1;
    V.MenuSize = 2; V.AimAllow = 1; V.Enabled = 1; V.Cursor = 2; V.Volume = 5; V.P1PadIdx = 0; V.AutoStart = 0;
    V.LostPad = 0; V.Border = 1;   // 0.0.0.21: wait for a pad; thin borders
}
int SizeIndex(const wchar_t* Val)
{
    wchar_t* E = nullptr; double D = wcstod(Val, &E);
    for (int i = 0; i < 5; ++i) if (E != Val && fabs(D - kMenuSizes[i]) < 0.01) return i;
    return -1;
}

bool HasSwitch(const wchar_t* CmdLine, const wchar_t* Key)
{
    size_t L = wcslen(Key);
    for (const wchar_t* P = CmdLine; (P = wcsstr(P, Key)) != nullptr; P += L)
        if ((P == CmdLine || P[-1] == L' ' || P[-1] == L'"') && P[L] == L'=') return true;
    return false;
}
void SwitchStr(const wchar_t* CmdLine, const wchar_t* Key, wchar_t* Out, size_t N)
{
    Out[0] = 0;
    size_t L = wcslen(Key);
    for (const wchar_t* P = CmdLine; (P = wcsstr(P, Key)) != nullptr; P += L)
        if ((P == CmdLine || P[-1] == L' ' || P[-1] == L'"') && P[L] == L'=')
        {
            const wchar_t* V = P + L + 1; size_t i = 0;
            while (V[i] && V[i] != L' ' && V[i] != L'"' && i + 1 < N) { Out[i] = V[i]; ++i; }
            Out[i] = 0;
            return;
        }
}

int CursorIndex(int Pct) { for (int i = 0; i < 7; ++i) if (kCursorPct[i] == Pct) return i; return -1; }

int KeyIndex(int K) { for (int i = 0; i < 6; ++i) if (kJoinKeys[i] == K) return i; return 0; }
int HoldIndex(int Ms)
{
    int Best = 0;
    for (int i = 1; i < 6; ++i) if (abs(kHolds[i] - Ms) < abs(kHolds[Best] - Ms)) Best = i;
    return Best;
}

void Load()
{
    Defaults(gFile);
    gFileVersion = 0;
    bool SawKbm = false;
    FILE* F = _wfsopen(gPath, L"rb", _SH_DENYNO);
    if (!F) { UTSplit_Log(L"settings: %s not found; defaults", gPath); return; }
    char Raw[8192]; size_t N = fread(Raw, 1, sizeof(Raw) - 1, F); fclose(F); Raw[N] = 0;
    wchar_t W[8192]; int WN = MultiByteToWideChar(CP_UTF8, 0, Raw, (int)N, W, 8191); W[WN > 0 ? WN : 0] = 0;
    wchar_t* Ctx = nullptr;
    for (wchar_t* Line = wcstok_s(W, L"\r\n", &Ctx); Line; Line = wcstok_s(nullptr, L"\r\n", &Ctx))
    {
        while (*Line == L' ' || *Line == L'\t' || *Line == 0xFEFF) ++Line;
        if (!*Line || (Line[0] == L'/' && Line[1] == L'/')) continue;
        wchar_t Kw[64] = L"", Val[64] = L"";
        if (swscanf_s(Line, L"%63s \"%63[^\"]\"", Kw, (unsigned)_countof(Kw), Val, (unsigned)_countof(Val)) < 2 &&
            swscanf_s(Line, L"%63s %63s", Kw, (unsigned)_countof(Kw), Val, (unsigned)_countof(Val)) < 2) continue;
        bool Ok = true;
        if (!_wcsicmp(Kw, L"two_players")) { if (!_wcsicmp(Val, L"side_by_side")) gFile.TwoSide = 1; else if (!_wcsicmp(Val, L"top_bottom")) gFile.TwoSide = 0; else Ok = false; }
        else if (!_wcsicmp(Kw, L"three_players")) { if (!_wcsicmp(Val, L"wide_bottom")) gFile.WideBottom = 1; else if (!_wcsicmp(Val, L"wide_top")) gFile.WideBottom = 0; else Ok = false; }
        else if (!_wcsicmp(Kw, L"join_button")) { int K = Input_KeyFromName(Val); bool In = false; for (int k : kJoinKeys) In |= k == K; if (In) gFile.JoinKey = K; else Ok = false; }
        else if (!_wcsicmp(Kw, L"join_hold_ms")) { int V = _wtoi(Val); if (V >= 0 && V <= 5000) gFile.HoldMs = V; else Ok = false; }
        else if (!_wcsicmp(Kw, L"join_hint")) { if (!_wcsicmp(Val, L"off")) gFile.Hint = 0; else if (!_wcsicmp(Val, L"pad")) gFile.Hint = 1; else if (!_wcsicmp(Val, L"start")) gFile.Hint = 2; else Ok = false; }
        else if (!_wcsicmp(Kw, L"max_players"))   // 0.0.0.20: no Max players setting (fixed at 4, as Quake3e); an old line is ignored
        {
            static bool Logged = false;
            if (!Logged) { Logged = true; UTSplit_Log(L"settings: max_players \"%s\" ignored (0.0.0.20: always %d players; dropped at the next save)", Val, (int)UTS_MAX_SLOTS); }
        }
        else if (!_wcsicmp(Kw, L"p1_uses")) { if (!_wcsicmp(Val, L"pad")) gFile.P1Pad = 1; else if (!_wcsicmp(Val, L"kbm")) { gFile.P1Pad = 0; SawKbm = true; } else Ok = false; }
        else if (!_wcsicmp(Kw, L"auto_start")) { if (!_wcsicmp(Val, L"5")) gFile.AutoStart = 0; else if (!_wcsicmp(Val, L"10")) gFile.AutoStart = 1; else if (!_wcsicmp(Val, L"off")) gFile.AutoStart = 2; else Ok = false; }
        else if (!_wcsicmp(Kw, L"p1_pad")) { if (!_wcsicmp(Val, L"first")) gFile.P1PadIdx = 0; else if (Val[0] >= L'0' && Val[0] <= L'3' && !Val[1]) gFile.P1PadIdx = 1 + (Val[0] - L'0'); else Ok = false; }
        else if (!_wcsicmp(Kw, L"cursor_speed")) { int I = CursorIndex(_wtoi(Val)); if (I >= 0) gFile.Cursor = I; else Ok = false; }
        else if (!_wcsicmp(Kw, L"game_volume")) { int V = _wtoi(Val); if (V >= 0 && V <= 150) gFile.Volume = (V + 5) / 10; else Ok = false; }
        else if (!_wcsicmp(Kw, L"lost_pad")) { if (!_wcsicmp(Val, L"wait")) gFile.LostPad = 0; else if (!_wcsicmp(Val, L"remove_30s")) gFile.LostPad = 1; else Ok = false; }
        else if (!_wcsicmp(Kw, L"view_borders")) { int B = -1; for (int i = 0; i < 3; ++i) if (!_wcsicmp(Val, kBorderKw[i])) B = i; if (B >= 0) gFile.Border = B; else Ok = false; }
        else if (!_wcsicmp(Kw, L"settings_version")) gFileVersion = _wtoi(Val);
        else if (!_wcsicmp(Kw, L"menu_size")) { int I = SizeIndex(Val); if (I >= 0) gFile.MenuSize = I; else Ok = false; }
        else if (!_wcsicmp(Kw, L"aim_assist_allowed")) { if (!_wcsicmp(Val, L"on")) gFile.AimAllow = 1; else if (!_wcsicmp(Val, L"off")) gFile.AimAllow = 0; else Ok = false; }
        else if (!_wcsicmp(Kw, L"splitscreen")) { if (!_wcsicmp(Val, L"enabled")) gFile.Enabled = 1; else if (!_wcsicmp(Val, L"disabled")) gFile.Enabled = 0; else Ok = false; }
        else Ok = false;
        if (!Ok) UTSplit_Log(L"settings: ignored line \"%s\"", Line);
    }
    UTSplit_Log(L"settings: loaded %s (settings_version %d)", gPath, gFileVersion);
    if (gFileVersion < 2 && SawKbm)
    {
        // <= 0.0.0.9 wrote p1_uses "kbm" (the old default) into every new file, so it cannot be told from a choice: migrate
        // once to the new default. A keyboard-only player switches it back in Splitscreen settings (CHANGELOG 0.0.0.10).
        gFile.P1Pad = 1;
        gMigrated = true;
        UTSplit_Log(L"settings: migrated a pre-0.0.0.10 file: p1_uses \"kbm\" (the old default) -> \"pad\" (the new default)");
    }
}

void Save()
{
    if (!gPath[0]) return;
    const wchar_t* HintW[] = { L"off", L"pad", L"start" };
    wchar_t T[2048];
    _snwprintf_s(T, _countof(T), _TRUNCATE,
                 L"// UT4-splitscreen settings (host). One `keyword \"value\"` per line; command-line switches override them.\r\n"
                 L"two_players \"%s\"\r\nthree_players \"%s\"\r\njoin_button \"%s\"\r\njoin_hold_ms \"%d\"\r\njoin_hint \"%s\"\r\n"
                 L"p1_uses \"%s\"\r\nmenu_size \"%.2f\"\r\naim_assist_allowed \"%s\"\r\nsplitscreen \"%s\"\r\n"
                 L"cursor_speed \"%d\"\r\ngame_volume \"%d\"\r\np1_pad \"%s\"\r\nauto_start \"%s\"\r\nlost_pad \"%s\"\r\nview_borders \"%s\"\r\n"
                 L"settings_version \"2\"\r\n",
                 gFile.TwoSide ? L"side_by_side" : L"top_bottom", gFile.WideBottom ? L"wide_bottom" : L"wide_top",
                 Input_KeyLabel(gFile.JoinKey), gFile.HoldMs, HintW[gFile.Hint < 0 || gFile.Hint > 2 ? 1 : gFile.Hint],
                 gFile.P1Pad ? L"pad" : L"kbm", kMenuSizes[gFile.MenuSize], gFile.AimAllow ? L"on" : L"off",
                 gFile.Enabled ? L"enabled" : L"disabled", kCursorPct[(gFile.Cursor >= 0 && gFile.Cursor < 7) ? gFile.Cursor : 2],
                 (gFile.Volume >= 0 && gFile.Volume < kNumVol ? gFile.Volume : 5) * 10,
                 gFile.P1PadIdx == 1 ? L"0" : gFile.P1PadIdx == 2 ? L"1" : gFile.P1PadIdx == 3 ? L"2" : gFile.P1PadIdx == 4 ? L"3" : L"first",
                 gFile.AutoStart == 1 ? L"10" : gFile.AutoStart == 2 ? L"off" : L"5", gFile.LostPad ? L"remove_30s" : L"wait",
                 kBorderKw[(gFile.Border >= 0 && gFile.Border < 3) ? gFile.Border : 1]);
    char Raw[4096];
    int N = WideCharToMultiByte(CP_UTF8, 0, T, (int)wcslen(T), Raw, sizeof(Raw), nullptr, nullptr);
    wchar_t Tmp[MAX_PATH * 2 + 8];
    _snwprintf_s(Tmp, _countof(Tmp), _TRUNCATE, L"%s.tmp", gPath);
    FILE* F = _wfsopen(Tmp, L"wb", _SH_DENYWR);
    bool Ok = F && N > 0 && fwrite(Raw, 1, (size_t)N, F) == (size_t)N;
    if (F) Ok = (fclose(F) == 0) && Ok;
    if (Ok) Ok = MoveFileExW(Tmp, gPath, MOVEFILE_REPLACE_EXISTING) != 0;
    if (!Ok) DeleteFileW(Tmp);
    UTSplit_Log(L"settings: saved %s%s (two %s, three %s, join %s %d ms, hint %d, max %d, P1 %s)", gPath, Ok ? L"" : L" FAILED",
                kTwo[gFile.TwoSide], kThree[gFile.WideBottom], Input_KeyLabel(gFile.JoinKey), gFile.HoldMs, gFile.Hint, gFile.Max,
                kP1[gFile.P1Pad]);
}

void PushJoin()
{
    FUTSJoinOptions O;
    Players_GetOptions(&O);
    O.JoinKey = gLive.JoinKey; O.JoinHoldMs = gLive.HoldMs; O.HintMode = gLive.Hint; O.MaxPlayers = gLive.Max;
    Players_SetOptions(O);
}

void Relayout(const wchar_t* Why)
{
    void* VC = UTSplit_ViewportClient();
    if (!VC || !pLayoutPlayers) return;
    pLayoutPlayers(VC);   // calls UpdateActiveSplitscreenType (our hook) and resizes every player's view
    UTSplit_Log(L"settings: LayoutPlayers (%s): ActiveSplitscreenType now %u", Why, *((uint8_t*)VC + OFF_UGVC_ActiveSplitscreenType));
}

// UUTGameViewportClient::UpdateActiveSplitscreenType()
void HookUpdateType(void* VC)
{
    pOrigUpdateType(VC);
    if (!gEnabled || !VC) return;
    uint8_t* T = (uint8_t*)VC + OFF_UGVC_ActiveSplitscreenType;
    uint8_t Before = *T;
    if (Before == 1 || Before == 2) *T = gLive.TwoSide ? 2 : 1;            // TwoPlayer_Horizontal / _Vertical
    else if (Before == 3 || Before == 4) *T = gLive.WideBottom ? 4 : 3;    // ThreePlayer_FavorTop / _FavorBottom
    if (Before != gLastBefore || *T != gLastAfter)
    {
        gLastBefore = Before; gLastAfter = *T;
        UTSplit_Log(L"settings: UpdateActiveSplitscreenType: engine/UT chose %u -> %u", Before, *T);
    }
}

float VolumeScale() { return (gLive.Volume >= 0 && gLive.Volume < kNumVol ? gLive.Volume : 5) / 10.f; }

// Writes Game volume x (in front ? 1.0 : unfocused). Never reads *pAppVolume: no compounding. 100 % in front = exactly 1.0.
void ApplyVolume(const wchar_t* Why)
{
    if (!pAppVolume || !gEnabled) return;
    const int Fg = gVolFront ? 2 : Cursor_GameWindowForeground();   // -1 (no window yet, nothing plays): stock startup value 1.0
    const float Unfocused = pGetUnfocusedVol ? pGetUnfocusedVol() : 0.f;
    const float Scale = VolumeScale();
    const float V = Scale * (Fg != 0 ? 1.f : Unfocused);
    *pAppVolume = V;
    if (V != gLoggedVolume || (Fg != 0) != (gLoggedFocus != 0))
    {
        UTSplit_Log(L"volume (%s): Game volume %d %% x %s %.3f -> FApp::VolumeMultiplier %.3f", Why, (int)(Scale * 100.f + 0.5f),
                    Fg > 1 ? L"in front (-utsplit_volfront test)" : Fg > 0 ? L"in front" : Fg < 0 ? L"no window yet" : L"in background (unfocused multiplier)",
                    Fg != 0 ? 1.f : Unfocused, V);
        gLoggedVolume = V; gLoggedFocus = Fg;
    }
}

// After every FWindowsPlatformMisc::PumpMessages call (the engine may have just written 1.0 / unfocused): overwrite it.
void HookPump(bool bFromMainLoop)
{
    pOrigPump(bFromMainLoop);
    ApplyVolume(L"after pump");
}

// ---- page ----
enum { SA_Field = 1, SA_Guest, SA_P1Profile };

void Build(int Slot, int Page, FUTSExtPage& O)
{
    (void)Page;
    wcscpy_s(O.Title, L"Splitscreen settings");
    if (Slot != Players_HostSlot()) { UTSplit_ExtAdd(O, UTS_EXT_TEXT, 0, L"Only player 1 can change these."); return; }
    if (Slot != 1) wcscpy_s(O.Title, L"Splitscreen settings (host)");   // 0.0.0.10: a keyboard+mouse P1 has no pad menu
    cTwo = gLive.TwoSide; cThree = gLive.WideBottom; cKey = KeyIndex(gLive.JoinKey); cHold = HoldIndex(gLive.HoldMs);
    cHint = gLive.Hint; cP1 = gFile.P1Pad; cSize = gLive.MenuSize; cAim = gLive.AimAllow; cEnabled = gFile.Enabled;
    cCursor = gLive.Cursor; cVolume = gLive.Volume; cP1Pad = gFile.P1PadIdx; cAuto = gLive.AutoStart;
    cLostPad = gLive.LostPad; cBorder = gLive.Border;
    FUTSExtRow* R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, SA_Field, L"Game volume",
                                    pAppVolume ? L"Loudness of the whole game; 100 % = UT's own volume settings." : L"Not available in this build.");
    R->Choices = kVolNames; R->NumChoices = kNumVol; R->ChoiceVal = &cVolume;
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, SA_Field, L"Auto-start match", L"A match you host starts by itself after this countdown (nobody presses Enter).");
    R->Choices = kAutoNames; R->NumChoices = 3; R->ChoiceVal = &cAuto;
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, SA_Field, L"Two players", L"How two views share the screen.");
    R->Choices = kTwo; R->NumChoices = 2; R->ChoiceVal = &cTwo;
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, SA_Field, L"Three players", L"Which row holds the full-width view (top: player 1).");
    R->Choices = kThree; R->NumChoices = 2; R->ChoiceVal = &cThree;
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, SA_Field, L"View borders", L"A dark line between the players' views.");
    R->Choices = kBorder; R->NumChoices = 3; R->ChoiceVal = &cBorder;
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, SA_Field, L"Menu size", L"Size of these menus, notes and the join hint.");
    R->Choices = kMenuSizeNames; R->NumChoices = 5; R->ChoiceVal = &cSize;
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, SA_Field, L"Join button", L"The pad button a new player uses to join.");
    R->Choices = kJoinKeyNames; R->NumChoices = 6; R->ChoiceVal = &cKey;
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, SA_Field, L"Join by", L"Press joins at once; hold avoids joining by accident.");
    R->Choices = kHoldNames; R->NumChoices = 6; R->ChoiceVal = &cHold;
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, SA_Field, L"Join hint", L"The \"hold A to join\" line in player 1's view.");
    R->Choices = kHint; R->NumChoices = 3; R->ChoiceVal = &cHint;
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, SA_Field, L"Lost pad", L"Players 2-4 whose pad disconnects: any free pad takes over.");
    R->Choices = kLostPad; R->NumChoices = 2; R->ChoiceVal = &cLostPad;
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, SA_Field, L"Player 1 uses", gOver.P1Pad ? L"Takes effect at the next launch (this run: command line)."
                                                                        : L"Takes effect at the next launch.");
    R->Choices = kP1; R->NumChoices = 2; R->ChoiceVal = &cP1;
    if (Players_P1PadMode())   // 0.0.0.17: which pad is player 1's
    {
        R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, SA_Field, L"Player 1 pad", L"First to press: the first pad to press Start or A (again if it disconnects).");
        R->Choices = kP1Pad; R->NumChoices = 5; R->ChoiceVal = &cP1Pad;
    }
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, SA_Field, L"Cursor speed", L"Player 1's right-stick cursor in UT's own menus (pad).");
    R->Choices = kCursorNames; R->NumChoices = 7; R->ChoiceVal = &cCursor;
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, SA_Field, L"Allow aim assist (local games)", gOver.AimAllow ? L"Off for this run (command line)."
                                                                          : L"Players can turn on their own aim assist (pads, local matches).");
    R->Choices = kOffOnS; R->NumChoices = 2; R->ChoiceVal = &cAim;
    if (UTSplit_PageRegistered(UTS_PAGE_CONTROLS_GUEST))
        UTSplit_ExtAdd(O, UTS_EXT_SUBMENU, SA_Guest, L"Guest defaults (player settings, buttons)", L"What every new Guest and new profile starts with.");
    // 0.0.0.20: Player 1 profile, the same working row as the main-menu Splitscreen page (Guest / a profile / UT's own) when
    // player 1 opened this page and is not a LAN client; greyed otherwise (keyboard + mouse P1: the host pad player has
    // the page; LAN client: the server owns P1's name).
    if (Slot == 1 && !Net_IsClient())
    {
        wchar_t L[64];
        if (Profiles_SlotUTOwn(1)) wcscpy_s(L, L"Player 1 profile: UT's own");
        else _snwprintf_s(L, _countof(L), _TRUNCATE, L"Player 1 profile: %s", Profiles_SlotName(1));
        UTSplit_ExtAdd(O, UTS_EXT_SUBMENU, SA_P1Profile, L, L"Guest, one of your profiles, or UT's own.");
    }
    else UTSplit_ExtAdd(O, UTS_EXT_DISABLED, 0, L"Player 1 profile", nullptr, Net_IsClient() ? L"UT's own (LAN client)" : L"UT's own (keyboard + mouse)");
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, SA_Field, L"Splitscreen", L"Disabled: next launch UT runs as if UT4-splitscreen were not installed (-utsplit=1 turns it back on).");
    R->Choices = kEnabled; R->NumChoices = 2; R->ChoiceVal = &cEnabled;
    wchar_t T[64];
    if (gLive.HoldMs) _snwprintf_s(T, _countof(T), _TRUNCATE, L"Join: hold %s (%g s)", Input_KeyLabel(gLive.JoinKey), gLive.HoldMs / 1000.0);
    else _snwprintf_s(T, _countof(T), _TRUNCATE, L"Join: press %s", Input_KeyLabel(gLive.JoinKey));
    UTSplit_ExtAdd(O, UTS_EXT_TEXT, 0, T);
    FUTSJoinOptions J; Players_GetOptions(&J);
    _snwprintf_s(T, _countof(T), _TRUNCATE, L"Leave: hold Back+Start (%g s)", J.LeaveHoldMs / 1000.0);
    UTSplit_ExtAdd(O, UTS_EXT_TEXT, 0, T);
    UTSplit_ExtAdd(O, UTS_EXT_TEXT, 0, L"Menu: Start");
}

void Accept(int Slot, int Page, int RowId)
{
    (void)Page;
    if (RowId == SA_Guest) UTSplit_OverlayPush(Slot, UTS_PAGE_CONTROLS_GUEST, 1);
    else if (RowId == SA_P1Profile && Slot == 1) UTSplit_OverlayPushProfile(1);
}

void Change(int Slot, int Page, int RowId, int Dir)
{
    (void)Page; (void)RowId; (void)Dir;
    if (Slot != Players_HostSlot()) return;
    FVals Old = gLive;
    gLive.TwoSide = cTwo; gLive.WideBottom = cThree; gLive.JoinKey = kJoinKeys[cKey]; gLive.HoldMs = kHolds[cHold];
    gLive.Hint = cHint; gLive.MenuSize = cSize; gLive.AimAllow = cAim; gLive.Cursor = cCursor; gLive.Volume = cVolume;
    // an edited value is saved and no longer overridden by the command line
    if (Old.TwoSide != gLive.TwoSide) { gFile.TwoSide = gLive.TwoSide; gOver.TwoSide = false; }
    if (Old.WideBottom != gLive.WideBottom) { gFile.WideBottom = gLive.WideBottom; gOver.WideBottom = false; }
    if (Old.JoinKey != gLive.JoinKey) { gFile.JoinKey = gLive.JoinKey; gOver.JoinKey = false; }
    if (Old.HoldMs != gLive.HoldMs) { gFile.HoldMs = gLive.HoldMs; gOver.HoldMs = false; }
    if (Old.Hint != gLive.Hint) { gFile.Hint = gLive.Hint; gOver.Hint = false; }
    if (Old.MenuSize != gLive.MenuSize) gFile.MenuSize = gLive.MenuSize;
    if (Old.Cursor != gLive.Cursor) gFile.Cursor = gLive.Cursor;
    if (Old.Volume != gLive.Volume) { gFile.Volume = gLive.Volume; UTSplit_Log(L"settings: Game volume -> %d %%", gLive.Volume * 10); ApplyVolume(L"settings page"); }
    if (Old.AimAllow != gLive.AimAllow) { gFile.AimAllow = gLive.AimAllow; gOver.AimAllow = false; }
    if (gFile.Enabled != cEnabled)
    {
        gFile.Enabled = cEnabled;
        UTSplit_Note(Slot, cEnabled ? L"Splitscreen stays on" : L"Splitscreen is off from the next launch", 3.f);
    }
    if (gLive.LostPad != cLostPad)
    {
        gLive.LostPad = gFile.LostPad = cLostPad;
        UTSplit_Log(L"settings: Lost pad -> %s", kLostPad[cLostPad]);
        Players_SetLostPadRemove(cLostPad != 0);
    }
    if (gLive.Border != cBorder) { gLive.Border = gFile.Border = cBorder; UTSplit_Log(L"settings: View borders -> %s", kBorder[cBorder]); }
    if (gLive.AutoStart != cAuto) { gLive.AutoStart = gFile.AutoStart = cAuto; UTSplit_Log(L"settings: Auto-start match -> %s", kAutoNames[cAuto]); }
    if (gFile.P1PadIdx != cP1Pad)
    {
        gFile.P1PadIdx = cP1Pad;
        UTSplit_Log(L"settings: Player 1 pad -> %s", kP1Pad[cP1Pad]);
        Players_SetP1PadChoice(cP1Pad - 1);
    }
    if (gFile.P1Pad != cP1) { gFile.P1Pad = cP1; gOver.P1Pad = false; UTSplit_Note(Slot, L"Player 1 input changes at the next launch", 3.f); }
    UTSplit_Log(L"settings: changed: two %s, three %s, join %s %d ms, hint %d, max %d, P1 next launch %s, menu size %s, aim assist allowed %s, "
                L"splitscreen next launch %s", kTwo[gLive.TwoSide], kThree[gLive.WideBottom], Input_KeyLabel(gLive.JoinKey), gLive.HoldMs,
                gLive.Hint, gLive.Max, kP1[gFile.P1Pad], kMenuSizeNames[gLive.MenuSize], kOffOnS[gLive.AimAllow], kEnabled[gFile.Enabled]);
    if (Old.JoinKey != gLive.JoinKey || Old.HoldMs != gLive.HoldMs || Old.Hint != gLive.Hint || Old.Max != gLive.Max) PushJoin();
    if (Old.TwoSide != gLive.TwoSide || Old.WideBottom != gLive.WideBottom) Relayout(L"settings page");
    Save();
}


} // namespace

void Settings_Init(const wchar_t* CmdLine)
{
    gEnabled = true;
    Defaults(gFile);
    PWSTR Docs = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &Docs)))
    {
        wchar_t Dir[MAX_PATH * 2];
        _snwprintf_s(Dir, _countof(Dir), _TRUNCATE, L"%s\\UnrealTournament\\Saved\\UT4-splitscreen", Docs);
        CoTaskMemFree(Docs);
        SHCreateDirectoryExW(nullptr, Dir, nullptr);
        _snwprintf_s(gPath, _countof(gPath), _TRUNCATE, L"%s\\settings.txt", Dir);
        Load();
    }
    gLive = gFile;
    gOver.JoinKey = HasSwitch(CmdLine, L"-utsplit_joinbutton");
    gOver.HoldMs = HasSwitch(CmdLine, L"-utsplit_joinhold");
    gOver.Hint = HasSwitch(CmdLine, L"-utsplit_joinhint");
    gOver.Max = HasSwitch(CmdLine, L"-utsplit_max");
    gOver.P1Pad = HasSwitch(CmdLine, L"-utsplit_p1");
    wchar_t V[32];
    gOver.TwoSide = HasSwitch(CmdLine, L"-utsplit_layout2");
    if (gOver.TwoSide) { SwitchStr(CmdLine, L"-utsplit_layout2", V, _countof(V)); gLive.TwoSide = !_wcsicmp(V, L"side") ? 1 : 0; }
    gOver.WideBottom = HasSwitch(CmdLine, L"-utsplit_layout3");
    if (gOver.WideBottom) { SwitchStr(CmdLine, L"-utsplit_layout3", V, _countof(V)); gLive.WideBottom = !_wcsicmp(V, L"top") ? 0 : 1; }
    if (HasSwitch(CmdLine, L"-utsplit_volfront")) { SwitchStr(CmdLine, L"-utsplit_volfront", V, _countof(V)); gVolFront = _wtoi(V) != 0; }
    gOver.AimAllow = HasSwitch(CmdLine, L"-utsplit_aimassist");   // M3: -utsplit_aimassist=0 forces the host switch off for this run
    if (gOver.AimAllow) { SwitchStr(CmdLine, L"-utsplit_aimassist", V, _countof(V)); gLive.AimAllow = _wtoi(V) != 0 ? 1 : 0; }
    if (gPath[0] && (GetFileAttributesW(gPath) == INVALID_FILE_ATTRIBUTES || gMigrated)) Save();   // first run / migrated: write it
}

bool Settings_P1UsesPad() { return gFile.P1Pad != 0; }
bool Settings_LostPadRemove() { return gLive.LostPad != 0; }
int  Settings_ViewBorder() { return gEnabled ? ((gLive.Border >= 0 && gLive.Border < 3) ? gLive.Border : 1) : 0; }
int  Settings_AutoStartSeconds() { return gEnabled ? kAutoS[(gLive.AutoStart >= 0 && gLive.AutoStart < 3) ? gLive.AutoStart : 0] : -1; }
int  Settings_P1PadChoice() { return (gFile.P1PadIdx >= 1 && gFile.P1PadIdx <= 4) ? gFile.P1PadIdx - 1 : -1; }
bool Settings_Enabled() { return gFile.Enabled != 0; }
void Settings_Disable() { gEnabled = false; }
float Settings_MenuSize() { return gEnabled ? kMenuSizes[(gLive.MenuSize >= 0 && gLive.MenuSize < 5) ? gLive.MenuSize : 2] : 1.f; }
bool Settings_AimAssistAllowed() { return gEnabled && gLive.AimAllow != 0; }
float Settings_CursorSpeed() { return kCursorPct[(gLive.Cursor >= 0 && gLive.Cursor < 7) ? gLive.Cursor : 2] / 100.f; }

void Settings_ApplyToPlayers()
{
    if (!gEnabled) return;
    FUTSJoinOptions O;
    Players_GetOptions(&O);   // already holds the command-line values
    if (gOver.JoinKey) gLive.JoinKey = O.JoinKey; else O.JoinKey = gLive.JoinKey;
    if (gOver.HoldMs) gLive.HoldMs = O.JoinHoldMs; else O.JoinHoldMs = gLive.HoldMs;
    if (gOver.Hint) gLive.Hint = O.HintMode; else O.HintMode = gLive.Hint;
    // 0.0.0.20: no user setting: always UTS_MAX_SLOTS (4 = what UE 4.15's XInput reader supports); -utsplit_max= is a test switch
    if (gOver.Max) gLive.Max = O.MaxPlayers < 1 ? 1 : O.MaxPlayers; else O.MaxPlayers = gLive.Max = UTS_MAX_SLOTS;
    Players_SetOptions(O);
    UTSplit_Log(L"settings: live: menu size %s, aim assist allowed %s%s, splitscreen %s, cursor speed %s", kMenuSizeNames[gLive.MenuSize],
                kOffOnS[gLive.AimAllow], gOver.AimAllow ? L" (cmdline)" : L"", kEnabled[gFile.Enabled], kCursorNames[gLive.Cursor]);
    UTSplit_Log(L"settings: live: two %s%s, three %s%s, join %s%s %d ms%s, hint %d%s, max %d%s, P1 next launch %s%s",
                kTwo[gLive.TwoSide], gOver.TwoSide ? L" (cmdline)" : L"", kThree[gLive.WideBottom], gOver.WideBottom ? L" (cmdline)" : L"",
                Input_KeyLabel(gLive.JoinKey), gOver.JoinKey ? L" (cmdline)" : L"", gLive.HoldMs, gOver.HoldMs ? L" (cmdline)" : L"",
                gLive.Hint, gOver.Hint ? L" (cmdline)" : L"", gLive.Max, gOver.Max ? L" (cmdline)" : L"", kP1[gFile.P1Pad],
                gOver.P1Pad ? L" (this run: cmdline)" : L"");
}

int Settings_PrepareHooks(funchook* Hooks)
{
    HMODULE UT = GetModuleHandleW(L"UE4-UnrealTournament-Win64-Shipping.dll");
    HMODULE Eng = GetModuleHandleW(L"UE4-Engine-Win64-Shipping.dll");
    pOrigUpdateType = UT ? (VCVoid_t)GetProcAddress(UT, "?UpdateActiveSplitscreenType@UUTGameViewportClient@@UEAAXXZ") : nullptr;
    pLayoutPlayers = Eng ? (VCVoid_t)GetProcAddress(Eng, "?LayoutPlayers@UGameViewportClient@@UEAAXXZ") : nullptr;
    {
        HMODULE Core = GetModuleHandleW(L"UE4-Core-Win64-Shipping.dll");
        pOrigPump = Core ? (PumpMessages_t)GetProcAddress(Core, "?PumpMessages@FWindowsPlatformMisc@@SAX_N@Z") : nullptr;
        pGetUnfocusedVol = Core ? (GetUnfocusedVol_t)GetProcAddress(Core, "?GetUnfocusedVolumeMultiplier@FApp@@SAMXZ") : nullptr;
        float* Vol = Core ? (float*)GetProcAddress(Core, "?VolumeMultiplier@FApp@@0MA") : nullptr;
        int RP = (gEnabled && pOrigPump && Vol) ? funchook_prepare(Hooks, (void**)&pOrigPump, (void*)&HookPump) : -1;
        pAppVolume = RP == 0 ? Vol : nullptr;
        UTSplit_Log(L"settings: Game volume: PumpMessages hook %d, FApp::VolumeMultiplier %p (now %.3f), GetUnfocusedVolumeMultiplier %p "
                    L"(%.3f) -> %s; game volume %d %%", RP, Vol, Vol ? *Vol : -1.f, pGetUnfocusedVol,
                    pGetUnfocusedVol ? pGetUnfocusedVol() : -1.f, pAppVolume ? L"ready" : L"OFF", gLive.Volume * 10);
        ApplyVolume(L"startup");
    }
    if (!pOrigUpdateType || !pLayoutPlayers) { UTSplit_Log(L"settings: MISSING UpdateActiveSplitscreenType %p / LayoutPlayers %p; layout rows off", pOrigUpdateType, pLayoutPlayers); return -1; }
    int R = funchook_prepare(Hooks, (void**)&pOrigUpdateType, (void*)&HookUpdateType);
    gHookOk = R == 0;
    UTSplit_Log(L"settings: prepare UpdateActiveSplitscreenType=%d (ActiveSplitscreenType +0x%x)", R, (unsigned)OFF_UGVC_ActiveSplitscreenType);
    return R;
}

void Settings_InitPages()
{
    bool Ok = gEnabled;
    if (Ok)
    {
        FUTSExtProvider P = {};
        P.FirstPage = P.LastPage = UTS_PAGE_SETTINGS;
        P.Build = &Build; P.Change = &Change; P.Accept = &Accept;
        UTSplit_OverlayAddProvider(P);
    }
    UTSplit_Log(L"settings: page %s", Ok ? L"registered" : L"not registered");
}

void Settings_Tick() { ApplyVolume(L"tick"); }   // 0.0.0.16: viewport Tick, every frame (after the engine's pump)

bool Settings_TwoPlayerSideBySide() { return gEnabled && gLive.TwoSide != 0; }

bool Settings_Exec(const wchar_t* Rest)
{
    if (!_wcsnicmp(Rest, L"volume", 6))   // 0.0.0.14 test driver: utsplit.volume [0..150] (live only, not saved)
    {
        if (Rest[6] == L' ') { int V = _wtoi(Rest + 7); if (V >= 0 && V <= 150) { gLive.Volume = (V + 5) / 10; ApplyVolume(L"utsplit.volume"); } }
        UTSplit_Log(L"volume: Game volume %d %% (file %d %%); FApp::VolumeMultiplier now %.3f; game window in front %d", gLive.Volume * 10,
                    gFile.Volume * 10, pAppVolume ? *pAppVolume : -1.f, Cursor_GameWindowForeground());
        return true;
    }
    if (_wcsnicmp(Rest, L"settings", 8) != 0) return false;
    void* VC = UTSplit_ViewportClient();
    UTSplit_Log(L"settings: two %s, three %s, join %s %d ms, hint %d, max %d, P1 next launch %s; ActiveSplitscreenType %d",
                kTwo[gLive.TwoSide], kThree[gLive.WideBottom], Input_KeyLabel(gLive.JoinKey), gLive.HoldMs, gLive.Hint, gLive.Max,
                kP1[gFile.P1Pad], VC ? *((uint8_t*)VC + OFF_UGVC_ActiveSplitscreenType) : -1);
    return true;
}
