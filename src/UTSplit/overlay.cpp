// UTSplit overlay — per-player menu renderer + pause page (M1 T3); profile picker, keyboard, Profile page (M1 T4).
//
// Drawing: hook AUTHUD::PostRender (UT's override; it calls AHUD::PostRender -> DrawHUD). After the
// original returns, AHUD::Canvas is still the player's own canvas (UGameViewportClient::Draw sets it
// around PostRender and pushes a translation to the player's view rect), so (0,0)..(ClipX,ClipY) is
// that player's cell. We draw with the exported AHUD::DrawRect / DrawText / DrawLine / GetTextSize and
// UT's own HUD fonts (AUTHUD::GetFontFromSizeIndex).
//
// Offsets/exports (see docs/DESIGN.md §1.5):
//   AHUD::Canvas          via ?__PPO__Canvas@AHUD@@SAIXZ (property-offset export, read at startup)
//   AHUD -> PC            via ?GetOwningPlayerController@AHUD@@IEBAPEAVAPlayerController@@XZ (no raw offset)
//   UCanvas::ClipX/ClipY  +0x30 / +0x34 (Canvas.h: UObject 0x28, OrgX, OrgY, ClipX, ClipY; logged at runtime)
//   UPlayer::PlayerController +0x30 (S1)

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <wchar.h>
#include <stdint.h>
#include <math.h>
#include <stdlib.h>

#include "funchook.h"
#include "overlay.h"
#include "net.h"
#include "players.h"
#include "profiles.h"
#include "settings.h"
#include "matchopts.h"

namespace
{
struct FString { wchar_t* Data; int32_t Num; int32_t Max; };
struct FLinearColor { float R, G, B, A; };

static const size_t OFF_UPlayer_PlayerController = 0x30;
static const size_t OFF_UCanvas_ClipX = 0x30;
static const size_t OFF_UCanvas_ClipY = 0x34;
// Team lookup. AUTBasePlayerController::GetTeamNum is an IUTTeamInterface override (its `this` is the interface
// subobject, not the PC), so it cannot be called with a PC. Offsets read from the shipped
// AUTPlayerController::ServerSwitchTeam_Implementation (0x180405690): UTPlayerState = PC+0x6c0,
// AUTPlayerState::Team = +0x440, AUTTeamInfo::TeamIndex (uint8) = +0x390.
static const size_t OFF_UTPC_UTPlayerState = 0x6c0;
static const size_t OFF_UTPS_Team = 0x440;
static const size_t OFF_UTTeam_TeamIndex = 0x390;

typedef void  (*HUDVoid_t)(void* HUD);
typedef void* (*HUDGetPC_t)(const void* HUD);
typedef void* (*PCGetLP_t)(const void* PC);
typedef int   (*LPGetControllerId_t)(const void* LP);
typedef uint32_t (*PPO_t)();
typedef void* (*GetFont_t)(const void* HUD, int SizeIndex);
typedef void  (*DrawRect_t)(void* HUD, FLinearColor Color, float X, float Y, float W, float H);
typedef void  (*VCGetViewportSize_t)(const void* VC, float* OutSize2);   // UGameViewportClient::GetViewportSize(FVector2D&)
typedef void  (*DrawText_t)(void* HUD, const FString* Text, FLinearColor Color, float X, float Y, void* Font, float Scale, bool bScalePosition);
typedef void  (*DrawLine_t)(void* HUD, float X0, float Y0, float X1, float Y1, FLinearColor Color, float Thickness);
typedef void  (*GetTextSize_t)(const void* HUD, const FString* Text, float* W, float* H, void* Font, float Scale);
typedef void* (*GIFindLP_t)(void* GI, int ControllerId);
typedef void* (*GIFirstLP_t)(void* GI);
typedef void  (*PCVoid_t)(void* PC);
typedef void  (*LPVoid_t)(void* LP);

FOverlayHost  H;
int GetTeamNum(const void* PC)
{
    void* PS = PC ? *(void**)((const uint8_t*)PC + OFF_UTPC_UTPlayerState) : nullptr;
    void* Team = PS ? *(void**)((uint8_t*)PS + OFF_UTPS_Team) : nullptr;
    return Team ? *(uint8_t*)((uint8_t*)Team + OFF_UTTeam_TeamIndex) : 255;
}
HUDVoid_t     pOrigPostRender;
HUDGetPC_t    pHUDGetPC;
PCGetLP_t     pPCGetLP;
LPGetControllerId_t pGetControllerId;
GetFont_t     pGetFont;
DrawRect_t    pDrawRect;
VCGetViewportSize_t pVCGetViewportSize;   // 0.0.0.21 view borders: the window size (the debug canvas keeps the last view's clip)
DrawText_t    pDrawText;
DrawLine_t    pDrawLine;
GetTextSize_t pGetTextSize;
GIFindLP_t    pFindLP;
GIFirstLP_t   pFirstLP;
PCVoid_t      pSwitchTeam;        // AUTPlayerController::ServerSwitchTeam_Implementation (standalone = authority)
PCVoid_t      pSuicide;           // AUTPlayerController::ServerSuicide_Implementation
LPVoid_t      pReturnToMainMenu;  // UUTLocalPlayer::ReturnToMainMenu
size_t        gOffCanvas = 0;
// 0.0.0.12 main-menu draw path: UUTGameViewportClient::PostRender(UCanvas*) runs once per frame with the whole-viewport
// canvas (UGameViewportClient::Draw: PostRender(DebugCanvasObject)), menu or match, HUD or not. AHUD::DrawRect / DrawText /
// DrawLine / GetTextSize only read this->Canvas (+0x3d0, Ghidra/capstone 2026-12-02, work/rea-m5.md), so the main menu
// draws through a zeroed stand-in "HUD" block whose Canvas slot is that canvas.
typedef void  (*VPPostRender_t)(void* VC, void* Canvas);
typedef void* (*StaticClass_t)();
typedef void* (*GetCDO_t)(void* Class, bool bCreate);
VPPostRender_t pOrigVPPostRender;
StaticClass_t  pClsUTHUD;
GetCDO_t       pGetCDO;
void*          gHudFontObj = nullptr;     // set only while drawing through the stand-in
void*          gHudCDO = nullptr;
alignas(16) uint8_t gFakeHUD[0x1000];
bool           gVPReady = false;
int            gAutoMenu = 0;             // -utsplit_menu=1: open the main-menu page once (test driver)
unsigned       gMenuFrames = 0;
unsigned       gFrame = 0, gHudDrewFrame = ~0u;   // AUTHUD drew slot 1 this frame: the viewport path stays out
bool          gReady = false;
bool          gLoggedCanvas[5];

void Log(const wchar_t* Fmt, ...)
{
    if (!H.Log) return;
    wchar_t Buf[1024];
    va_list A; va_start(A, Fmt);
    _vsnwprintf_s(Buf, _countof(Buf), _TRUNCATE, Fmt, A);
    va_end(A);
    H.Log(L"%s", Buf);
}

template <typename T>
bool Resolve(T& Out, HMODULE Mod, const char* Name)
{
    Out = Mod ? (T)GetProcAddress(Mod, Name) : nullptr;
    if (!Out) Log(L"overlay: MISSING export %S", Name);
    return Out != nullptr;
}

FString Str(const wchar_t* S) { int N = (int)wcslen(S) + 1; return FString{ (wchar_t*)S, N, N }; }

// ---------------------------------------------------------------------------
// Menu model
// ---------------------------------------------------------------------------
enum ERowKind { RK_Action, RK_Choice, RK_Slider, RK_Submenu, RK_Disabled, RK_Text };
enum EAction { A_None, A_Resume, A_SwitchTeam, A_Suicide, A_LeaveAsk, A_LeaveYes, A_EndAsk, A_EndYes, A_Cancel,
               A_TestPage, A_TestChoice, A_TestSlider,
               // M1 T4 profiles
               A_PickGuest, A_PickProfile, A_PickNew, A_ProfPage, A_ProfSwitch, A_ProfSaveAs, A_ProfDelList,
               A_ProfDelAsk, A_ProfDelYes, A_ProfField,
               // M2 external pages (rows of a provider's page; rows that open one, Arg = page id)
               A_Ext, A_ExtOpen,
               A_Quick,     // 0.0.0.10: P1 quick match (matchopts.cpp)
               A_MainStart, A_MainClose, A_ProfNew, A_ProfList,     // 0.0.0.12: main-menu Splitscreen page, Profiles page
               A_PickUT,     // 0.0.0.19: Player 1 picks "UT's own"
               A_ProfRename };   // 0.0.0.21: "Rename..." (named profile)
enum EPage { P_Pause, P_LeaveConfirm, P_EndConfirm, P_Test, P_Picker, P_Keyboard, P_Profile, P_DelList, P_DelConfirm,
             P_Main, P_Profiles };   // 0.0.0.12
enum EKbPurpose { KB_NewJoin, KB_NewSwitch, KB_SaveAs, KB_Ext, KB_NewProfile, KB_Rename };

enum { MAX_ROWS = 72 };

struct FRow
{
    ERowKind Kind;
    const wchar_t* Label;
    const wchar_t* Help;      // one-line help (selected row)
    const wchar_t* Reason;    // RK_Disabled: shown greyed beside the label
    int Action;
    int Arg;                  // e.g. profile index
    // Choice
    const wchar_t* const* Choices; int NumChoices; int* ChoiceVal;
    // Slider
    float* SliderVal; float Min, Max, Step; const wchar_t* Fmt;
    int Flags;                // A_Ext: 1 = choice row whose A runs Accept (UTS_EXT_CHOICEMENU), 2 = Reason is a value column
};

struct FPage
{
    wchar_t Title[64];
    FRow Rows[MAX_ROWS];
    int NumRows;
    wchar_t Buf[MAX_ROWS][48];   // labels built for this page
    wchar_t Text[3][96];
    wchar_t Foot[96];            // 0.0.0.12: extra footer line ("" = none)
    int NumBuf;
    const wchar_t* Use(const wchar_t* Fmt, ...)
    {
        if (NumBuf >= MAX_ROWS) return L"";
        wchar_t* B = Buf[NumBuf++];
        va_list A; va_start(A, Fmt);
        _vsnwprintf_s(B, 48, _TRUNCATE, Fmt, A);
        va_end(A);
        return B;
    }
};

struct FSlotUI
{
    bool Open;
    int Stack[8];        // EPage
    int Sel[8];          // selected row per level
    int Depth;           // number of pages on the stack (0 = closed)
    int HeldDir;         // 0 none, 1 up, 2 down, 3 left, 4 right
    ULONGLONG NextRepeat;
    bool StartDown;      // Start press we consumed (swallow its release too)
    int AxisYDir, AxisXDir;   // stick direction currently 'held' (0 none, 1..4 as HeldDir)
    int TestChoice;
    float TestSlider;
    wchar_t Hint[128];
    // M1 T4
    bool Reserved;       // join picker: the slot is reserved, no player yet (drawn in P1's view)
    wchar_t KbText[UTS_NAME_MAX + 1];
    int KbRow, KbCol;
    bool KbShift;        // one-shot shift (L3 / SHIFT key)
    int KbPurpose;
    wchar_t DelKey[UTS_NAME_MAX + 1];
    // M2 external pages
    wchar_t KbTitle[64];  // KB_Ext keyboard title
    int KbOwner;          // KB_Ext: the page that opened the keyboard
};
FSlotUI gUI[5];

// M2 external page providers (matchopts.cpp, settings.cpp, controls.cpp)
FUTSExtProvider gProv[8];
int gNumProv = 0;
FUTSExtPage gExtPage[5];             // last built external page per slot (FRow strings point into it)
const wchar_t* gExtVal[5][UTS_EXT_MAX_ROWS];
int gExtZero = 0;
const FUTSExtProvider* FindProv(int Page)
{
    if (Page < UTS_PAGE_EXT) return nullptr;
    for (int i = 0; i < gNumProv; ++i) if (Page >= gProv[i].FirstPage && Page <= gProv[i].LastPage) return &gProv[i];
    return nullptr;
}
void NotifyLeft(int Slot, int Page)
{
    const FUTSExtProvider* Pv = FindProv(Page);
    if (Pv && Pv->Left) Pv->Left(Slot, Page);
}

const wchar_t* const kTestChoices[] = { L"Off", L"Low", L"Medium", L"High" };
const wchar_t* const kOffOn[] = { L"Off", L"On" };

void* FindLPForSlot(int Slot)
{
    void* GI = H.GetGameInstance ? H.GetGameInstance() : nullptr;
    if (!GI || !pFindLP) return nullptr;
    for (int Id = 0; Id < 8; ++Id)
    {
        void* LP = pFindLP(GI, Id);
        if (LP && gUTSplitSlotForLocalPlayer(LP) == Slot) return LP;
    }
    return nullptr;
}

int NumLocalPlayers()
{
    void* GI = H.GetGameInstance ? H.GetGameInstance() : nullptr;
    int N = 0;
    for (int Id = 0; GI && pFindLP && Id < 8; ++Id) if (pFindLP(GI, Id)) ++N;
    return N;
}

void* PCForSlot(int Slot)
{
    void* LP = FindLPForSlot(Slot);
    return LP ? *(void**)((uint8_t*)LP + OFF_UPlayer_PlayerController) : nullptr;
}

FRow MakeRow(ERowKind K, const wchar_t* Label, int Action, const wchar_t* Help, const wchar_t* Reason = nullptr, int Arg = 0)
{
    FRow R = {};
    R.Kind = K; R.Label = Label; R.Action = Action; R.Help = Help; R.Reason = Reason; R.Arg = Arg;
    return R;
}

int TopPage(int Slot) { const FSlotUI& U = gUI[Slot]; return U.Depth > 0 ? U.Stack[U.Depth - 1] : -1; }
bool InPage(int Slot, int Page) { const FSlotUI& U = gUI[Slot]; for (int i = 0; i < U.Depth; ++i) if (U.Stack[i] == Page) return true; return false; }

void BuildPage(int Slot, int PageId, FPage& P)
{
    P.NumRows = 0;
    P.NumBuf = 0;
    P.Foot[0] = 0;
    auto Add = [&](const FRow& R) { if (P.NumRows < MAX_ROWS) P.Rows[P.NumRows++] = R; };
    FSlotUI& UI = gUI[Slot];
    switch (PageId)
    {
    case P_Pause:
    {
        _snwprintf_s(P.Title, _countof(P.Title), _TRUNCATE, L"Player %d", Slot);
        void* PC = PCForSlot(Slot);
        bool Team = PC && GetTeamNum(PC) != 255;
        // 0.0.0.10: with a keyboard+mouse P1 (no pad menu) the lowest joined pad player gets the host pages, labelled "(host)".
        const bool Host = Slot == Players_HostSlot();
        const bool SubHost = Host && Slot != 1;
        if (Host && FindProv(UTS_PAGE_MATCH))   // 0.0.0.11: host's first row; the menu opens on the row after it
        {
            const wchar_t* QR = MatchOpts_QuickReason(1);   // asked for P1 on the host's behalf (as Match options below)
            Add(MakeRow(QR ? RK_Disabled : RK_Action, L"Quick match (random map)", A_Quick,
                        L"A random map of this game type, same options; restarts now.", QR));
        }
        if (Team)
        {
            Add(MakeRow(pSwitchTeam ? RK_Action : RK_Disabled, L"Switch team", A_SwitchTeam,
                        L"Move to the other team.", L"not available"));
        }
        Add(MakeRow(RK_Action, L"Resume", A_Resume, L"Back to the game."));
        // 0.0.0.17: the greyed "Game menu ... Player 1 uses Esc" row is gone (Austin found it confusing; UT's own menu is Esc)
        // 0.0.0.19: "Player Settings" (was "Controls"); Player 1 has a profile like everyone else (Guest / named / UT's own).
        // Only "UT's own" keeps the aim-only page (pad) or none (keyboard + mouse: UT's Esc menu).
        const bool P1UT = Slot == 1 && Profiles_SlotUTOwn(1);
        if (!FindProv(UTS_PAGE_CONTROLS))
            Add(MakeRow(RK_Disabled, L"Player Settings", A_None, nullptr, L"coming soon"));
        else if (P1UT && !Players_P1PadMode())
            Add(MakeRow(RK_Disabled, L"Player Settings", A_None, nullptr, L"UT's own (Esc menu)"));
        else if (P1UT)
            Add(MakeRow(RK_Submenu, L"Player Settings", A_ExtOpen, L"Right-stick aim: look speeds, curve, boost, zoom, aim assist.", nullptr,
                        UTS_PAGE_CONTROLS));
        else
            Add(MakeRow(RK_Submenu, L"Player Settings", A_ExtOpen, L"Look, deadzone, crouch, field of view and button bindings.", nullptr,
                        UTS_PAGE_CONTROLS));
        Add(MakeRow(RK_Submenu, P1UT ? P.Use(L"Profile: UT's own") : P.Use(L"Profile: %s", Profiles_SlotName(Slot)), A_ProfPage,
                    L"Switch, save or delete profiles; look and weapon settings."));
        if (Host)
        {
            if (FindProv(UTS_PAGE_SETTINGS))
                Add(MakeRow(RK_Submenu, SubHost ? L"Splitscreen settings (host)" : L"Splitscreen settings", A_ExtOpen,
                            L"Layout, joining, guest defaults.", nullptr, UTS_PAGE_SETTINGS));
            else
                Add(MakeRow(RK_Disabled, L"Splitscreen settings", A_None, nullptr, L"coming soon"));
        }
        {
            const FUTSExtProvider* MP = FindProv(UTS_PAGE_MATCH);
            // the match page itself is slot-agnostic; its entry check asks "is this P1" -> ask it for P1 on the host's behalf
            // 0.0.0.17: host-only rows (Quick match, Match options, Splitscreen settings) are hidden, not greyed, for the others
            const wchar_t* Why = !MP ? L"coming soon" : (MP->EntryReason ? MP->EntryReason(1) : nullptr);
            if (Host)
                Add(MakeRow(Why ? RK_Disabled : RK_Submenu, SubHost ? L"Match options (host)" : L"Match options", A_ExtOpen,
                            L"Map, game type, bots, mutators; saved match settings.", Why, UTS_PAGE_MATCH));
        }
        if (Team) Add(MakeRow(RK_Disabled, L"Spectate", A_None, nullptr, L"coming soon"));
        Add(MakeRow(pSuicide ? RK_Action : RK_Disabled, L"Suicide", A_Suicide, L"Respawn now (counts as a suicide).",
                    L"not available"));
        if (Slot == 1)
            Add(MakeRow(pReturnToMainMenu ? RK_Submenu : RK_Disabled, L"End game", A_EndAsk,
                        L"Everyone leaves; back to the main menu.", L"not available"));
        else
            Add(MakeRow(RK_Submenu, L"Leave game", A_LeaveAsk, L"Only you leave; the others keep playing."));
        break;
    }
    case P_LeaveConfirm:
        _snwprintf_s(P.Title, _countof(P.Title), _TRUNCATE, L"Player %d: leave the game?", Slot);
        Add(MakeRow(RK_Text, L"The others keep playing.", A_None, nullptr));
        Add(MakeRow(RK_Action, L"Cancel", A_Cancel, nullptr));
        Add(MakeRow(RK_Action, L"Leave game", A_LeaveYes, L"Your view closes; join again with your pad."));
        break;
    case P_EndConfirm:
        _snwprintf_s(P.Title, _countof(P.Title), _TRUNCATE, L"End the game?");
        Add(MakeRow(RK_Text, L"Everyone leaves; back to the main menu.", A_None, nullptr));
        Add(MakeRow(RK_Action, L"Cancel", A_Cancel, nullptr));
        Add(MakeRow(RK_Action, L"End game for everyone", A_EndYes, nullptr));
        break;
    case P_Test:
    {
        _snwprintf_s(P.Title, _countof(P.Title), _TRUNCATE, L"Player %d - Overlay test", Slot);
        FRow C = MakeRow(RK_Choice, L"Test choice", A_TestChoice, L"Left/right cycles the values.");
        C.Choices = kTestChoices; C.NumChoices = 4; C.ChoiceVal = &gUI[Slot].TestChoice;
        Add(C);
        FRow S = MakeRow(RK_Slider, L"Test slider", A_TestSlider, L"Left/right steps 0.05.");
        S.SliderVal = &gUI[Slot].TestSlider; S.Min = 0.5f; S.Max = 1.5f; S.Step = 0.05f; S.Fmt = L"%.2fx";
        Add(S);
        Add(MakeRow(RK_Text, L"Text rows are not selectable.", A_None, nullptr));
        Add(MakeRow(RK_Disabled, L"Disabled row", A_None, nullptr, L"with a reason"));
        Add(MakeRow(RK_Action, L"Back", A_Cancel, nullptr));
        break;
    }
    case P_Picker:
    {
        // reference §2.5: Guest; each saved profile (own "(you)", in use "(player N)" greyed); New profile...
        bool Join = UI.Reserved;
        _snwprintf_s(P.Title, _countof(P.Title), _TRUNCATE, Join ? L"Player %d - who's playing?" : L"Player %d - switch profile", Slot);
        const bool P1UT = Profiles_SlotUTOwn(Slot);
        bool Guest = !Join && Profiles_SlotIndex(Slot) < 0 && !P1UT;
        Add(MakeRow(RK_Action, Guest ? L"Guest (you)" : L"Guest", A_PickGuest,
                    Slot == 1 ? L"Play as \"Player 1\"; your settings are kept." : L"Play as \"Player N\"; changes last until you leave."));
        for (int i = 0; i < Profiles_Count() && P.NumRows < MAX_ROWS - 1; ++i)
        {
            int User = Profiles_SlotUsing(i);
            const wchar_t* Nm = Profiles_At(i)->Name;
            if (User == Slot && !Join) Add(MakeRow(RK_Action, P.Use(L"%s (you)", Nm), A_PickProfile, L"Your profile.", nullptr, i));
            else if (User && User != Slot) Add(MakeRow(RK_Disabled, Nm, A_None, nullptr, P.Use(L"(player %d)", User), i));
            else Add(MakeRow(RK_Action, Nm, A_PickProfile, L"Its settings are saved when you change them.", nullptr, i));
        }
        if (Slot == 1 && !Join)   // 0.0.0.19: Player 1 only: UT's own login name, UT profile and binds (before 0.0.0.19 the only way)
        {
            const wchar_t* UTN = UTSplit_P1UTName();
            Add(MakeRow(RK_Action, P.Use(UTN[0] ? L"UT's own (%s)%s" : L"UT's own%s%s", UTN[0] ? UTN : L"", P1UT ? L" (you)" : L""), A_PickUT,
                        L"UT's name, profile and binds (Esc menu); aim rows only."));
        }
        Add(MakeRow(RK_Submenu, L"New profile...", A_PickNew, L"Type a name; it starts from the Guest defaults."));
        break;
    }
    case P_Keyboard:
        if (UI.KbPurpose == KB_Ext) wcscpy_s(P.Title, UI.KbTitle);
        else _snwprintf_s(P.Title, _countof(P.Title), _TRUNCATE, UI.KbPurpose == KB_SaveAs ? L"Save as new profile: name"
                          : UI.KbPurpose == KB_Rename ? L"Rename profile" : L"New profile: your name");
        break;   // drawn and driven by the keyboard code
    case P_Profile:
    {
        _snwprintf_s(P.Title, _countof(P.Title), _TRUNCATE, L"Player %d - Profile", Slot);
        FUTSProfile* D = Profiles_SlotData(Slot);
        bool Named = Profiles_SlotIndex(Slot) >= 0;
        const bool P1UT = Profiles_SlotUTOwn(Slot);
        if (P1UT) wcscpy_s(P.Text[0], L"Playing as UT's own profile: name and binds are UT's.");
        else if (Named) _snwprintf_s(P.Text[0], _countof(P.Text[0]), _TRUNCATE, L"Playing as %s: changes are saved.", Profiles_SlotName(Slot));
        else if (Slot == 1) wcscpy_s(P.Text[0], L"Playing as Guest (Player 1): your settings are kept.");
        else wcscpy_s(P.Text[0], L"Playing as Guest: changes last until you leave.");
        Add(MakeRow(RK_Text, P.Text[0], A_None, nullptr));
        Add(MakeRow(RK_Submenu, L"Switch profile", A_ProfSwitch, L"Play as another profile or as a Guest."));
        if (Named) Add(MakeRow(RK_Submenu, L"Rename...", A_ProfRename, L"A new name for this profile (and you in game)."));   // 0.0.0.21
        Add(MakeRow(RK_Submenu, Named ? L"Save as new profile..." : L"Keep my settings as a profile...", A_ProfSaveAs,
                    Named ? L"A copy under a new name; you go on with the copy." : L"Name it; your settings are saved from now on."));
        Add(MakeRow(Profiles_Count() ? RK_Submenu : RK_Disabled, L"Delete a profile...", A_ProfDelList, nullptr, L"no saved profiles"));
        FRow R = MakeRow(RK_Choice, L"Invert look", A_ProfField, L"Right stick up looks down.");
        R.Choices = kOffOn; R.NumChoices = 2; R.ChoiceVal = &D->InvertLook;
        Add(R);
        R = MakeRow(RK_Slider, L"Field of view", A_ProfField, L"Degrees (UT allows 80 to 120).");
        R.SliderVal = &D->Fov; R.Min = 80.f; R.Max = 120.f; R.Step = 5.f; R.Fmt = L"%.0f";
        if (!P1UT) Add(R);   // UT's own: UT's field of view (Esc menu)
        R = MakeRow(RK_Slider, L"Look speed horizontal", A_ProfField, L"Degrees per second at full right stick (more in Player Settings).");
        R.SliderVal = &D->YawSpeed; R.Min = 60.f; R.Max = 900.f; R.Step = 20.f; R.Fmt = L"%.0f";
        Add(R);
        R = MakeRow(RK_Slider, L"Look speed vertical", A_ProfField, L"Degrees per second at full right stick.");
        R.SliderVal = &D->PitchSpeed; R.Min = 40.f; R.Max = 600.f; R.Step = 20.f; R.Fmt = L"%.0f";
        Add(R);
        R = MakeRow(RK_Choice, L"Auto weapon switch", A_ProfField, L"Switch to a better weapon when you pick it up.");
        R.Choices = kOffOn; R.NumChoices = 2; R.ChoiceVal = &D->AutoSwitch;
        if (!P1UT) Add(R);
        // 0.0.0.21: weapon hand, HUD size / opacity, crosshair (+ size, colour), character. UT's own (P1): UT's Esc menu.
        if (!P1UT)
        {
            const FUTSHudRow* HR = nullptr;
            int NH = Profiles_HudRows(&HR);
            for (int h = 0; h < NH; ++h)
            {
                if (Profiles_HudRowNeedsCrosshair(HR[h]) && D->Crosshair <= 0)
                {
                    Add(MakeRow(RK_Disabled, HR[h].Label, A_None, nullptr, L"pick a crosshair first"));
                    continue;
                }
                R = MakeRow(RK_Choice, HR[h].Label, A_ProfField, HR[h].Help);
                R.Choices = HR[h].Choices; R.NumChoices = HR[h].NumChoices; R.ChoiceVal = Profiles_HudField(D, HR[h]);
                Add(R);
            }
        }
        break;
    }
    case P_DelList:
    {
        _snwprintf_s(P.Title, _countof(P.Title), _TRUNCATE, L"Player %d - delete a profile", Slot);
        for (int i = 0; i < Profiles_Count() && P.NumRows < MAX_ROWS - 1; ++i)
        {
            int User = Profiles_SlotUsing(i);
            const wchar_t* Nm = Profiles_At(i)->Name;
            if (User == Slot) Add(MakeRow(RK_Submenu, P.Use(L"%s (you)", Nm), A_ProfDelAsk, nullptr, nullptr, i));
            else if (User) Add(MakeRow(RK_Disabled, Nm, A_None, nullptr, P.Use(L"(player %d)", User), i));
            else Add(MakeRow(RK_Submenu, Nm, A_ProfDelAsk, nullptr, nullptr, i));
        }
        Add(MakeRow(RK_Action, L"Back", A_Cancel, nullptr));
        break;
    }
    case P_DelConfirm:
    {
        _snwprintf_s(P.Title, _countof(P.Title), _TRUNCATE, L"Delete %s?", UI.DelKey);
        int i = -1;
        for (int k = 0; k < Profiles_Count(); ++k) if (!_wcsicmp(Profiles_At(k)->Key, UI.DelKey)) i = k;
        if (i >= 0) _snwprintf_s(P.Title, _countof(P.Title), _TRUNCATE, L"Delete %s?", Profiles_At(i)->Name);
        Add(MakeRow(RK_Text, L"Its saved settings are gone for good.", A_None, nullptr));
        if (i >= 0 && Profiles_SlotUsing(i) == Slot) Add(MakeRow(RK_Text, L"You go on as a Guest.", A_None, nullptr));
        Add(MakeRow(RK_Action, L"Cancel", A_Cancel, nullptr));
        Add(MakeRow(i >= 0 ? RK_Action : RK_Disabled, L"Delete", A_ProfDelYes, nullptr, L"already gone", i));
        break;
    }
    case P_Main:
    {
        // 0.0.0.12: player 1's page at UT's main menu (reference §3.4 "Start at the main menu", §4, §5)
        wcscpy_s(P.Title, L"Splitscreen");
        const bool MP = FindProv(UTS_PAGE_MATCH) != nullptr;
        const wchar_t* QR = MP ? MatchOpts_QuickReason(1) : L"not available";
        Add(MakeRow(QR ? RK_Disabled : RK_Action, L"Quick match (random map)", A_Quick,
                    L"A random small map with your match options; starts now.", QR));
        FRow R = MakeRow(QR ? RK_Disabled : RK_Action, L"Start match", A_MainStart, L"Starts now with your match options.", QR);
        if (!QR) { MatchOpts_PendingText(P.Text[0], _countof(P.Text[0])); R.Reason = P.Text[0]; R.Flags = 2; }
        Add(R);
        const wchar_t* Why = MP ? nullptr : L"not available";
        Add(MakeRow(Why ? RK_Disabled : RK_Submenu, L"Match options", A_ExtOpen,
                    L"Map, game type, bots, mutators; they apply to the next match.", Why, UTS_PAGE_MATCH));
        Add(MakeRow(FindProv(UTS_PAGE_SETTINGS) ? RK_Submenu : RK_Disabled, L"Splitscreen settings", A_ExtOpen,
                    L"Layout, joining, guest defaults.", L"not available", UTS_PAGE_SETTINGS));
        const bool P1UT = Profiles_SlotUTOwn(1);
        if (FindProv(UTS_PAGE_CONTROLS) && (!P1UT || Players_P1PadMode()))
            Add(MakeRow(RK_Submenu, L"Player 1 settings", A_ExtOpen, P1UT ? L"Right-stick aim: look speeds, curve, boost, zoom, aim assist."
                                                                         : L"Look, deadzone, crouch, field of view and button bindings.",
                        nullptr, UTS_PAGE_CONTROLS));
        else
            Add(MakeRow(RK_Disabled, L"Player 1 settings", A_None, nullptr, L"UT's own (keyboard + mouse)"));
        // 0.0.0.19: Player 1's profile (Guest by default, a named one, or UT's own)
        Add(MakeRow(RK_Submenu, P1UT ? P.Use(L"Player 1 profile: UT's own") : P.Use(L"Player 1 profile: %s", Profiles_SlotName(1)), A_ProfPage,
                    L"Guest, one of your profiles, or UT's own."));
        Add(MakeRow(RK_Submenu, L"Profiles", A_ProfList, L"Set up names before your friends join."));
        Add(MakeRow(RK_Action, L"Close", A_MainClose, L"Back to UT's menu."));
        // 0.0.0.17: which pad is player 1's (the first pad to press Start or A)
        if (Players_P1PadMode())
        {
            int S1 = Players_P1PadSlot();
            if (S1 >= 0) _snwprintf_s(P.Foot, _countof(P.Foot), _TRUNCATE, L"Player 1: controller %d", S1 + 1);
            else wcscpy_s(P.Foot, L"Player 1: press Start on your pad");
        }
        break;
    }
    case P_Profiles:
    {
        wcscpy_s(P.Title, L"Profiles");
        Add(MakeRow(RK_Text, L"Players pick one when they join (hold A).", A_None, nullptr));
        for (int i = 0; i < Profiles_Count() && P.NumRows < MAX_ROWS - 4; ++i)
            Add(MakeRow(RK_Text, P.Use(L"  %s", Profiles_At(i)->Name), A_None, nullptr));
        if (!Profiles_Count()) Add(MakeRow(RK_Text, L"  (no saved profiles yet)", A_None, nullptr));
        Add(MakeRow(Profiles_Count() < UTS_MAX_PROFILES ? RK_Submenu : RK_Disabled, L"New profile...", A_ProfNew,
                    L"Type a name; it starts from the Guest defaults.", L"delete one first"));
        Add(MakeRow(Profiles_Count() ? RK_Submenu : RK_Disabled, L"Delete a profile...", A_ProfDelList, nullptr, L"no saved profiles"));
        Add(MakeRow(RK_Action, L"Back", A_Cancel, nullptr));
        break;
    }
    default:
        if (const FUTSExtProvider* Pv = FindProv(PageId))
        {
            FUTSExtPage& E = gExtPage[Slot];
            E.Title[0] = 0; E.NumRows = 0; E.Foot[0] = 0;
            Pv->Build(Slot, PageId, E);
            wcscpy_s(P.Title, E.Title);
            wcscpy_s(P.Foot, E.Foot);
            for (int i = 0; i < E.NumRows && i < UTS_EXT_MAX_ROWS; ++i)
            {
                FUTSExtRow& X = E.Rows[i];
                bool Slider = X.Kind == UTS_EXT_SLIDER && X.SliderVal;
                ERowKind K = X.Kind == UTS_EXT_ACTION ? RK_Action : X.Kind == UTS_EXT_SUBMENU ? RK_Submenu
                           : X.Kind == UTS_EXT_DISABLED ? RK_Disabled : X.Kind == UTS_EXT_TEXT ? RK_Text
                           : Slider ? RK_Slider : X.Kind == UTS_EXT_SLIDER ? RK_Text : RK_Choice;
                FRow R = MakeRow(K, X.Label, A_Ext, X.Help[0] ? X.Help : nullptr, X.Reason[0] ? X.Reason : nullptr, X.Id);
                if (K == RK_Choice && X.ChoiceVal && X.Choices && X.NumChoices > 0)
                {
                    if (*X.ChoiceVal < 0 || *X.ChoiceVal >= X.NumChoices) *X.ChoiceVal = 0;
                    R.Choices = X.Choices; R.NumChoices = X.NumChoices; R.ChoiceVal = X.ChoiceVal;
                    R.Flags = X.Kind == UTS_EXT_CHOICEMENU ? 1 : 0;
                }
                else if (K == RK_Choice)
                {
                    gExtVal[Slot][i] = X.Value;
                    R.Choices = &gExtVal[Slot][i]; R.NumChoices = 1; R.ChoiceVal = &gExtZero;
                    R.Flags = X.Kind == UTS_EXT_CHOICEMENU ? 1 : 0;
                }
                else if (K == RK_Slider)
                {
                    R.SliderVal = X.SliderVal; R.Min = X.Min; R.Max = X.Max; R.Step = X.Step; R.Fmt = X.Fmt ? X.Fmt : L"%.2f";
                }
                else if (K == RK_Action && X.Value[0]) { R.Reason = X.Value; R.Flags = 2; }
                Add(R);
            }
        }
        break;
    }
}

bool Selectable(const FRow& R) { return R.Kind != RK_Text && R.Kind != RK_Disabled; }

void FixSel(int Slot, const FPage& P, int Dir)
{
    FSlotUI& U = gUI[Slot];
    int& S = U.Sel[U.Depth - 1];
    if (P.NumRows == 0) { S = 0; return; }
    if (S < 0) S = 0;
    if (S >= P.NumRows) S = P.NumRows - 1;
    for (int i = 0; i < P.NumRows && !Selectable(P.Rows[S]); ++i)
        S = (S + (Dir < 0 ? P.NumRows - 1 : 1)) % P.NumRows;
}

void PushPage(int Slot, int PageId, int SelRow = 0)
{
    FSlotUI& U = gUI[Slot];
    if (U.Depth >= 8) return;
    U.Stack[U.Depth] = PageId;
    U.Sel[U.Depth] = SelRow;
    ++U.Depth;
    U.Open = true;
    FPage P; BuildPage(Slot, PageId, P);
    FixSel(Slot, P, 1);
    Log(L"overlay: slot %d page %d (\"%s\") depth %d sel %d", Slot, PageId, P.Title, U.Depth, U.Sel[U.Depth - 1]);
}

void CloseMenu(int Slot, const wchar_t* Why)
{
    FSlotUI& U = gUI[Slot];
    if (!U.Open) { U.Reserved = false; return; }
    int Pages[8], N = U.Depth;
    for (int i = 0; i < N && i < 8; ++i) Pages[i] = U.Stack[i];
    U.Open = false; U.Depth = 0; U.HeldDir = 0; U.AxisYDir = U.AxisXDir = 0; U.Reserved = false;
    Log(L"overlay: slot %d menu closed (%s)", Slot, Why);
    for (int i = N - 1; i >= 0; --i) NotifyLeft(Slot, Pages[i]);
}

void CancelJoin(int Slot, const wchar_t* Why)
{
    CloseMenu(Slot, Why);
    UTSplit_Note(1, L"Join cancelled", 2.0f);
    Players_PickerCancel(Slot, Why);
}

void PopPage(int Slot)
{
    FSlotUI& U = gUI[Slot];
    if (U.Depth <= 1)
    {
        if (U.Reserved) CancelJoin(Slot, L"B at the picker");
        else CloseMenu(Slot, L"back at top level");
        return;
    }
    int Left = U.Stack[U.Depth - 1];
    --U.Depth;
    Log(L"overlay: slot %d back to page %d depth %d sel %d", Slot, U.Stack[U.Depth - 1], U.Depth, U.Sel[U.Depth - 1]);
    NotifyLeft(Slot, Left);
}

// Notes live in players.cpp (one store for join/leave notes and ours).
void SetNote(int Slot, const wchar_t* Text, float Seconds) { UTSplit_Note(Slot, Text ? Text : L"", Seconds); }
const wchar_t* NoteNow(int Slot) { const wchar_t* N = UTSplit_NoteText(Slot); return (N && N[0]) ? N : nullptr; }
const wchar_t* HintText(int Slot);

// ---------------------------------------------------------------------------
// On-screen keyboard (reference §2.5): 5 x 10 grid
//   1234567890 / qwertyuiop / asdfghjkl- / zxcvbnm_ + DEL (2 cols) / SHIFT (3), SPACE (4), DONE (3)
// ---------------------------------------------------------------------------
enum { KK_Char, KK_Del, KK_Shift, KK_Space, KK_Done };
const wchar_t* const kKbRows[4] = { L"1234567890", L"qwertyuiop", L"asdfghjkl-", L"zxcvbnm_" };

void KbKeyAt(int R, int C, int& Kind, wchar_t& Ch, int& C0, int& C1)
{
    Kind = KK_Char; Ch = 0; C0 = C1 = C;
    if (R < 3 || (R == 3 && C < 8)) { Ch = kKbRows[R][C]; return; }
    if (R == 3) { Kind = KK_Del; C0 = 8; C1 = 9; return; }
    if (C <= 2) { Kind = KK_Shift; C0 = 0; C1 = 2; }
    else if (C <= 6) { Kind = KK_Space; C0 = 3; C1 = 6; }
    else { Kind = KK_Done; C0 = 7; C1 = 9; }
}

void OpenKeyboard(int Slot, int Purpose, const wchar_t* Prefill = nullptr)
{
    FSlotUI& U = gUI[Slot];
    U.KbText[0] = 0; U.KbRow = 0; U.KbCol = 0; U.KbShift = false; U.KbPurpose = Purpose;
    if (Prefill) wcsncpy_s(U.KbText, Prefill, _TRUNCATE);
    PushPage(Slot, P_Keyboard);
}

void KbType(int Slot, wchar_t Ch)
{
    FSlotUI& U = gUI[Slot];
    size_t L = wcslen(U.KbText);
    if (L >= UTS_NAME_MAX)
    {
        wchar_t N[48]; _snwprintf_s(N, _countof(N), _TRUNCATE, L"At most %d characters", UTS_NAME_MAX);
        SetNote(Slot, N, 2.5f);
        return;
    }
    if (U.KbShift && Ch >= L'a' && Ch <= L'z') Ch = (wchar_t)(Ch - L'a' + L'A');
    U.KbShift = false;
    U.KbText[L] = Ch; U.KbText[L + 1] = 0;
    Log(L"overlay: slot %d keyboard \"%s\"", Slot, U.KbText);
}

void KbDelete(int Slot)
{
    FSlotUI& U = gUI[Slot];
    size_t L = wcslen(U.KbText);
    if (L) U.KbText[L - 1] = 0;
    Log(L"overlay: slot %d keyboard delete -> \"%s\"", Slot, U.KbText);
}

void KbShift(int Slot) { gUI[Slot].KbShift = !gUI[Slot].KbShift; Log(L"overlay: slot %d keyboard shift %d", Slot, gUI[Slot].KbShift ? 1 : 0); }

void ApplyNow(int Slot)
{
    void* LP = FindLPForSlot(Slot);
    if (LP) Profiles_Watch(Slot, LP, FindLPForSlot(1), true);
}

void KbDone(int Slot)
{
    FSlotUI& U = gUI[Slot];
    if (U.KbPurpose == KB_Ext)
    {
        const FUTSExtProvider* Pv = FindProv(U.KbOwner);
        Log(L"overlay: slot %d keyboard done \"%s\" (page %d)", Slot, U.KbText, U.KbOwner);
        if (!Pv || !Pv->KbDone || Pv->KbDone(Slot, U.KbOwner, U.KbText)) PopPage(Slot);
        return;
    }
    wchar_t Clean[UTS_NAME_MAX + 1], Msg[96];
    if (U.KbPurpose == KB_Rename)   // 0.0.0.21: rename the slot's own named profile
    {
        int Idx = Profiles_SlotIndex(Slot);
        wchar_t Old[UTS_NAME_MAX + 1] = L"";
        if (const FUTSProfile* Pr = Profiles_At(Idx)) wcscpy_s(Old, Pr->Name);
        int RR = Idx >= 0 ? Profiles_Rename(Slot, Idx, U.KbText, Clean) : 6;
        Log(L"overlay: slot %d rename \"%s\" -> \"%s\" (result %d)", Slot, Old, U.KbText, RR);
        if (RR == 1) { SetNote(Slot, L"Type a name (letters, digits, - _)", 3.f); return; }
        if (RR == 2) { _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"%s is reserved: pick another name", Clean); SetNote(Slot, Msg, 3.f); return; }
        if (RR == 5) { SetNote(Slot, L"Another player is using this profile", 3.f); return; }
        if (RR != 0) { SetNote(Slot, L"Could not rename the profile", 3.f); return; }
        _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"Renamed to %s", Clean);
        SetNote(Slot, Msg, 3.f);
        while (U.Depth > 1 && TopPage(Slot) != P_Profile) --U.Depth;
        return;
    }
    int R = Profiles_CheckName(U.KbText, Clean);
    if (U.KbPurpose == KB_NewProfile && R == 0)
    {
        // 0.0.0.12: main menu Profiles page: just create it (nobody plays as it yet)
        int Idx = Profiles_Create(Clean, Profiles_GuestDefaults());
        Log(L"overlay: slot %d Profiles page: new profile \"%s\" -> index %d", Slot, Clean, Idx);
        if (Idx < 0) { SetNote(Slot, L"Could not save the profile", 3.f); return; }
        _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"%s created", Profiles_At(Idx)->Name);
        SetNote(Slot, Msg, 3.f);
        PopPage(Slot);
        return;
    }
    Log(L"overlay: slot %d keyboard done \"%s\" -> \"%s\" (check %d)", Slot, U.KbText, Clean, R);
    if (R == 1) { SetNote(Slot, L"Type a name (letters, digits, - _)", 3.f); return; }
    if (R == 2) { _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"%s is reserved: pick another name", Clean); SetNote(Slot, Msg, 3.f); return; }
    if (R == 3) { _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"%s exists: pick it or another name", Clean); SetNote(Slot, Msg, 3.f); return; }
    if (R == 4) { _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"At most %d profiles: delete one first", UTS_MAX_PROFILES); SetNote(Slot, Msg, 3.f); return; }
    if (U.KbPurpose == KB_NewJoin)
    {
        int Idx = Profiles_Create(Clean, Profiles_GuestDefaults());
        if (Idx < 0) { SetNote(Slot, L"Could not save the profile", 3.f); return; }
        Players_PickerDone(Slot, Idx);
        U.Reserved = false;   // the join goes ahead: closing is not a cancel
        CloseMenu(Slot, L"new profile: joining");
        return;
    }
    // From the Profile page: a new profile from the Guest defaults (switch picker) or from my current settings.
    const FUTSProfile* From = U.KbPurpose == KB_NewSwitch ? Profiles_GuestDefaults() : Profiles_SlotData(Slot);
    FUTSProfile Copy = *From;
    int Idx = Profiles_Create(Clean, &Copy);
    if (Idx < 0) { SetNote(Slot, L"Could not save the profile", 3.f); return; }
    Profiles_AssignSlot(Slot, Idx, false);
    ApplyNow(Slot);
    _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"Playing as %s", Profiles_At(Idx)->Name);
    SetNote(Slot, Msg, 3.f);
    // back to the Profile page
    while (U.Depth > 1 && TopPage(Slot) != P_Profile) --U.Depth;
}

void KbMove(int Slot, int Dir)
{
    FSlotUI& U = gUI[Slot];
    int Kind, C0, C1; wchar_t Ch;
    KbKeyAt(U.KbRow, U.KbCol, Kind, Ch, C0, C1);
    if (Dir == 1) U.KbRow = (U.KbRow + 4) % 5;
    else if (Dir == 2) U.KbRow = (U.KbRow + 1) % 5;
    else if (Dir == 3) U.KbCol = (C0 + 9) % 10;
    else if (Dir == 4) U.KbCol = (C1 + 1) % 10;
}

void KbAccept(int Slot)
{
    FSlotUI& U = gUI[Slot];
    int Kind, C0, C1; wchar_t Ch;
    KbKeyAt(U.KbRow, U.KbCol, Kind, Ch, C0, C1);
    switch (Kind)
    {
    case KK_Char: KbType(Slot, Ch); break;
    case KK_Del: KbDelete(Slot); break;
    case KK_Shift: KbShift(Slot); break;
    case KK_Space: KbType(Slot, L' '); break;
    case KK_Done: KbDone(Slot); break;
    }
}

// ---------------------------------------------------------------------------
void PickProfile(int Slot, int Idx)   // Idx -1 = Guest
{
    FSlotUI& U = gUI[Slot];
    if (U.Reserved)
    {
        Players_PickerDone(Slot, Idx);
        U.Reserved = false;
        CloseMenu(Slot, L"picked: joining");
        return;
    }
    wchar_t Msg[96];
    const int Cur = Profiles_SlotUTOwn(Slot) ? (int)UTS_PROFILE_UT : Profiles_SlotIndex(Slot);   // 0.0.0.19: P1 may be on UT's own
    if (Idx == Cur)
    {
        _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"You are playing as %s", Idx == UTS_PROFILE_UT ? L"UT's own profile" : Idx >= 0 ? Profiles_SlotName(Slot) : L"Guest");
    }
    else
    {
        Profiles_AssignSlot(Slot, Idx, false);   // saves the old one first
        ApplyNow(Slot);
        void* LP = FindLPForSlot(Slot);
        (void)LP;
        _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"Playing as %s", Idx == UTS_PROFILE_UT ? L"UT's own profile" : Idx >= 0 ? Profiles_SlotName(Slot) : L"Guest");
    }
    SetNote(Slot, Msg, 3.f);
    PopPage(Slot);
}

void DoAction(int Slot, const FRow& R)
{
    FSlotUI& U = gUI[Slot];
    switch (R.Action)
    {
    case A_Resume: CloseMenu(Slot, L"Resume"); break;
    case A_Cancel: PopPage(Slot); break;
    case A_SwitchTeam:
    {
        void* PC = PCForSlot(Slot);
        Log(L"overlay: slot %d Switch team (PC=%p team %d)", Slot, PC, PC ? GetTeamNum(PC) : -1);
        if (PC) { pSwitchTeam(PC); SetNote(Slot, L"Switching team", 3.f); }
        CloseMenu(Slot, L"Switch team");
        break;
    }
    case A_Suicide:
    {
        void* PC = PCForSlot(Slot);
        Log(L"overlay: slot %d Suicide (PC=%p)", Slot, PC);
        if (PC) pSuicide(PC);
        CloseMenu(Slot, L"Suicide");
        break;
    }
    case A_LeaveAsk: PushPage(Slot, P_LeaveConfirm, 1); break;   // "Cancel" preselected
    case A_EndAsk: PushPage(Slot, P_EndConfirm, 1); break;
    case A_LeaveYes:
        CloseMenu(Slot, L"Leave game");
        UTSplit_RequestLeave(Slot);
        break;
    case A_EndYes:
    {
        CloseMenu(Slot, L"End game");
        void* LP = FindLPForSlot(1);
        Log(L"overlay: End game -> UUTLocalPlayer::ReturnToMainMenu(LP=%p)", LP);
        if (LP) pReturnToMainMenu(LP);
        break;
    }
    case A_ExtOpen: PushPage(Slot, R.Arg); break;
    case A_Quick: MatchOpts_Quick(Slot); break;
    case A_MainStart: MatchOpts_StartPending(Slot); break;
    case A_MainClose: CloseMenu(Slot, L"Close"); break;
    case A_ProfList: PushPage(Slot, P_Profiles, Profiles_Count() + 1); break;   // "New profile..." preselected
    case A_ProfNew: OpenKeyboard(Slot, KB_NewProfile); break;
    case A_Ext:
        if (const FUTSExtProvider* Pv = FindProv(TopPage(Slot)))
            if (Pv->Accept) Pv->Accept(Slot, TopPage(Slot), R.Arg);
        break;
    case A_PickGuest: PickProfile(Slot, -1); break;
    case A_PickProfile: PickProfile(Slot, R.Arg); break;
    case A_PickUT: PickProfile(Slot, UTS_PROFILE_UT); break;
    case A_PickNew: OpenKeyboard(Slot, U.Reserved ? KB_NewJoin : KB_NewSwitch); break;
    case A_ProfPage: PushPage(Slot, P_Profile, 1); break;
    case A_ProfSwitch:
    {
        int Cur = Profiles_SlotIndex(Slot);
        PushPage(Slot, P_Picker, Profiles_SlotUTOwn(Slot) ? 1 + Profiles_Count() : Cur >= 0 ? 1 + Cur : 0);   // UT's own row after the profiles
        break;
    }
    case A_ProfSaveAs: OpenKeyboard(Slot, KB_SaveAs); break;
    case A_ProfRename:
        if (const FUTSProfile* Pr = Profiles_At(Profiles_SlotIndex(Slot))) OpenKeyboard(Slot, KB_Rename, Pr->Name);
        break;
    case A_ProfDelList: PushPage(Slot, P_DelList); break;
    case A_ProfDelAsk:
        if (const FUTSProfile* Pr = Profiles_At(R.Arg))
        {
            wcscpy_s(U.DelKey, Pr->Key);
            bool Own = Profiles_SlotUsing(R.Arg) == Slot;
            PushPage(Slot, P_DelConfirm, Own ? 2 : 1);   // "Cancel" preselected
        }
        break;
    case A_ProfDelYes:
    {
        const FUTSProfile* Pr = Profiles_At(R.Arg);
        if (!Pr || _wcsicmp(Pr->Key, U.DelKey)) { PopPage(Slot); break; }
        wchar_t Msg[96];
        _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"%s deleted", Pr->Name);
        bool Own = Profiles_SlotUsing(R.Arg) == Slot;
        Profiles_Delete(R.Arg);
        if (Own) { Profiles_AssignSlot(Slot, -1, true); ApplyNow(Slot); }
        SetNote(Slot, Msg, 3.f);
        while (U.Depth > 1 && TopPage(Slot) != P_Profile && TopPage(Slot) != P_Profiles) --U.Depth;
        break;
    }
    default: break;
    }
}

void Change(int Slot, FRow& R, int Dir)
{
    if (R.Kind == RK_Choice && R.ChoiceVal && R.NumChoices > 0)
    {
        *R.ChoiceVal = (*R.ChoiceVal + Dir + R.NumChoices) % R.NumChoices;
        Log(L"overlay: slot %d \"%s\" = %s", Slot, R.Label, R.Choices[*R.ChoiceVal]);
    }
    else if (R.Kind == RK_Slider && R.SliderVal)
    {
        float V = *R.SliderVal + Dir * R.Step;
        if (V < R.Min) V = R.Min;
        if (V > R.Max) V = R.Max;
        *R.SliderVal = floorf(V / R.Step + 0.5f) * R.Step;
        Log(L"overlay: slot %d \"%s\" = %.2f", Slot, R.Label, *R.SliderVal);
    }
    else return;
    if (R.Action == A_Ext)
    {
        if (const FUTSExtProvider* Pv = FindProv(TopPage(Slot)))
            if (Pv->Change) Pv->Change(Slot, TopPage(Slot), R.Arg, Dir);
    }
    if (R.Action == A_ProfField) Profiles_Edited(Slot);   // applies at once; named profiles autosave 1 s later
}

// Dir: 1 up, 2 down, 3 left, 4 right
void Nav(int Slot, int Dir, bool Repeat)
{
    FSlotUI& U = gUI[Slot];
    if (!U.Open || U.Depth == 0) return;
    if (TopPage(Slot) == P_Keyboard) { KbMove(Slot, Dir); return; }
    FPage P; BuildPage(Slot, U.Stack[U.Depth - 1], P);
    int& S = U.Sel[U.Depth - 1];
    if (Dir == 1 || Dir == 2)
    {
        int Step = Dir == 1 ? -1 : 1;
        int Old = S;
        for (int i = 0; i < P.NumRows; ++i)
        {
            S = (S + Step + P.NumRows) % P.NumRows;
            if (Selectable(P.Rows[S])) break;
        }
        Log(L"overlay: slot %d %s%s row %d -> %d (\"%s\")", Slot, Dir == 1 ? L"up" : L"down", Repeat ? L" (repeat)" : L"",
            Old, S, P.Rows[S].Label);
    }
    else if (S >= 0 && S < P.NumRows)
    {
        Change(Slot, P.Rows[S], Dir == 3 ? -1 : 1);
    }
}

void Accept(int Slot)
{
    FSlotUI& U = gUI[Slot];
    if (!U.Open || U.Depth == 0) return;
    if (TopPage(Slot) == P_Keyboard) { KbAccept(Slot); return; }
    FPage P; BuildPage(Slot, U.Stack[U.Depth - 1], P);
    int S = U.Sel[U.Depth - 1];
    if (S < 0 || S >= P.NumRows) return;
    FRow& R = P.Rows[S];
    Log(L"overlay: slot %d accept row %d \"%s\"", Slot, S, R.Label);
    if ((R.Kind == RK_Choice || R.Kind == RK_Slider) && !(R.Flags & 1)) { Change(Slot, R, 1); return; }
    if (R.Flags & 1) { DoAction(Slot, R); return; }
    if (R.Kind == RK_Action || R.Kind == RK_Submenu) DoAction(Slot, R);
}

int DirForKey(const wchar_t* K)
{
    // The left stick navigates through UTSplit_OverlayAxis (Gamepad_LeftX/LeftY, with hysteresis). The engine also emits
    // Gamepad_LeftStick_* virtual buttons for the same motion; they are swallowed but do not navigate (no double step).
    if (!_wcsicmp(K, L"Gamepad_DPad_Up") || !_wcsicmp(K, L"Up")) return 1;
    if (!_wcsicmp(K, L"Gamepad_DPad_Down") || !_wcsicmp(K, L"Down")) return 2;
    if (!_wcsicmp(K, L"Gamepad_DPad_Left") || !_wcsicmp(K, L"Left")) return 3;
    if (!_wcsicmp(K, L"Gamepad_DPad_Right") || !_wcsicmp(K, L"Right")) return 4;
    return 0;
}

void DirInput(int Slot, int Dir, bool Pressed)
{
    FSlotUI& U = gUI[Slot];
    if (Pressed)
    {
        Nav(Slot, Dir, false);
        U.HeldDir = Dir;
        U.NextRepeat = GetTickCount64() + 400;
    }
    else if (U.HeldDir == Dir)
    {
        U.HeldDir = 0;
    }
}

void TickRepeat(int Slot)
{
    FSlotUI& U = gUI[Slot];
    if (!U.Open || !U.HeldDir) return;
    ULONGLONG Now = GetTickCount64();
    int N = 0;
    while (Now >= U.NextRepeat && N < 4)   // at most a few steps per frame after a hitch
    {
        Nav(Slot, U.HeldDir, true);
        U.NextRepeat += 100;
        ++N;
    }
    if (Now >= U.NextRepeat) U.NextRepeat = Now + 100;
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------
const FLinearColor kAccent = { 1.f, 0.8f, 0.f, 1.f };   // UT yellow
const FLinearColor kWhite = { 1.f, 1.f, 1.f, 1.f };
const FLinearColor kGrey = { 0.45f, 0.45f, 0.45f, 1.f };
const FLinearColor kLight = { 0.8f, 0.8f, 0.8f, 1.f };
const FLinearColor kBlack = { 0.f, 0.f, 0.f, 1.f };
const FLinearColor kPlate = { 0.f, 0.f, 0.f, 0.6f };
const FLinearColor kSelBg = { 1.f, 0.8f, 0.f, 0.22f };
const FLinearColor kKey = { 1.f, 1.f, 1.f, 0.10f };

struct FDraw
{
    void* HUD; void* Font; float Scale; float LineH;
    float TextW(const wchar_t* T, float Mul = 1.f) const
    {
        FString S = Str(T); float W = 0, Ht = 0;
        pGetTextSize(HUD, &S, &W, &Ht, Font, Scale * Mul);
        return W;
    }
    void Text(const wchar_t* T, float X, float Y, FLinearColor C, float Mul = 1.f, bool Shadow = true) const
    {
        FString S = Str(T);
        if (Shadow)
        {
            FLinearColor Sh = { 0.f, 0.f, 0.f, C.A * 0.8f };
            float O = fmaxf(1.f, LineH * 0.05f);
            pDrawText(HUD, &S, Sh, X + O, Y + O, Font, Scale * Mul, false);
        }
        pDrawText(HUD, &S, C, X, Y, Font, Scale * Mul, false);
    }
    void Rect(FLinearColor C, float X, float Y, float W, float Hh) const { pDrawRect(HUD, C, X, Y, W, Hh); }
};

void DrawFooter(int Slot, const FDraw& D, float X0, float Y, float PW, float Pad, float HelpH, float FootH, float U,
                const wchar_t* Help, const wchar_t* Foot1, const wchar_t* Foot2)
{
    pDrawLine(D.HUD, X0 + Pad, Y, X0 + PW - Pad, Y, FLinearColor{ 1.f, 0.8f, 0.f, 0.5f }, fmaxf(1.f, U));
    if (Help) D.Text(Help, X0 + Pad, Y + (HelpH - D.LineH * 0.85f) * 0.5f, kLight, 0.85f);
    Y += HelpH;
    if (const wchar_t* Note = NoteNow(Slot))
        D.Text(Note, X0 + Pad, Y + (FootH - D.LineH * 0.85f) * 0.5f, kAccent, 0.85f);
    else
    {
        D.Text(Foot1, X0 + Pad, Y + (FootH - D.LineH * 0.85f) * 0.5f, kGrey, 0.85f);
    }
    if (Foot2) D.Text(Foot2, X0 + Pad, Y + FootH + (FootH - D.LineH * 0.85f) * 0.5f, kGrey, 0.85f);
}

void DrawKeyboard(int Slot, const FDraw& D, float OX, float OY, float CW, float CH, float U)
{
    FSlotUI& UI = gUI[Slot];
    FPage P; BuildPage(Slot, P_Keyboard, P);
    const float TitleH = 40.f * U, Pad = 12.f * U, FieldH = 34.f * U, KeyH = 30.f * U, Gap = 3.f * U, HelpH = 24.f * U, FootH = 26.f * U;
    float PW = fminf(CW * 0.94f, 600.f * U);
    float PH = TitleH + Pad + FieldH + Pad + 5 * (KeyH + Gap) + Pad + HelpH + 2 * FootH + Pad * 0.5f;
    float X0 = OX + floorf((CW - PW) * 0.5f), Y0 = OY + floorf((CH - PH) * 0.5f);
    if (PH > CH) Y0 = OY;
    D.Rect(kPlate, X0, Y0, PW, PH);
    D.Rect(kAccent, X0, Y0, PW, TitleH);
    D.Text(P.Title, X0 + Pad, Y0 + (TitleH - D.LineH * 1.15f) * 0.5f, kBlack, 1.15f, false);
    float Y = Y0 + TitleH + Pad;
    // text field with caret and count
    D.Rect(FLinearColor{ 0.f, 0.f, 0.f, 0.7f }, X0 + Pad, Y, PW - 2 * Pad, FieldH);
    wchar_t Field[64];
    bool Blink = (GetTickCount64() / 500) % 2 == 0;
    _snwprintf_s(Field, _countof(Field), _TRUNCATE, L"%s%s", UI.KbText, Blink ? L"_" : L" ");
    D.Text(Field, X0 + Pad * 1.6f, Y + (FieldH - D.LineH) * 0.5f, kWhite);
    wchar_t Cnt[16]; _snwprintf_s(Cnt, _countof(Cnt), _TRUNCATE, L"%d/%d", (int)wcslen(UI.KbText), UTS_NAME_MAX);
    D.Text(Cnt, X0 + PW - Pad * 1.6f - D.TextW(Cnt, 0.8f), Y + (FieldH - D.LineH * 0.8f) * 0.5f, kGrey, 0.8f);
    Y += FieldH + Pad;
    float GW = PW - 2 * Pad, KW = GW / 10.f;
    for (int R = 0; R < 5; ++R, Y += KeyH + Gap)
    {
        for (int C = 0; C < 10;)
        {
            int Kind, C0, C1; wchar_t Ch;
            KbKeyAt(R, C, Kind, Ch, C0, C1);
            bool Sel = UI.KbRow == R && UI.KbCol >= C0 && UI.KbCol <= C1;
            float KX = X0 + Pad + C0 * KW + Gap * 0.5f, KWW = (C1 - C0 + 1) * KW - Gap;
            bool Lit = Kind == KK_Shift && UI.KbShift;
            D.Rect(Sel ? kSelBg : (Lit ? FLinearColor{ 1.f, 0.8f, 0.f, 0.15f } : kKey), KX, Y, KWW, KeyH);
            if (Sel) D.Rect(kAccent, KX, Y + KeyH - 3.f * U, KWW, 3.f * U);
            wchar_t Lab[8];
            switch (Kind)
            {
            case KK_Char:
            {
                wchar_t O = Ch;
                if (UI.KbShift && O >= L'a' && O <= L'z') O = (wchar_t)(O - L'a' + L'A');
                Lab[0] = O; Lab[1] = 0; break;
            }
            case KK_Del: wcscpy_s(Lab, L"DEL"); break;
            case KK_Shift: wcscpy_s(Lab, L"SHIFT"); break;
            case KK_Space: wcscpy_s(Lab, L"SPACE"); break;
            default: wcscpy_s(Lab, L"DONE"); break;
            }
            float Mul = Kind == KK_Char ? 1.f : 0.8f;
            float TW = D.TextW(Lab, Mul);
            D.Text(Lab, KX + (KWW - TW) * 0.5f, Y + (KeyH - D.LineH * Mul) * 0.5f, Sel ? kAccent : (Lit ? kAccent : kWhite), Mul);
            C = C1 + 1;
        }
    }
    Y = Y0 + PH - Pad * 0.5f - 2 * FootH - HelpH;
    wchar_t Help[64]; _snwprintf_s(Help, _countof(Help), _TRUNCATE, L"Letters, digits, space, - and _ (at most %d).", UTS_NAME_MAX);
    DrawFooter(Slot, D, X0, Y, PW, Pad, HelpH, FootH, U, Help, L"A type   X delete   Y space   L3 shift", L"Start done   B cancel");
}

void DrawMenu(int Slot, const FDraw& D, float OX, float OY, float CW, float CH, float U)
{
    FSlotUI& UI = gUI[Slot];
    if (TopPage(Slot) == P_Keyboard) { DrawKeyboard(Slot, D, OX, OY, CW, CH, U); return; }
    FPage P; BuildPage(Slot, UI.Stack[UI.Depth - 1], P);
    FixSel(Slot, P, 1);
    int Sel = UI.Sel[UI.Depth - 1];

    const float RowH = 30.f * U, TitleH = 40.f * U, Pad = 12.f * U, HelpH = 26.f * U, FootH = 28.f * U;
    const bool Foot2 = P.Foot[0] != 0;   // 0.0.0.12: the page's own footer line under the controls
    float Fixed = TitleH + Pad + Pad + HelpH + FootH * (Foot2 ? 2.f : 1.f) + Pad * 0.5f;
    int MaxVis = (int)((CH * 0.96f - Fixed) / RowH);
    if (MaxVis < 3) MaxVis = 3;
    int First = 0, Vis = P.NumRows;
    if (P.NumRows > MaxVis)
    {
        Vis = MaxVis;
        First = Sel - MaxVis / 2;
        if (First < 0) First = 0;
        if (First > P.NumRows - MaxVis) First = P.NumRows - MaxVis;
    }
    float PW = fminf(CW * 0.92f, 560.f * U);
    float PH = Fixed + Vis * RowH;
    float X0 = OX + floorf((CW - PW) * 0.5f), Y0 = OY + floorf((CH - PH) * 0.5f);
    float TY = (RowH - D.LineH) * 0.5f;   // text offset inside a row

    D.Rect(kPlate, X0, Y0, PW, PH);
    D.Rect(kAccent, X0, Y0, PW, TitleH);
    D.Text(P.Title, X0 + Pad, Y0 + (TitleH - D.LineH * 1.15f) * 0.5f, kBlack, 1.15f, false);

    float Y = Y0 + TitleH + Pad;
    for (int i = First; i < First + Vis; ++i, Y += RowH)
    {
        const FRow& R = P.Rows[i];
        bool IsSel = (i == Sel) && Selectable(R);
        if (IsSel)
        {
            D.Rect(kSelBg, X0 + 4.f * U, Y, PW - 8.f * U, RowH);
            D.Rect(kAccent, X0 + 4.f * U, Y, 4.f * U, RowH);
        }
        FLinearColor C = R.Kind == RK_Disabled ? kGrey : (R.Kind == RK_Text ? kLight : (IsSel ? kAccent : kWhite));
        D.Text(R.Label, X0 + Pad + 6.f * U, Y + TY, C);
        wchar_t Right[96] = L"";
        float RMul = 1.f;
        if (R.Kind == RK_Disabled && R.Reason) { _snwprintf_s(Right, _countof(Right), _TRUNCATE, L"%s", R.Reason); RMul = 0.85f; }
        else if ((R.Flags & 2) && R.Kind == RK_Action && R.Reason) wcsncpy_s(Right, R.Reason, _TRUNCATE);   // M2: value column (Buttons page)
        else if (R.Kind == RK_Submenu) wcscpy_s(Right, L">");
        else if (R.Kind == RK_Choice && R.ChoiceVal) _snwprintf_s(Right, _countof(Right), _TRUNCATE, L"<  %s  >", R.Choices[*R.ChoiceVal]);
        else if (R.Kind == RK_Slider && R.SliderVal)
        {
            wchar_t V[32]; _snwprintf_s(V, _countof(V), _TRUNCATE, R.Fmt ? R.Fmt : L"%.2f", *R.SliderVal);
            _snwprintf_s(Right, _countof(Right), _TRUNCATE, L"<  %s  >", V);
        }
        if (Right[0])
        {
            float W = D.TextW(Right, RMul);
            D.Text(Right, X0 + PW - Pad - 6.f * U - W, Y + TY + (1.f - RMul) * D.LineH * 0.5f, R.Kind == RK_Disabled ? kGrey : C, RMul);
        }
        if ((i == First && First > 0) || (i == First + Vis - 1 && i < P.NumRows - 1))
        {
            const wchar_t* M = i == First ? L"^" : L"v";
            D.Text(M, X0 + PW * 0.5f, Y + TY, kGrey, 0.8f);
        }
    }

    // Help line + footer
    Y = Y0 + PH - Pad * 0.5f - FootH * (Foot2 ? 2.f : 1.f) - HelpH;
    const FRow* SR = (Sel >= 0 && Sel < P.NumRows) ? &P.Rows[Sel] : nullptr;
    bool Chg = SR && (SR->Kind == RK_Choice || SR->Kind == RK_Slider);
    const wchar_t* Foot = Chg ? L"A select   B back   <> change" : (UI.Reserved && UI.Depth == 1 ? L"A select   B cancel" : L"A select   B back");
    DrawFooter(Slot, D, X0, Y, PW, Pad, HelpH, FootH, U, SR ? SR->Help : nullptr, Foot, Foot2 ? P.Foot : nullptr);
}

void DrawPlateText(const FDraw& D, const wchar_t* T, float CW, float Y, float U, FLinearColor C, float Mul)
{
    float W = D.TextW(T, Mul);
    float PadX = 14.f * U, PH = D.LineH * Mul + 10.f * U;
    float X = floorf((CW - W) * 0.5f);
    D.Rect(kPlate, X - PadX, Y, W + 2.f * PadX, PH);
    D.Text(T, X, Y + 5.f * U, C, Mul);
}

bool MakeDraw(void* HUD, float CH, FDraw& D, float& U)
{
    U = CH / 450.f * Settings_MenuSize();   // layout unit: 1 at a 450 px tall cell (two players stacked at 900p) x "Menu size" (M3)
    D.HUD = HUD;
    // UT SmallFont; the main-menu path has no AUTHUD: ask UT's AUTHUD class default object (fonts set in its constructor)
    D.Font = gHudFontObj ? (pGetFont ? pGetFont(gHudFontObj, 1) : nullptr) : (pGetFont ? pGetFont(HUD, 1) : nullptr);
    D.Scale = 1.f;
    float W0 = 0, H0 = 0;
    FString Probe = Str(L"Ag");
    pGetTextSize(HUD, &Probe, &W0, &H0, D.Font, 1.f);
    float WantH = 21.f * U;
    D.Scale = H0 > 1.f ? WantH / H0 : 1.f;
    D.LineH = WantH;
    return true;
}

bool CanvasSize(void* HUD, int Slot, float& CW, float& CH)
{
    void* Canvas = *(void**)((uint8_t*)HUD + gOffCanvas);
    if (!Canvas) return false;
    CW = *(float*)((uint8_t*)Canvas + OFF_UCanvas_ClipX);
    CH = *(float*)((uint8_t*)Canvas + OFF_UCanvas_ClipY);
    if (!gLoggedCanvas[Slot])
    {
        gLoggedCanvas[Slot] = true;
        Log(L"overlay: slot %d HUD=%p Canvas=%p (PPO %u) ClipX=%.0f ClipY=%.0f", Slot, HUD, Canvas, (unsigned)gOffCanvas, CW, CH);
    }
    return !(CW < 16.f || CH < 16.f || CW > 16384.f || CH > 16384.f);
}

void DrawSlot(void* HUD, int Slot)
{
    FSlotUI& UI = gUI[Slot];
    const wchar_t* Hint = HintText(Slot);
    const wchar_t* Note = NoteNow(Slot);
    bool NoteOn = Note != nullptr;
    int Mark = gUTSplitAssistMark ? gUTSplitAssistMark(Slot) : 0;   // M3: aim assist on (1 low, 2 standard)
    // 0.0.0.19: the " +" is on the player's name wherever we set the name (as in Quake3e); the corner glyph is only for a
    // player whose name we cannot mark (Player 1 on UT's own profile, or on a LAN client)
    if (Mark && UTSplit_SlotNameOurs(Slot)) Mark = 0;
    if (!UI.Open && !NoteOn && !(Hint && Hint[0]) && !Mark) return;
    float CW, CH;
    if (!CanvasSize(HUD, Slot, CW, CH)) return;
    FDraw D; float U;
    MakeDraw(HUD, fminf(CH, CW * 0.75f), D, U);   // M2: narrow (side-by-side) cells scale by width
    if (Mark)
    {
        // small "+" (Low, yellow) or "++" (Standard, green) in the top-right corner of this player's own cell
        FLinearColor C = Mark == 1 ? FLinearColor{ 1.f, 0.9f, 0.1f, 0.95f } : FLinearColor{ 0.2f, 1.f, 0.3f, 0.95f };
        float Sz = fmaxf(8.f, 10.f * CH / 450.f), T = fmaxf(2.f, Sz * 0.28f);
        float CY = Sz * 2.2f;
        const int NPlus = Mark >= 2 ? 2 : 1;
        for (int k = 0; k < NPlus; ++k)
        {
            float CX = CW - Sz * 2.2f - (NPlus - 1 - k) * Sz * 2.4f;   // the second "+" right of the first
            D.Rect(FLinearColor{ 0.f, 0.f, 0.f, 0.5f }, CX - Sz - 2.f, CY - T * 0.5f - 2.f, 2.f * Sz + 4.f, T + 4.f);
            D.Rect(FLinearColor{ 0.f, 0.f, 0.f, 0.5f }, CX - T * 0.5f - 2.f, CY - Sz - 2.f, T + 4.f, 2.f * Sz + 4.f);
            D.Rect(C, CX - Sz, CY - T * 0.5f, 2.f * Sz, T);
            D.Rect(C, CX - T * 0.5f, CY - Sz, T, 2.f * Sz);
        }
    }
    if (UI.Open && UI.Depth > 0) DrawMenu(Slot, D, 0.f, 0.f, CW, CH, U);   // (an open menu shows notes in its footer)
    else if (NoteOn) DrawPlateText(D, Note, CW, CH * 0.62f, U, kAccent, 0.9f);
    if (Hint && Hint[0] && !UI.Open) DrawPlateText(D, Hint, CW, CH - D.LineH * 0.8f - 10.f * U - 16.f * U, U, kWhite, 0.8f);
}

// A reserved slot has no view yet: its picker is drawn by P1's HUD. With P1 alone it goes in the bottom half of P1's
// view (where the new player's view will appear, top/bottom split); with more players, centred in P1's view.
void DrawReserved(void* HUD, int Slot)
{
    float CW, CH;
    if (!CanvasSize(HUD, 1, CW, CH)) return;
    float OX = 0.f, OY = 0.f, W2 = CW, H2 = CH;
    if (NumLocalPlayers() <= 1)
    {
        if (Settings_TwoPlayerSideBySide()) { OX = floorf(CW * 0.5f); W2 = CW - OX; }   // M2: new view will be the right half
        else { OY = floorf(CH * 0.5f); H2 = CH - OY; }
    }
    FDraw D; float U;
    MakeDraw(HUD, fminf(H2, W2 * 0.75f), D, U);
    DrawMenu(Slot, D, OX, OY, W2, H2, U);
}

int DefaultSlotForLP(void* LP) { return (LP && pGetControllerId) ? pGetControllerId(LP) + 1 : 0; }
void DefaultLeave(int Slot) { Log(L"overlay: UTSplit_RequestLeave(%d) [stub: the join code removes the player]", Slot); }
const wchar_t* DefaultHint(int Slot) { return (Slot >= 1 && Slot <= 4) ? gUI[Slot].Hint : nullptr; }

// AUTHUD::PostRender()
void HookPostRender(void* HUD)
{
    pOrigPostRender(HUD);
    if (!gReady || !HUD) return;
    void* PC = pHUDGetPC(HUD);
    void* LP = PC ? pPCGetLP(PC) : nullptr;
    if (!LP) return;
    int Slot = gUTSplitSlotForLocalPlayer(LP);
    if (Slot < 1 || Slot > 4) return;
    if (Slot == 1) gHudDrewFrame = gFrame;
    TickRepeat(Slot);
    DrawSlot(HUD, Slot);
    if (Slot == 1)
        for (int R = 2; R <= 4; ++R)
            if (gUI[R].Open && gUI[R].Reserved) { TickRepeat(R); DrawReserved(HUD, R); }
}

// 0.0.0.21 "View borders" (AQtion cl_splitBorder): a dark line along every edge between two players' views, drawn on the
// whole-window canvas after every view and HUD. The cells are the engine's own: UGameViewportClient::SplitscreenInfo
// (TArray<FSplitscreenData> at +0x60, UT resizes it to 10, work/rea-ut4-splitscreen-findings.md) indexed by
// ActiveSplitscreenType (byte +0x78, settings.cpp), each entry a TArray<FPerPlayerSplitscreenData {SizeX, SizeY, OriginX,
// OriginY}> in 0..1 = what LayoutPlayers copies into each ULocalPlayer's Origin/Size. An edge inside the window (not on
// its border) is a split edge.
const size_t OFF_UGVC_SplitscreenInfo = 0x60;
const size_t OFF_UGVC_ActiveSplitscreenType = 0x78;
struct FTArrayRaw { void* Data; int32_t Num; int32_t Max; };
struct FPerPlayerSplit { float SizeX, SizeY, OriginX, OriginY; };
int gBorderLogType = -1, gBorderLogStyle = -1;
void DrawBorders(void* Canvas)
{
    const int Style = Settings_ViewBorder();
    void* VC = UTSplit_ViewportClient();
    if (!Canvas || !VC || !pDrawRect || !gOffCanvas) return;
    const int Type = *((uint8_t*)VC + OFF_UGVC_ActiveSplitscreenType);
    const FTArrayRaw* Info = (const FTArrayRaw*)((uint8_t*)VC + OFF_UGVC_SplitscreenInfo);
    const FTArrayRaw* Cells = (Type > 0 && Info->Data && Type < Info->Num && Info->Num <= 16) ? (const FTArrayRaw*)Info->Data + Type : nullptr;
    const int N = (Cells && Cells->Data && Cells->Num >= 2 && Cells->Num <= 8) ? Cells->Num : 0;
    // UE 4.15 UDebugDrawService::Draw re-inits the debug canvas (this one) to each player's view size and nothing resets it,
    // so its ClipX/ClipY are the LAST view's size here: the cells are scaled by the whole window's size instead.
    const float CW = *(float*)((uint8_t*)Canvas + OFF_UCanvas_ClipX), CH = *(float*)((uint8_t*)Canvas + OFF_UCanvas_ClipY);
    float VS[2] = { 0.f, 0.f };
    if (pVCGetViewportSize) pVCGetViewportSize(VC, VS);
    const bool UseVP = VS[0] >= 16.f && VS[1] >= 16.f;
    const float W = UseVP ? VS[0] : CW, Hh = UseVP ? VS[1] : CH;
    const bool Log1 = Type != gBorderLogType || Style != gBorderLogStyle;
    if (Log1)
    {
        gBorderLogType = Type; gBorderLogStyle = Style;
        wchar_t L[512]; size_t Len = 0;
        L[0] = 0;
        for (int i = 0; i < N && Len < 440; ++i)
        {
            const FPerPlayerSplit& C = ((const FPerPlayerSplit*)Cells->Data)[i];
            int K = _snwprintf_s(L + Len, _countof(L) - Len, _TRUNCATE, L" [P%d %.2f,%.2f %.2fx%.2f]", i + 1, C.OriginX, C.OriginY, C.SizeX, C.SizeY);
            if (K > 0) Len += (size_t)K;
        }
        Log(L"overlay: view borders %s; split type %d, %d cells%s; window %.0fx%.0f (%s; canvas clip %.0fx%.0f)",
            Style == 0 ? L"off" : Style == 2 ? L"thick" : L"thin", Type, N, L, W, Hh, UseVP ? L"viewport size" : L"canvas clip", CW, CH);
    }
    if (!Style || !N || W < 16.f || Hh < 16.f || W > 16384.f || Hh > 16384.f) return;
    const float T = fmaxf(2.f, floorf(Hh / 540.f + 0.5f)) * (Style == 2 ? 2.f : 1.f);   // Thin 2 px at 1080p, Thick twice that
    const FLinearColor Col = { 0.02f, 0.02f, 0.02f, 1.f };
    *(void**)(gFakeHUD + gOffCanvas) = Canvas;
    for (int i = 0; i < N; ++i)
    {
        const FPerPlayerSplit& C = ((const FPerPlayerSplit*)Cells->Data)[i];
        if (!(C.SizeX > 0.f && C.SizeY > 0.f && C.OriginX >= 0.f && C.OriginY >= 0.f && C.OriginX + C.SizeX <= 1.001f && C.OriginY + C.SizeY <= 1.001f)) continue;
        const float X0 = floorf(C.OriginX * W + 0.5f), Y0 = floorf(C.OriginY * Hh + 0.5f);
        const float X1 = floorf((C.OriginX + C.SizeX) * W + 0.5f), Y1 = floorf((C.OriginY + C.SizeY) * Hh + 0.5f);
        // a line centred on each inner edge (a shared edge is drawn by both cells at the same place)
        if (C.OriginY > 0.001f) pDrawRect(gFakeHUD, Col, X0, Y0 - T * 0.5f, X1 - X0, T);
        if (C.OriginY + C.SizeY < 0.999f) pDrawRect(gFakeHUD, Col, X0, Y1 - T * 0.5f, X1 - X0, T);
        if (C.OriginX > 0.001f) pDrawRect(gFakeHUD, Col, X0 - T * 0.5f, Y0, T, Y1 - Y0);
        if (C.OriginX + C.SizeX < 0.999f) pDrawRect(gFakeHUD, Col, X1 - T * 0.5f, Y0, T, Y1 - Y0);
    }
    *(void**)(gFakeHUD + gOffCanvas) = nullptr;
    if (Log1) Log(L"overlay: view borders drawn %.0f px", T);
}

// UUTGameViewportClient::PostRender(UCanvas*) - 0.0.0.12: player 1's overlay at UT's main menu (UT-Entry has the engine
// AHUD, so the AUTHUD hook above never runs there). Draws only in the menu world and only when AUTHUD did not draw slot 1.
// 0.0.0.21: in a match, the view borders.
void HookVPPostRender(void* VC, void* Canvas)
{
    pOrigVPPostRender(VC, Canvas);
    if (gReady && Canvas && !Players_InMenuWorld()) DrawBorders(Canvas);
    const unsigned Frame = gFrame++;
    if (gUI[1].Open && (InPage(1, P_Main) || InPage(1, P_Profiles)) && !Players_InMenuWorld())
        CloseMenu(1, L"left the main menu");   // UT's own menu started a game while our page was open
    if (!gReady || !gVPReady || !Canvas || !Players_InMenuWorld() || gHudDrewFrame == Frame) return;
    if (gAutoMenu && ++gMenuFrames > 120 && FindLPForSlot(1))
    {
        gAutoMenu = 0;
        UTSplit_OverlayOpenMain(L"-utsplit_menu=1");
    }
    if (!gHudCDO && pClsUTHUD && pGetCDO) gHudCDO = pGetCDO(pClsUTHUD(), true);
    if (!gHudCDO) return;   // no AUTHUD default object for the font: the stand-in block is smaller than an AUTHUD
    *(void**)(gFakeHUD + gOffCanvas) = Canvas;
    gHudFontObj = gHudCDO;
    TickRepeat(1);
    DrawSlot(gFakeHUD, 1);
    gHudFontObj = nullptr;
    *(void**)(gFakeHUD + gOffCanvas) = nullptr;
}

bool ValidSlot(int Slot) { return Slot >= 1 && Slot <= 4; }
} // namespace

bool UTSplit_OverlayMainMenuReady() { return gReady && gVPReady; }
bool UTSplit_OverlayOpenMain(const wchar_t* Why)
{
    if (!gReady || !gVPReady) { Log(L"overlay: main-menu page unavailable (%s): no main-menu draw path", Why); return false; }
    FSlotUI& U = gUI[1];
    if (U.Open) CloseMenu(1, L"main-menu page");
    U.Depth = 0;
    PushPage(1, P_Main, 0);
    Log(L"overlay: slot 1 main-menu page opened (%s)", Why);
    return true;
}

int (*gUTSplitSlotForLocalPlayer)(void* LocalPlayer) = DefaultSlotForLP;
int (*gUTSplitAssistMark)(int Slot) = nullptr;
void (*gUTSplitLeaveHandler)(int Slot) = DefaultLeave;
const wchar_t* (*gUTSplitJoinHintProvider)(int Slot) = DefaultHint;

void UTSplit_RequestLeave(int Slot)
{
    Log(L"overlay: leave requested for slot %d", Slot);
    if (gUTSplitLeaveHandler) gUTSplitLeaveHandler(Slot);
}

namespace { const wchar_t* HintText(int Slot) { return gUTSplitJoinHintProvider ? gUTSplitJoinHintProvider(Slot) : nullptr; } }

void UTSplit_SetJoinHint(int Slot, const wchar_t* Text)
{
    if (!ValidSlot(Slot)) return;
    wcsncpy_s(gUI[Slot].Hint, Text ? Text : L"", _TRUNCATE);
    Log(L"overlay: slot %d join hint \"%s\"", Slot, gUI[Slot].Hint);
}

bool UTSplit_OverlayIsOpen(int Slot) { return ValidSlot(Slot) && gUI[Slot].Open; }

void UTSplit_OverlayAddProvider(const FUTSExtProvider& Provider)
{
    if (gNumProv < 8) gProv[gNumProv++] = Provider;
    Log(L"overlay: page provider %d..%d registered", Provider.FirstPage, Provider.LastPage);
}
void UTSplit_OverlayPush(int Slot, int Page, int SelRow) { if (ValidSlot(Slot)) { if (!gUI[Slot].Open) gUI[Slot].Depth = 0; PushPage(Slot, Page, SelRow); } }
void UTSplit_OverlayPushProfile(int Slot) { UTSplit_OverlayPush(Slot, P_Profile, 1); }   // 0.0.0.20: Splitscreen settings "Player 1 profile"
void UTSplit_OverlayPop(int Slot) { if (ValidSlot(Slot) && gUI[Slot].Open) PopPage(Slot); }
void UTSplit_OverlayKeyboard(int Slot, const wchar_t* Title)
{
    if (!ValidSlot(Slot) || !gUI[Slot].Open) return;
    FSlotUI& U = gUI[Slot];
    wcsncpy_s(U.KbTitle, Title ? Title : L"Name", _TRUNCATE);
    U.KbOwner = TopPage(Slot);
    OpenKeyboard(Slot, KB_Ext);
}
void UTSplit_OverlayClose(int Slot) { if (ValidSlot(Slot)) CloseMenu(Slot, L"closed by caller"); }

bool UTSplit_OverlayOpenPicker(int Slot, int PreselectProfile)
{
    if (!gReady || Slot < 2 || Slot > 4) return false;
    FSlotUI& U = gUI[Slot];
    CloseMenu(Slot, L"picker");
    U.Depth = 0;
    U.Reserved = true;
    int Row = 0;
    if (PreselectProfile >= 0 && PreselectProfile < Profiles_Count() && !Profiles_SlotUsing(PreselectProfile)) Row = 1 + PreselectProfile;
    PushPage(Slot, P_Picker, Row);
    Log(L"overlay: slot %d join picker open (preselected row %d%s%s), drawn in P1's view", Slot, U.Sel[0],
        Row ? L" = " : L"", Row ? Profiles_At(PreselectProfile)->Name : L" = Guest");
    return true;
}

bool UTSplit_OverlayKey(int Slot, const wchar_t* Key, bool Pressed)
{
    if (!gReady || !ValidSlot(Slot) || !Key) return false;
    FSlotUI& U = gUI[Slot];
    if (U.Open && TopPage(Slot) >= UTS_PAGE_EXT)   // M2: the provider's page sees the key first (button capture)
    {
        const FUTSExtProvider* Pv = FindProv(TopPage(Slot));
        if (Pv && Pv->Key && Pv->Key(Slot, TopPage(Slot), Key, Pressed)) return true;
    }
    bool IsStart = !_wcsicmp(Key, L"Gamepad_Special_Right");
    bool Kb = U.Open && TopPage(Slot) == P_Keyboard;
    if (IsStart)
    {
        if (Pressed)
        {
            if (Kb) KbDone(Slot);                              // keyboard: Start = done
            else if (U.Open && U.Reserved) CancelJoin(Slot, L"Start at the picker");
            else if (U.Open) CloseMenu(Slot, L"Start");
            else
            {
                if (!FindLPForSlot(Slot)) { Log(L"overlay: slot %d Start ignored (no local player)", Slot); return false; }
                // UT's menu world (UT-Entry) runs AUTMenuGameMode, whose HUD is the engine AHUD, not AUTHUD: our
                // PostRender hook never draws there, so an opened menu would be invisible and eat the pad. Let UT have it.
                if (Players_InMenuWorld())
                {
                    // 0.0.0.12: the main menu has its own draw path (viewport PostRender): Start opens player 1's page there
                    if (Slot != 1 || !gVPReady) { Log(L"overlay: slot %d Start at the main menu passed to UT (no draw path)", Slot); return false; }
                    UTSplit_OverlayOpenMain(L"Start at the main menu");
                    U.StartDown = true;
                    return true;
                }
                U.Depth = 0;
                PushPage(Slot, P_Pause, (Slot == Players_HostSlot() && FindProv(UTS_PAGE_MATCH)) ? 1 : 0);   // skip Quick match (host)
                Log(L"overlay: slot %d menu opened (Start)", Slot);
            }
            U.StartDown = true;
            return true;
        }
        bool Was = U.StartDown;
        U.StartDown = false;
        return Was || U.Open;
    }
    if (!U.Open) return false;
    int Dir = DirForKey(Key);
    if (Dir) DirInput(Slot, Dir, Pressed);
    else if (Pressed && (!_wcsicmp(Key, L"Gamepad_FaceButton_Bottom") || !_wcsicmp(Key, L"Enter"))) Accept(Slot);
    else if (Pressed && (!_wcsicmp(Key, L"Gamepad_FaceButton_Right") || !_wcsicmp(Key, L"BackSpace"))) PopPage(Slot);
    else if (Pressed && Kb && !_wcsicmp(Key, L"Gamepad_FaceButton_Left")) KbDelete(Slot);      // X
    else if (Pressed && Kb && !_wcsicmp(Key, L"Gamepad_FaceButton_Top")) KbType(Slot, L' ');   // Y
    else if (Pressed && Kb && !_wcsicmp(Key, L"Gamepad_LeftThumbstick")) KbShift(Slot);        // L3
    return true;   // the open menu owns all of this player's input
}

bool UTSplit_OverlayAxis(int Slot, const wchar_t* Key, float Value)
{
    if (!gReady || !ValidSlot(Slot) || !Key) return false;
    FSlotUI& U = gUI[Slot];
    if (!U.Open) return false;
    if (const FUTSExtProvider* Pv = FindProv(TopPage(Slot)))
        if (Pv->Capturing && Pv->Capturing(Slot)) return true;   // button capture: the stick does not move rows
    const float On = 0.5f, Off = 0.35f;
    bool Y = !_wcsicmp(Key, L"Gamepad_LeftY"), X = !_wcsicmp(Key, L"Gamepad_LeftX");
    if (!X && !Y) return true;   // swallow other axes while the menu is open
    int& State = Y ? U.AxisYDir : U.AxisXDir;
    int Neg = Y ? 2 : 3, Pos = Y ? 1 : 4;   // stick up (+Y) = row up; stick left (-X) = left
    int Now = Value >= On ? Pos : (Value <= -On ? Neg : 0);
    if (!Now && State && ((State == Pos && Value > Off) || (State == Neg && Value < -Off))) Now = State;   // hysteresis
    if (Now != State)
    {
        if (State) DirInput(Slot, State, false);
        if (Now) DirInput(Slot, Now, true);
        State = Now;
    }
    return true;
}

bool Overlay_Exec(const wchar_t* Rest)
{
    auto Starts = [](const wchar_t* S, const wchar_t* P) { return _wcsnicmp(S, P, wcslen(P)) == 0; };
    if (Starts(Rest, L"okey "))
    {
        int Slot = 0, Pressed = 0; wchar_t Key[64] = L"";
        if (swscanf_s(Rest + 5, L"%d %63s %d", &Slot, Key, (unsigned)_countof(Key), &Pressed) >= 2)
        {
            bool R = UTSplit_OverlayKey(Slot, Key, Pressed != 0);   // 2 = tap (press + release)
            if (Pressed == 2) R = UTSplit_OverlayKey(Slot, Key, false) || R;
            Log(L"overlay: okey slot %d %s %d -> %s", Slot, Key, Pressed, R ? L"consumed" : L"passed");
        }
        return true;
    }
    if (Starts(Rest, L"oaxis "))
    {
        int Slot = 0; float V = 0; wchar_t Key[64] = L"";
        if (swscanf_s(Rest + 6, L"%d %63s %f", &Slot, Key, (unsigned)_countof(Key), &V) == 3)
        {
            bool R = UTSplit_OverlayAxis(Slot, Key, V);
            Log(L"overlay: oaxis slot %d %s %.2f -> %s", Slot, Key, V, R ? L"consumed" : L"passed");
        }
        return true;
    }
    if (Starts(Rest, L"opage "))   // dev only: utsplit.opage <slot> dev (the test page is not in the shipping menu)
    {
        wchar_t* End = nullptr;
        int Slot = (int)wcstol(Rest + 6, &End, 10);
        while (End && *End == L' ') ++End;
        bool Dev = End && (!_wcsnicmp(End, L"dev", 3) || !_wcsnicmp(End, L"test", 4));
        if (ValidSlot(Slot) && Dev) { if (!gUI[Slot].Open) gUI[Slot].Depth = 0; PushPage(Slot, P_Test); }
        else Log(L"usage: utsplit.opage <slot 1..4> dev");
        return true;
    }
    if (!_wcsicmp(Rest, L"menu"))   // 0.0.0.12: open player 1's main-menu page (test driver)
    {
        if (Players_InMenuWorld()) UTSplit_OverlayOpenMain(L"utsplit.menu");
        else Log(L"utsplit.menu: only at the main menu");
        return true;
    }
    if (Starts(Rest, L"note "))
    {
        wchar_t* End = nullptr;
        int Slot = (int)wcstol(Rest + 5, &End, 10);
        float Sec = End ? (float)wcstod(End, &End) : 3.f;
        while (End && *End == L' ') ++End;
        SetNote(Slot, End ? End : L"", Sec > 0 ? Sec : 3.f);
        return true;
    }
    if (Starts(Rest, L"hint"))
    {
        wchar_t* End = nullptr;
        int Slot = (int)wcstol(Rest + 4, &End, 10);
        while (End && *End == L' ') ++End;
        UTSplit_SetJoinHint(Slot, End ? End : L"");
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// M2: external page helpers
// ---------------------------------------------------------------------------
FUTSExtRow& UTSplit_ExtAdd(FUTSExtPage& P, int Kind, int Id, const wchar_t* Label, const wchar_t* Help, const wchar_t* Reason,
                           const wchar_t* Value)
{
    static FUTSExtRow Overflow;
    FUTSExtRow& R = P.NumRows < UTS_EXT_MAX_ROWS ? P.Rows[P.NumRows++] : Overflow;
    R = FUTSExtRow{};
    R.Kind = Kind; R.Id = Id;
    if (Label) wcsncpy_s(R.Label, Label, _TRUNCATE);
    if (Help) wcsncpy_s(R.Help, Help, _TRUNCATE);
    if (Reason) wcsncpy_s(R.Reason, Reason, _TRUNCATE);
    if (Value) wcsncpy_s(R.Value, Value, _TRUNCATE);
    return R;
}
bool UTSplit_PageRegistered(int Page) { return FindProv(Page) != nullptr; }
int  UTSplit_OverlayTopPage(int Slot) { return (ValidSlot(Slot) && gUI[Slot].Open) ? TopPage(Slot) : -1; }

int Overlay_Prepare(funchook* Hooks, const FOverlayHost& Host)
{
    H = Host;
    HMODULE Eng = GetModuleHandleW(L"UE4-Engine-Win64-Shipping.dll");
    HMODULE UT = GetModuleHandleW(L"UE4-UnrealTournament-Win64-Shipping.dll");
    PPO_t PPOCanvas = nullptr;
    bool Ok = true;
    Ok &= Resolve(pOrigPostRender, UT, "?PostRender@AUTHUD@@UEAAXXZ");
    Ok &= Resolve(PPOCanvas, Eng, "?__PPO__Canvas@AHUD@@SAIXZ");
    Ok &= Resolve(pHUDGetPC, Eng, "?GetOwningPlayerController@AHUD@@IEBAPEAVAPlayerController@@XZ");
    Ok &= Resolve(pPCGetLP, Eng, "?GetLocalPlayer@APlayerController@@QEBAPEAVULocalPlayer@@XZ");
    Ok &= Resolve(pGetControllerId, Eng, "?GetControllerId@ULocalPlayer@@QEBAHXZ");
    Ok &= Resolve(pDrawRect, Eng, "?DrawRect@AHUD@@QEAAXUFLinearColor@@MMMM@Z");
    Resolve(pVCGetViewportSize, Eng, "?GetViewportSize@UGameViewportClient@@QEBAXAEAUFVector2D@@@Z");   // optional (borders fall back to the clip)
    Ok &= Resolve(pDrawText, Eng, "?DrawText@AHUD@@QEAAXAEBVFString@@UFLinearColor@@MMPEAVUFont@@M_N@Z");
    Ok &= Resolve(pDrawLine, Eng, "?DrawLine@AHUD@@QEAAXMMMMUFLinearColor@@M@Z");
    Ok &= Resolve(pGetTextSize, Eng, "?GetTextSize@AHUD@@QEBAXAEBVFString@@AEAM1PEAVUFont@@M@Z");
    Ok &= Resolve(pFindLP, Eng, "?FindLocalPlayerFromControllerId@UGameInstance@@QEBAPEAVULocalPlayer@@H@Z");
    Ok &= Resolve(pFirstLP, Eng, "?GetFirstGamePlayer@UGameInstance@@QEBAPEAVULocalPlayer@@XZ");
    Resolve(pGetFont, UT, "?GetFontFromSizeIndex@AUTHUD@@UEBAPEAVUFont@@H@Z");   // optional (null font = engine medium)
    pSwitchTeam = &Net_ServerSwitchTeam;   // M3: _Implementation on a host, the RPC on a LAN client
    pSuicide = &Net_ServerSuicide;
    Resolve(pReturnToMainMenu, UT, "?ReturnToMainMenu@UUTLocalPlayer@@UEAAXXZ");
    if (!Ok) { Log(L"overlay: disabled (missing exports)"); return -1; }
    gOffCanvas = PPOCanvas();
    for (int i = 1; i <= 4; ++i) { gUI[i].TestSlider = 1.f; }
    int R = funchook_prepare(Hooks, (void**)&pOrigPostRender, (void*)&HookPostRender);
    // 0.0.0.12: main-menu draw path (optional; without it Start at the main menu goes to UT as before)
    {
        HMODULE CUO = GetModuleHandleW(L"UE4-CoreUObject-Win64-Shipping.dll");
        bool V = Resolve(pOrigVPPostRender, UT, "?PostRender@UUTGameViewportClient@@UEAAXPEAVUCanvas@@@Z");
        V &= Resolve(pClsUTHUD, UT, "?StaticClass@AUTHUD@@SAPEAVUClass@@XZ");
        V &= Resolve(pGetCDO, CUO, "?GetDefaultObject@UClass@@QEAAPEAVUObject@@_N@Z");
        int RV = V ? funchook_prepare(Hooks, (void**)&pOrigVPPostRender, (void*)&HookVPPostRender) : -1;
        gVPReady = RV == 0 && gOffCanvas > 0 && gOffCanvas + sizeof(void*) <= sizeof(gFakeHUD);
        const wchar_t* CL = GetCommandLineW();
        const wchar_t* M = CL ? wcsstr(CL, L"-utsplit_menu=") : nullptr;
        gAutoMenu = M ? _wtoi(M + 14) : 0;
        Log(L"overlay: main-menu draw path (UUTGameViewportClient::PostRender) prepare=%d -> %s; -utsplit_menu=%d", RV,
            gVPReady ? L"ready" : L"OFF", gAutoMenu);
    }
    gReady = (R == 0) && gOffCanvas > 0 && gOffCanvas < 0x2000;
    Log(L"overlay: prepare PostRender=%d AHUD::Canvas offset 0x%x font=%p switch=%p suicide=%p menu=%p -> %s", R,
        (unsigned)gOffCanvas, pGetFont, pSwitchTeam, pSuicide, pReturnToMainMenu, gReady ? L"ready" : L"OFF");
    return R;
}
