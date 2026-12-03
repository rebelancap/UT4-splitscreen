// UTSplit M1 T1 — gamepad input hooks.
//
// UGameViewportClient::InputKey / InputAxis (Engine, virtual, not overridden by UUTGameViewportClient) see every key
// with the raw ControllerId before the engine applies bOffsetPlayerGamepadIds and routes it to the local player with
// that id (or drops it) — so a pad without a player is visible only here. Signatures (4.15 GameViewportClient.h):
//   bool InputKey (FViewport*, int32 ControllerId, FKey Key, EInputEvent, float AmountDepressed, bool bGamepad)
//   bool InputAxis(FViewport*, int32 ControllerId, FKey Key, float Delta, float DeltaTime, int32 NumSamples, bool bGamepad)
// FKey = { FName KeyName (8 bytes, shipping); TSharedPtr<FKeyDetails> KeyDetails (16 bytes) } = 24 bytes, not trivially
// copyable, so MSVC x64 passes it as a pointer to a caller-made temporary and the CALLEE destroys it. Our hooks forward
// that pointer unchanged; when we swallow an event the original never runs and one FKeyDetails reference leaks (the
// details objects live for the whole process, so that is harmless).

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <math.h>
#include <stdlib.h>

#include "input.h"
#include "players.h"
#include "overlay.h"
#include "aim.h"

struct FNameRaw { uint8_t B[8]; };
struct alignas(8) FNameOut { uint8_t B[16]; };
struct FKeyAbi { FNameRaw Name; void* DetailsObj; void* DetailsRef; };

typedef bool  (*InputKey_t)(void* This, void* Viewport, int ControllerId, FKeyAbi* Key, int Event, float Amount, bool bGamepad);
typedef bool  (*InputAxis_t)(void* This, void* Viewport, int ControllerId, FKeyAbi* Key, float Delta, float DeltaTime, int NumSamples, bool bGamepad);
typedef void  (*FNameCtor_t)(FNameOut* This, const wchar_t* Name, int FindType);
typedef void* (*VPGetGameViewport_t)(void* ViewportClient);   // FSceneViewport*

static InputKey_t          pOrigInputKey;    // trampoline after prepare
static InputAxis_t         pOrigInputAxis;
static InputKey_t          pInputKeyEntry;   // the export itself (jumps into our hook once installed)
static InputAxis_t         pInputAxisEntry;  // M3: same for InputAxis (kbm injection)
static FNameCtor_t         pFNameCtor;
static VPGetGameViewport_t pGetGameViewport;
static void*               pSceneVPGetMouseX; // ?GetMouseX@FSceneViewport@@ — used to verify the FViewport sub-object
static bool                gReady = false;
static void*               gVC = nullptr;        // UGameViewportClient (UObject base, from the Tick hook)
// InputKey/InputAxis are FViewportClient virtuals: their 'this' is the FViewportClient sub-object at UObject+0x28
// (UGameViewportClient::InputKey does 'lea rcx,[this-0x28]' to get back to the UObject; crash of run1 confirmed it).
static const size_t        OFF_UGVC_FViewportClient = 0x28;
static int                 gViewportCheck = 0;   // 0 unknown, 1 verified (+8), -1 failed

static const wchar_t* kNames[PK_COUNT] = {
    L"Gamepad_LeftX", L"Gamepad_LeftY", L"Gamepad_RightX", L"Gamepad_RightY", L"Gamepad_LeftTriggerAxis", L"Gamepad_RightTriggerAxis",
    L"Gamepad_LeftThumbstick", L"Gamepad_RightThumbstick", L"Gamepad_Special_Left", L"Gamepad_Special_Right",
    L"Gamepad_FaceButton_Bottom", L"Gamepad_FaceButton_Right", L"Gamepad_FaceButton_Left", L"Gamepad_FaceButton_Top",
    L"Gamepad_LeftShoulder", L"Gamepad_RightShoulder", L"Gamepad_LeftTrigger", L"Gamepad_RightTrigger",
    L"Gamepad_DPad_Up", L"Gamepad_DPad_Down", L"Gamepad_DPad_Right", L"Gamepad_DPad_Left",
    L"Gamepad_LeftStick_Up", L"Gamepad_LeftStick_Down", L"Gamepad_LeftStick_Right", L"Gamepad_LeftStick_Left",
    L"Gamepad_RightStick_Up", L"Gamepad_RightStick_Down", L"Gamepad_RightStick_Right", L"Gamepad_RightStick_Left",
};
static const wchar_t* kLabels[PK_COUNT] = {
    L"LX", L"LY", L"RX", L"RY", L"LTaxis", L"RTaxis", L"L3", L"R3", L"Back", L"Start",
    L"A", L"B", L"X", L"Y", L"LB", L"RB", L"LT", L"RT", L"Up", L"Down", L"Right", L"Left",
    L"LS-Up", L"LS-Down", L"LS-Right", L"LS-Left", L"RS-Up", L"RS-Down", L"RS-Right", L"RS-Left",
};
static FNameRaw  gKeyFNames[PK_COUNT];
static FPadState gPads[UTS_MAX_PADS];
static bool      gAxisHot[UTS_MAX_PADS][PK_NUM_AXES];
static bool      gInjecting = false;   // a synthetic event is going through the engine path
// 0.0.0.12: a release follows its press. UT binds ShowMenu (Start) on IE_Released, so a Start press we swallowed must
// have its release swallowed too (0.0.0.11 passed it: Back+Start opened UT's pause menu). A press that reached UT gets
// its release (nothing sticks when a menu opens in between).
static uint64_t  gSwallowedDown[UTS_MAX_PADS];
static uint64_t  gPassedDown[UTS_MAX_PADS];
// The engine call we are inside of (HookInputKey), for handing UT an extra event (the Back release of the chord).
static void*     gCurThis = nullptr;
static void*     gCurViewport = nullptr;

// Rate limit: at most 25 logged events per second.
static ULONGLONG gLogWindowMs = 0;
static int       gLogInWindow = 0, gLogSuppressed = 0;
static bool LogAllowed()
{
    ULONGLONG Now = GetTickCount64();
    if (Now - gLogWindowMs >= 1000)
    {
        if (gLogSuppressed) UTSplit_Log(L"input: (%d gamepad events not logged, rate limit)", gLogSuppressed);
        gLogWindowMs = Now; gLogInWindow = 0; gLogSuppressed = 0;
    }
    if (gLogInWindow >= 25) { ++gLogSuppressed; return false; }
    ++gLogInWindow;
    return true;
}

static int KeyIndex(const FNameRaw& N)
{
    for (int i = 0; i < PK_COUNT; ++i)
        if (memcmp(&gKeyFNames[i], &N, sizeof(FNameRaw)) == 0) return i;
    return -1;
}

const FPadState* Input_Pad(int Pad) { return (Pad >= 0 && Pad < UTS_MAX_PADS) ? &gPads[Pad] : nullptr; }
bool Input_IsDown(int Pad, int Key)
{
    return Pad >= 0 && Pad < UTS_MAX_PADS && Key >= 0 && Key < PK_COUNT && (gPads[Pad].Down >> Key) & 1;
}
const wchar_t* Input_KeyName(int Key) { return (Key >= 0 && Key < PK_COUNT) ? kNames[Key] : L"?"; }
const wchar_t* Input_KeyLabel(int Key) { return (Key >= 0 && Key < PK_COUNT) ? kLabels[Key] : L"?"; }
int Input_KeyFromName(const wchar_t* Name)
{
    if (!Name || !*Name) return -1;
    for (int i = 0; i < PK_COUNT; ++i)
        if (_wcsicmp(Name, kNames[i]) == 0 || _wcsicmp(Name, kLabels[i]) == 0) return i;
    // allow the name without the "Gamepad_" prefix
    for (int i = 0; i < PK_COUNT; ++i)
        if (_wcsicmp(Name, kNames[i] + 8) == 0) return i;
    return -1;
}
void Input_SetViewportClient(void* VC) { gVC = VC; }

static const wchar_t* EventName(int Ev)
{
    switch (Ev) { case 0: return L"pressed"; case 1: return L"released"; case 2: return L"repeat"; case 3: return L"double"; default: return L"other"; }
}

// The one handler for real and synthetic key events. Returns true = swallow.
static bool HandleKey(int Pad, int Key, int Event, bool Synthetic, const wchar_t* Via)
{
    if (Pad < 0 || Pad >= UTS_MAX_PADS || Key < 0) return false;
    FPadState& P = gPads[Pad];
    ULONGLONG Now = GetTickCount64();
    if (Event == 0)
    {
        if (!((P.Down >> Key) & 1)) P.DownMs[Key] = Now;
        P.Down |= (1ull << Key);
        ++P.Events;
        P.LastRealMs = Now;   // synthetic events stand in for a person holding the pad
    }
    else if (Event == 1)
    {
        P.Down &= ~(1ull << Key);
    }
    else if (Event == 2)
    {
        P.LastRealMs = Now;
    }
    P.LastEventMs = Now;

    int Owner = Players_OwnerSlot(Pad);
    int Reserved = Owner ? 0 : Players_ReservedSlot(Pad);   // this pad's join picker is open (no player yet)
    // Join/leave first: the Back+Start leave gesture must be seen even while this player's menu is open.
    bool Swallow = Players_OnPadKey(Pad, Key, Event, Synthetic);
    if (!Swallow && Players_ShouldSwallowPad(Pad) && Players_OwnerSlot(Pad) == 0) Swallow = true;
    // Then the player's overlay menu (Start toggles it; while open it owns the pad). 0.0.0.12: at the main menu a pad
    // without a player (pads 1..3, or every pad with a keyboard+mouse P1) drives player 1's Splitscreen page.
    int OvSlot = (Owner >= 1 && Owner == Players_OwnerSlot(Pad)) ? Owner
               : (!Owner && !Reserved && Players_InMenuWorld() && Players_Enabled()) ? 1 : 0;
    if (OvSlot)
    {
        if (Event == 0 || Event == 1)
        {
            // 0.0.0.12: Back+Start (Start pressed while Back is held) = that player's menu, at once; P2..P4 still leave
            // after holding it (players.cpp). An open menu stays open (no toggle), so holding the chord can finish.
            bool Chord = Key == PK_Start && Event == 0 && Input_IsDown(Pad, PK_Back);
            if (Chord)
            {
                bool WasOpen = UTSplit_OverlayIsOpen(OvSlot);
                UTSplit_Log(L"chord: pad %d (P%d) Back+Start -> P%d's menu %s%s", Pad, Owner, OvSlot, WasOpen ? L"(already open)" : L"opens",
                            OvSlot >= 2 && Owner == OvSlot ? L"; hold it to leave" : (OvSlot == 1 ? L" (player 1 cannot leave: menu only)" : L""));
                if ((gPassedDown[Pad] >> PK_Back) & 1)
                {
                    // Back reached UT (scoreboard): end it now; its real release is swallowed later
                    Input_ReleaseToGame(Pad, PK_Back);
                    gPassedDown[Pad] &= ~(1ull << PK_Back);
                    gSwallowedDown[Pad] |= (1ull << PK_Back);
                }
                if (!WasOpen) UTSplit_OverlayKey(OvSlot, kNames[Key], true);
                Swallow = true;
            }
            else
            {
                bool Ov = UTSplit_OverlayKey(OvSlot, kNames[Key], Event == 0);
                if (Ov && Event == 0) Swallow = true;   // releases: decided by their press below
            }
        }
        else if (UTSplit_OverlayIsOpen(OvSlot)) Swallow = true;   // repeat/double while the menu is open
    }
    else if (Reserved)
    {
        if (Event == 0 || Event == 1) UTSplit_OverlayKey(Reserved, kNames[Key], Event == 0);
        Swallow = true;   // the picker owns the pad until the player exists
    }
    // A release follows its press (UT acts on Start's *release*: ShowMenu is bound IE_Released).
    const uint64_t Bit = 1ull << Key;
    if (Event == 0)
    {
        if (Swallow) { gSwallowedDown[Pad] |= Bit; gPassedDown[Pad] &= ~Bit; }
        else { gPassedDown[Pad] |= Bit; gSwallowedDown[Pad] &= ~Bit; }
    }
    else if (Event == 1)
    {
        if (gSwallowedDown[Pad] & Bit) Swallow = true;
        else if (gPassedDown[Pad] & Bit) Swallow = false;
        gSwallowedDown[Pad] &= ~Bit; gPassedDown[Pad] &= ~Bit;
    }
    if (Event != 2 && LogAllowed())
    {
        int Eff = Players_EffectiveControllerId(Pad);
        wchar_t OwnerBuf[32];
        if (Owner) _snwprintf_s(OwnerBuf, _countof(OwnerBuf), _TRUNCATE, L"P%d", Owner);
        else wcscpy_s(OwnerBuf, L"none (no local player)");
        UTSplit_Log(L"input: pad %d %s (%s) %s -> ControllerId %d, owner %s%s%s%s%s", Pad, kNames[Key], kLabels[Key],
                    EventName(Event), Eff, OwnerBuf, Synthetic ? L" [synthetic" : L"", Synthetic ? Via : L"",
                    Synthetic ? L"]" : L"", Swallow ? L" [swallowed]" : L"");
    }
    return Swallow;
}

// Returns 0 = pass, 1 = swallow, 2 = pass a centred value (the player's menu is open: the pawn sees a released stick)
static int HandleAxis(int Pad, int Key, float Delta, bool Synthetic)
{
    if (Pad < 0 || Pad >= UTS_MAX_PADS || Key < 0 || Key >= PK_NUM_AXES) return 0;
    FPadState& P = gPads[Pad];
    ULONGLONG Now = GetTickCount64();
    P.Axis[Key] = Delta;
    P.LastEventMs = Now;
    bool Hot = fabsf(Delta) > 0.3f;
    if (Hot) P.LastRealMs = Now;
    if (Hot != gAxisHot[Pad][Key])
    {
        gAxisHot[Pad][Key] = Hot;
        if (LogAllowed())
            UTSplit_Log(L"input: pad %d %s %s (%.2f) -> ControllerId %d, owner P%d%s", Pad, kNames[Key],
                        Hot ? L"active" : L"centered", Delta, Players_EffectiveControllerId(Pad), Players_OwnerSlot(Pad),
                        Synthetic ? L" [synthetic]" : L"");
    }
    int Owner = Players_OwnerSlot(Pad);
    if (Owner >= 1 && UTSplit_OverlayAxis(Owner, kNames[Key], Delta)) return 2;
    // 0.0.0.12 review: at the main menu a pad without a player drives player 1's Splitscreen page (same pads as
    // HandleKey); its stick goes to the page and not to UT's menu behind it.
    if (!Owner && !Players_ReservedSlot(Pad) && Players_InMenuWorld() && Players_Enabled() && UTSplit_OverlayIsOpen(1)
        && UTSplit_OverlayAxis(1, kNames[Key], Delta)) return 2;
    // M3: the right stick of a pad player is ours (aim.cpp turns the PC each frame); UT gets a centred stick, except while
    // UT's own radial menu (weapon wheel / comms / drop) is open: then UT gets the raw value and we do not turn.
    if (Owner >= 1 && (Key == PK_RightX || Key == PK_RightY))
    {
        int A = Aim_AxisRoute(Owner);
        if (A == 1) return 2;
        if (A == 2) return 0;
    }
    if (!Owner) if (int R = Players_ReservedSlot(Pad)) { UTSplit_OverlayAxis(R, kNames[Key], Delta); return 1; }
    return (Players_ShouldSwallowPad(Pad) && Owner == 0) ? 1 : 0;
}

// M3 (enabled by default): count keyboard/mouse events that pass through untouched (logged, so a plain launch can be
// shown to leave P1's keyboard and mouse alone).
static unsigned gPassKeys = 0, gPassAxes = 0;
static ULONGLONG gPassLogMs = 0;
static void NotePass(bool Axis, int ControllerId, bool bGamepad)
{
    if (Axis) ++gPassAxes; else ++gPassKeys;
    ULONGLONG Now = GetTickCount64();
    if ((gPassKeys + gPassAxes) <= 3 || Now - gPassLogMs >= 30000)
    {
        gPassLogMs = Now;
        UTSplit_Log(L"input: pass-through (not a pad key we track): %u key and %u axis events so far (last: ControllerId %d, gamepad %d)%s",
                    gPassKeys, gPassAxes, ControllerId, bGamepad ? 1 : 0, gInjecting ? L" [synthetic]" : L"");
    }
}

// UGameViewportClient::InputKey
static bool HookInputKey(void* This, void* Viewport, int ControllerId, FKeyAbi* Key, int Event, float Amount, bool bGamepad)
{
    if (gReady && Key && Players_Enabled())
    {
        int Idx = KeyIndex(Key->Name);
        if (Idx >= 0 && Idx >= PK_NUM_AXES)
        {
            void* PrevThis = gCurThis; void* PrevVP = gCurViewport;
            gCurThis = This; gCurViewport = Viewport;
            bool Sw = HandleKey(ControllerId, Idx, Event, gInjecting, L" via engine InputKey");
            gCurThis = PrevThis; gCurViewport = PrevVP;
            if (Sw) return true;
        }
        else if (Idx < 0) NotePass(false, ControllerId, bGamepad);
    }
    return pOrigInputKey(This, Viewport, ControllerId, Key, Event, Amount, bGamepad);
}

// UGameViewportClient::InputAxis
static bool HookInputAxis(void* This, void* Viewport, int ControllerId, FKeyAbi* Key, float Delta, float DeltaTime, int NumSamples, bool bGamepad)
{
    if (gReady && Key && Players_Enabled())
    {
        int Idx = KeyIndex(Key->Name);
        if (Idx >= 0 && Idx < PK_NUM_AXES)
        {
            int R = HandleAxis(ControllerId, Idx, Delta, false);
            if (R == 1) return true;
            if (R == 2) Delta = 0.f;
        }
        else if (Idx < 0) NotePass(true, ControllerId, bGamepad);
    }
    return pOrigInputAxis(This, Viewport, ControllerId, Key, Delta, DeltaTime, NumSamples, bGamepad);
}

// FSceneViewport : FViewportFrame (vptr only) , FViewport, ... => FViewport sub-object at +8. Verify by finding the
// exported FSceneViewport::GetMouseX (an FViewport virtual) in that sub-object's vtable before using it.
static void* GetFViewport()
{
    if (!gVC || !pGetGameViewport) return nullptr;
    uint8_t* Scene = (uint8_t*)pGetGameViewport(gVC);
    if (!Scene) return nullptr;
    void* VP = Scene + 8;
    if (gViewportCheck == 0)
    {
        gViewportCheck = -1;
        void** VT = *(void***)VP;
        for (int i = 0; VT && i < 80; ++i)
            if (VT[i] == pSceneVPGetMouseX) { gViewportCheck = 1; UTSplit_Log(L"input: FViewport = FSceneViewport %p + 8 (GetMouseX at vtable slot %d)", Scene, i); break; }
        if (gViewportCheck < 0) UTSplit_Log(L"input: could not verify the FViewport sub-object of FSceneViewport %p; engine-path injection disabled", Scene);
    }
    return gViewportCheck > 0 ? VP : nullptr;
}

void Input_SyntheticKey(int Pad, int Key, bool Pressed, bool ViaEngine)
{
    if (Key < PK_NUM_AXES || Key >= PK_COUNT) { UTSplit_Log(L"input: synthetic key: %d is not a button", Key); return; }
    void* VP = ViaEngine ? GetFViewport() : nullptr;
    if (VP && pInputKeyEntry)
    {
        FKeyAbi K = { gKeyFNames[Key], nullptr, nullptr };   // like FKey(FName): details are looked up on demand
        gInjecting = true;
        bool R = pInputKeyEntry((uint8_t*)gVC + OFF_UGVC_FViewportClient, VP, Pad, &K, Pressed ? 0 : 1, Pressed ? 1.0f : 0.0f, true);   // callee destroys K
        gInjecting = false;
        if (LogAllowed()) UTSplit_Log(L"input: engine InputKey(pad %d, %s, %s) returned %d", Pad, kNames[Key], Pressed ? L"pressed" : L"released", R ? 1 : 0);
        return;
    }
    if (ViaEngine) UTSplit_Log(L"input: no viewport yet; delivering pad %d %s directly", Pad, kNames[Key]);
    HandleKey(Pad, Key, Pressed ? 0 : 1, true, L" direct");
}

// 0.0.0.12: hand UT a release of Key on that pad (the original InputKey, not our hook), e.g. to end the scoreboard Back
// started when Back+Start turns out to be the menu chord. Uses the engine call we are inside of, else the game viewport.
void Input_ReleaseToGame(int Pad, int Key)
{
    if (Key < PK_NUM_AXES || Key >= PK_COUNT || !pOrigInputKey) return;
    void* This = gCurThis;
    void* VP = gCurViewport;
    if (!This || !VP) { VP = GetFViewport(); This = (VP && gVC) ? (uint8_t*)gVC + OFF_UGVC_FViewportClient : nullptr; }
    if (!This || !VP) { UTSplit_Log(L"input: release of %s to UT skipped (no viewport)", kNames[Key]); return; }
    FKeyAbi K = { gKeyFNames[Key], nullptr, nullptr };   // callee destroys K
    bool R = pOrigInputKey(This, VP, Pad, &K, 1 /*IE_Released*/, 0.f, true);
    UTSplit_Log(L"input: pad %d %s released to UT (chord: scoreboard off) -> %d", Pad, kNames[Key], R ? 1 : 0);
}

void Input_SyntheticAxis(int Pad, int Key, float Value)
{
    HandleAxis(Pad, Key, Value, true);
}

// M3: keyboard/mouse event through the engine's (hooked) InputKey/InputAxis as ControllerId 0, e.g. W or MouseX.
void Input_InjectKbm(const wchar_t* KeyName, float Value, bool Axis)
{
    void* VP = GetFViewport();
    if (!VP || !pInputKeyEntry || !pFNameCtor) { UTSplit_Log(L"input: kbm inject: no viewport"); return; }
    FNameOut N = {};
    pFNameCtor(&N, KeyName, 0 /*FNAME_Find*/);
    FKeyAbi K = {};
    memcpy(&K.Name, &N, sizeof(FNameRaw));
    if (!*(uint32_t*)K.Name.B && !*(uint32_t*)(K.Name.B + 4)) { UTSplit_Log(L"input: kbm inject: unknown key %s", KeyName); return; }
    gInjecting = true;
    bool R;
    if (Axis) R = pInputAxisEntry((uint8_t*)gVC + OFF_UGVC_FViewportClient, VP, 0, &K, Value, 0.016f, 1, false);
    else R = pInputKeyEntry((uint8_t*)gVC + OFF_UGVC_FViewportClient, VP, 0, &K, Value != 0.f ? 0 : 1, Value != 0.f ? 1.f : 0.f, false);
    gInjecting = false;
    UTSplit_Log(L"input: kbm inject %s %s %.2f -> engine returned %d", Axis ? L"axis" : L"key", KeyName, Value, R ? 1 : 0);
}

bool Input_Init()
{
    HMODULE Core = GetModuleHandleW(L"UE4-Core-Win64-Shipping.dll");
    HMODULE Eng = GetModuleHandleW(L"UE4-Engine-Win64-Shipping.dll");
    pFNameCtor = Core ? (FNameCtor_t)GetProcAddress(Core, "??0FName@@QEAA@PEB_WW4EFindName@@@Z") : nullptr;
    pInputKeyEntry = Eng ? (InputKey_t)GetProcAddress(Eng, "?InputKey@UGameViewportClient@@UEAA_NPEAVFViewport@@HUFKey@@W4EInputEvent@@M_N@Z") : nullptr;
    pOrigInputAxis = Eng ? (InputAxis_t)GetProcAddress(Eng, "?InputAxis@UGameViewportClient@@UEAA_NPEAVFViewport@@HUFKey@@MMH_N@Z") : nullptr;
    pGetGameViewport = Eng ? (VPGetGameViewport_t)GetProcAddress(Eng, "?GetGameViewport@UGameViewportClient@@QEAAPEAVFSceneViewport@@XZ") : nullptr;
    pSceneVPGetMouseX = Eng ? (void*)GetProcAddress(Eng, "?GetMouseX@FSceneViewport@@UEBAHXZ") : nullptr;
    pOrigInputKey = pInputKeyEntry;
    pInputAxisEntry = pOrigInputAxis;
    if (!pFNameCtor || !pInputKeyEntry || !pOrigInputAxis)
    {
        UTSplit_Log(L"input: MISSING exports (FName ctor %p, InputKey %p, InputAxis %p); input hooks off", pFNameCtor, pInputKeyEntry, pOrigInputAxis);
        return false;
    }
    for (int i = 0; i < PK_COUNT; ++i)
    {
        FNameOut N = {};
        pFNameCtor(&N, kNames[i], 0 /*FNAME_Find*/);
        memcpy(&gKeyFNames[i], &N, sizeof(FNameRaw));
        if (gKeyFNames[i].B[0] == 0 && gKeyFNames[i].B[1] == 0 && gKeyFNames[i].B[2] == 0 && gKeyFNames[i].B[3] == 0)
            UTSplit_Log(L"input: key FName %s not found", kNames[i]);
    }
    UTSplit_Log(L"input: %d gamepad key names resolved (A = index %u); GetGameViewport %p GetMouseX %p", PK_COUNT,
                *(uint32_t*)gKeyFNames[PK_A].B, pGetGameViewport, pSceneVPGetMouseX);
    return true;
}

int Input_PrepareHooks(funchook_t* Hooks)
{
    if (!Input_Init()) return -1;
    int R1 = funchook_prepare(Hooks, (void**)&pOrigInputKey, (void*)&HookInputKey);
    int R2 = funchook_prepare(Hooks, (void**)&pOrigInputAxis, (void*)&HookInputAxis);
    UTSplit_Log(L"input: prepare InputKey=%d InputAxis=%d", R1, R2);
    if (R1 == 0 && R2 == 0) gReady = true;
    return (R1 == 0 && R2 == 0) ? 0 : -2;
}
