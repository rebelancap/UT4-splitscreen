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
#include <tlhelp32.h>

#include "input.h"
#include "players.h"
#include "overlay.h"
#include "aim.h"
#include "cursor.h"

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
// 0.0.0.18: the engine ControllerId a passed press went to, so its repeat / release go to the same id even when the press
// itself swapped the slot map (a claiming Start/A, AssignP1). -1 = none.
static int8_t    gPressCid[UTS_MAX_PADS][PK_COUNT];
static bool      gPressCidInit = false;
static int PressCid(int Pad, int Key)
{
    if (!gPressCidInit) { memset(gPressCid, -1, sizeof(gPressCid)); gPressCidInit = true; }
    return (Pad >= 0 && Pad < UTS_MAX_PADS && Key >= 0 && Key < PK_COUNT) ? gPressCid[Pad][Key] : -1;
}
static void SetPressCid(int Pad, int Key, int Cid)
{
    PressCid(Pad, Key);   // init
    if (Pad >= 0 && Pad < UTS_MAX_PADS && Key >= 0 && Key < PK_COUNT) gPressCid[Pad][Key] = (int8_t)Cid;
}
// The engine id for a pad key event that goes on to UT: a press records the slot map's id now; a repeat / release uses the
// id its press went to (then a release forgets it).
static int EngineIdForKey(int Pad, int Key, int Event)
{
    int Now = Players_EngineControllerId(Pad);
    if (Pad < 0 || Pad >= UTS_MAX_PADS || Key < PK_NUM_AXES || Key >= PK_COUNT) return Now;
    int Rec = PressCid(Pad, Key);
    if (Event == 0) { SetPressCid(Pad, Key, Now); return Now; }
    if (Event == 1) SetPressCid(Pad, Key, -1);
    return Rec >= 0 ? Rec : Now;
}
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

static const wchar_t kViaX[] = L" via XInput";   // 0.0.0.17: events from the XInput poll (Input_XTick)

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
    // 0.0.0.17: "Player 1 uses: Gamepad" without a P1 pad yet: the first Start / A press makes this pad player 1's.
    // 0.0.0.21: a press on a free pad while a player 2..4 waits for its pad takes that player over (Reclaim: kept from UT).
    const bool Reclaim = Event == 0 && Players_OnPadPress(Pad, Key);

    int Owner = Players_OwnerSlot(Pad);
    int Reserved = Owner ? 0 : Players_ReservedSlot(Pad);   // this pad's join picker is open (no player yet)
    // Join/leave first: the Back+Start leave gesture must be seen even while this player's menu is open.
    bool Swallow = Players_OnPadKey(Pad, Key, Event, Synthetic) || Reclaim;
    if (!Swallow && Players_ShouldSwallowPad(Pad) && Players_OwnerSlot(Pad) == 0) Swallow = true;
    // Then the player's overlay menu (Start toggles it; while open it owns the pad). 0.0.0.12: at the main menu a pad
    // without a player (pads 1..3, or every pad with a keyboard+mouse P1) drives player 1's Splitscreen page.
    int OvSlot = Reclaim ? 0 : (Owner >= 1 && Owner == Players_OwnerSlot(Pad)) ? Owner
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
    else if (Reserved && !Reclaim)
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
        UTSplit_Log(L"input: pad %d %s (%s) %s -> ControllerId %d, owner %s%s%s%s%s%s", Pad, kNames[Key], kLabels[Key],
                    EventName(Event), Eff, OwnerBuf, Synthetic ? L" [synthetic" : L"", Synthetic ? Via : L"",
                    Synthetic ? L"]" : L"", (!Synthetic && Via == kViaX) ? L" [XInput]" : L"", Swallow ? L" [swallowed]" : L"");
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
    int Owner = Players_OwnerSlot(Pad);
    // 0.0.0.18 review: a pad without a player whose id would drive P1 (kbm mode with one local player; pad mode while no pad
    // is Player 1's: the slot holding id 0) keeps its sticks/triggers from UT, like its buttons (HandleKey), so "no pad is
    // Player 1" holds for movement too. Its join picker (reserved) still gets the stick below.
    const bool NoPlayerSwallow = !Owner && !Players_ReservedSlot(Pad) && Players_ShouldSwallowPad(Pad);
    if (Hot != gAxisHot[Pad][Key])
    {
        gAxisHot[Pad][Key] = Hot;
        if (LogAllowed())
            UTSplit_Log(L"input: pad %d %s %s (%.2f) -> ControllerId %d, owner P%d%s%s", Pad, kNames[Key],
                        Hot ? L"active" : L"centered", Delta, Players_EffectiveControllerId(Pad), Owner,
                        Synthetic ? L" [synthetic]" : L"", NoPlayerSwallow ? L" [swallowed: no player]" : L"");
    }
    if (NoPlayerSwallow) return 1;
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

// 0.0.0.21: keyboard at UT's main menu. F1 toggles player 1's Splitscreen page (AQtion's key; UT binds F1 only in
// DebugExecBindings, which shipping builds never run, DESIGN §5.2); while the page is open the arrows, Enter and Escape /
// BackSpace drive it. Seen first in FSlateApplication::OnKeyDown / OnKeyUp (UT's Slate menu has keyboard focus at the main
// menu and may handle a key before the viewport), and in the viewport InputKey hook (utsplit.kinject, or no Slate hook).
struct FKbKey { int VK; const wchar_t* Name; const wchar_t* PageKey; };
static const FKbKey kKbKeys[] = {
    { VK_F1, L"F1", nullptr }, { VK_UP, L"Up", L"Up" }, { VK_DOWN, L"Down", L"Down" }, { VK_LEFT, L"Left", L"Left" },
    { VK_RIGHT, L"Right", L"Right" }, { VK_RETURN, L"Enter", L"Enter" }, { VK_ESCAPE, L"Escape", L"BackSpace" },
    { VK_BACK, L"BackSpace", L"BackSpace" },
};
static const int kNumKbKeys = (int)(sizeof(kKbKeys) / sizeof(kKbKeys[0]));
static FNameRaw  gKbFNames[kNumKbKeys];
static bool      gKbDown[kNumKbKeys];   // its press was ours, so its repeats and release are too
static int KbIndexVK(int VK) { for (int i = 0; i < kNumKbKeys; ++i) if (kKbKeys[i].VK == VK) return i; return -1; }
static int KbIndexName(const FNameRaw& N)
{
    for (int i = 0; i < kNumKbKeys; ++i)
        if ((*(const uint32_t*)gKbFNames[i].B || *(const uint32_t*)(gKbFNames[i].B + 4)) && memcmp(&gKbFNames[i], &N, sizeof(N)) == 0) return i;
    return -1;
}
// Event 0 pressed, 1 released, 2 repeat. True = the key is ours (swallow it).
static bool MenuKeyboard(int i, int Event, const wchar_t* Via)
{
    if (i < 0 || i >= kNumKbKeys) return false;
    if (Event == 1)
    {
        if (!gKbDown[i]) return false;
        gKbDown[i] = false;
        if (kKbKeys[i].PageKey && UTSplit_OverlayIsOpen(1)) UTSplit_OverlayKey(1, kKbKeys[i].PageKey, false);   // ends a held arrow
        return true;
    }
    if (Event != 0) return gKbDown[i];   // the page repeats a held arrow itself
    if (!gReady || !Players_Enabled() || !Players_InMenuWorld() || !UTSplit_OverlayMainMenuReady()) return false;
    if (kKbKeys[i].VK == VK_F1)
    {
        const bool Was = UTSplit_OverlayIsOpen(1);
        if (Was) UTSplit_OverlayClose(1);
        else UTSplit_OverlayOpenMain(L"F1 at the main menu");
        UTSplit_Log(L"input: F1 at the main menu (%s) -> Splitscreen page %s", Via, Was ? L"closed" : UTSplit_OverlayIsOpen(1) ? L"opened" : L"NOT opened");
        gKbDown[i] = true;
        return true;
    }
    if (!UTSplit_OverlayIsOpen(1)) return false;   // UT's menu keeps its keys while our page is closed
    UTSplit_OverlayKey(1, kKbKeys[i].PageKey, true);
    UTSplit_Log(L"input: key %s (%s) -> Splitscreen page", kKbKeys[i].Name, Via);
    gKbDown[i] = true;
    return true;
}

static uint64_t gPolledDown[UTS_MAX_PADS];   // 0.0.0.17: keys the XInput poll pressed into HandleKey (main menu)
static unsigned  gMenuHookSeen = 0;
// 0.0.0.19: the Slate pad event in flight (FSlateApplication::OnController*, raw id) and whether it reached our viewport hooks
static int       gSlateCall = -1;
static bool      gSlateReached = false;

// UGameViewportClient::InputKey
static bool HookInputKey(void* This, void* Viewport, int ControllerId, FKeyAbi* Key, int Event, float Amount, bool bGamepad)
{
    if (gSlateCall >= 0) gSlateReached = true;
    int EngineId = ControllerId;
    if (gReady && Key && Players_Enabled())
    {
        int Idx = KeyIndex(Key->Name);
        // 0.0.0.17: a pad event goes to the engine under the slot map's id (pad mode: Player 1's pad = ControllerId 0)
        if (Idx >= 0 || bGamepad) EngineId = Players_EngineControllerId(ControllerId);
        if (Idx >= 0 && Idx >= PK_NUM_AXES)
        {
            const uint64_t Bit = 1ull << Idx;
            const bool Pad = ControllerId >= 0 && ControllerId < UTS_MAX_PADS;
            // 0.0.0.17: at the main menu the XInput poll is the pad input; a real event that still reaches the viewport is not
            // handled twice (only a release of a key pressed before, in a match, closes it) and is kept from UT while our page is open
            if (Players_InMenuWorld() && !gInjecting && !(Pad && Event == 1 && Input_IsDown(ControllerId, Idx) && !(gPolledDown[ControllerId] & Bit)))
            {
                if (gMenuHookSeen < 20 && Event != 2)
                {
                    ++gMenuHookSeen;
                    UTSplit_Log(L"input: main menu: pad %d %s %s reached the viewport (the XInput poll handles it)%s", ControllerId, kNames[Idx],
                                EventName(Event), UTSplit_OverlayIsOpen(1) ? L" [swallowed: our page is open]" : L"");
                }
                if (UTSplit_OverlayIsOpen(1)) return true;
                if (Pad) EngineId = EngineIdForKey(ControllerId, Idx, Event);   // 0.0.0.18
                return pOrigInputKey(This, Viewport, EngineId, Key, Event, Amount, bGamepad);
            }
            void* PrevThis = gCurThis; void* PrevVP = gCurViewport;
            gCurThis = This; gCurViewport = Viewport;
            bool Sw = HandleKey(ControllerId, Idx, Event, gInjecting, L" via engine InputKey");
            gCurThis = PrevThis; gCurViewport = PrevVP;
            if (Sw)
            {
                if (Pad && Event == 1) SetPressCid(ControllerId, Idx, -1);
                return true;
            }
            // 0.0.0.18: HandleKey may have moved this pad's id (a claiming Start/A: AssignP1): use the map as it is now for a
            // press, and the press's id for its repeat / release, so UT never keeps a key down on the old id.
            if (Pad)
            {
                const int Before = EngineId;
                EngineId = EngineIdForKey(ControllerId, Idx, Event);
                if (Event != 2 && LogAllowed())
                    UTSplit_Log(L"input: pad %d %s %s -> engine ControllerId %d%s", ControllerId, kNames[Idx], EventName(Event), EngineId,
                                Before != EngineId ? (Event == 0 ? L" (slot map changed by this press)" : L" (its press's id)") : L"");
            }
            else EngineId = Players_EngineControllerId(ControllerId);
        }
        else if (Idx < 0)
        {
            // 0.0.0.21: F1 / the page keys at the main menu (a key Slate already took never gets here)
            const int Kb = bGamepad ? -1 : KbIndexName(Key->Name);
            if (Kb >= 0 && MenuKeyboard(Kb, Event > 2 ? 2 : Event, gInjecting ? L"engine InputKey, synthetic" : L"engine InputKey")) return true;
            NotePass(false, ControllerId, bGamepad);
        }
    }
    return pOrigInputKey(This, Viewport, EngineId, Key, Event, Amount, bGamepad);
}

// UGameViewportClient::InputAxis
static bool HookInputAxis(void* This, void* Viewport, int ControllerId, FKeyAbi* Key, float Delta, float DeltaTime, int NumSamples, bool bGamepad)
{
    if (gSlateCall >= 0) gSlateReached = true;
    int EngineId = ControllerId;
    if (gReady && Key && Players_Enabled())
    {
        int Idx = KeyIndex(Key->Name);
        if (Idx >= 0 || bGamepad) EngineId = Players_EngineControllerId(ControllerId);   // 0.0.0.17 slot map
        if (Idx >= 0 && Idx < PK_NUM_AXES)
        {
            if (Players_InMenuWorld() && !gInjecting)   // 0.0.0.17: the XInput poll reads the stick at the main menu
            {
                if (UTSplit_OverlayIsOpen(1)) return true;
                return pOrigInputAxis(This, Viewport, EngineId, Key, Delta, DeltaTime, NumSamples, bGamepad);
            }
            int R = HandleAxis(ControllerId, Idx, Delta, gInjecting);
            if (R == 1) return true;
            if (R == 2) Delta = 0.f;
        }
        else if (Idx < 0) NotePass(true, ControllerId, bGamepad);
    }
    return pOrigInputAxis(This, Viewport, EngineId, Key, Delta, DeltaTime, NumSamples, bGamepad);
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
    const int Cid = EngineIdForKey(Pad, Key, 1);   // 0.0.0.18: the id its press went to
    bool R = pOrigInputKey(This, VP, Cid, &K, 1 /*IE_Released*/, 0.f, true);   // 0.0.0.17 slot map
    UTSplit_Log(L"input: pad %d %s released to UT (chord: scoreboard off) as ControllerId %d -> %d", Pad, kNames[Key], Cid, R ? 1 : 0);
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

// 0.0.0.17: a pad axis (raw pad id) through the engine's (hooked) InputAxis, like UE's own XInput reader (utsplit.injectaxis)
void Input_InjectPadAxis(int Pad, int Key, float Value)
{
    void* VP = GetFViewport();
    if (!VP || !pInputAxisEntry || Key < 0 || Key >= PK_NUM_AXES) { UTSplit_Log(L"input: pad axis inject: no viewport / not an axis"); return; }
    FKeyAbi K = { gKeyFNames[Key], nullptr, nullptr };   // callee destroys K
    gInjecting = true;
    bool R = pInputAxisEntry((uint8_t*)gVC + OFF_UGVC_FViewportClient, VP, Pad, &K, Value, 0.016f, 1, true);
    gInjecting = false;
    UTSplit_Log(L"input: engine InputAxis(pad %d -> ControllerId %d, %s, %.2f) returned %d", Pad, Players_EngineControllerId(Pad), kNames[Key],
                Value, R ? 1 : 0);
}

// ---------------------------------------------------------------------------
// 0.0.0.17: XInput poll (all four slots, every viewport Tick). See input.h.
namespace
{
struct FXGamepad { WORD wButtons; BYTE bLeftTrigger, bRightTrigger; SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY; };
struct FXState { DWORD dwPacketNumber; FXGamepad Gamepad; };
typedef DWORD (WINAPI* XGetState_t)(DWORD Index, FXState* State);
XGetState_t pXGetState;
// 0.0.0.19 pad census: XINPUT_CAPABILITIES (20 bytes) + the XInputGetCapabilitiesEx tail (VID / PID / version)
struct FXCapsEx { BYTE Type, SubType; WORD Flags; FXGamepad Gamepad; WORD LeftMotor, RightMotor; WORD VendorId, ProductId, Version, Unk1; DWORD Unk2; };
typedef DWORD (WINAPI* XGetCaps_t)(DWORD Index, DWORD Flags, FXCapsEx* Caps);
typedef DWORD (WINAPI* XGetCapsEx_t)(DWORD One, DWORD Index, DWORD Flags, FXCapsEx* Caps);
XGetCaps_t pXGetCaps;
XGetCapsEx_t pXGetCapsEx;
struct FXBit { WORD Mask; int Key; };
const FXBit kXBits[] = {
    { 0x0001, PK_DPadUp }, { 0x0002, PK_DPadDown }, { 0x0004, PK_DPadLeft }, { 0x0008, PK_DPadRight }, { 0x0010, PK_Start },
    { 0x0020, PK_Back }, { 0x0040, PK_LeftThumbstick }, { 0x0080, PK_RightThumbstick }, { 0x0100, PK_LB }, { 0x0200, PK_RB },
    { 0x1000, PK_A }, { 0x2000, PK_B }, { 0x4000, PK_X }, { 0x8000, PK_Y },
};
struct FXSynth { bool Touched; uint64_t Keys; bool AxSet[4]; float Ax[4]; uint64_t TapKeys; ULONGLONG TapUntil; ULONGLONG AxUntil[4]; };   // utsplit.xkey / xaxis; Ax = LX LY RX RY
FXSynth  gXS[4];
ULONGLONG gXForceOffUntil[4];   // 0.0.0.21 utsplit.xdisconnect: the slot reads empty (real pad and synthetic state) until then
FUTSXPad gXPad[4];
bool      gXConn[4], gXConnReported[4] = { true, true, true, true }, gXFeeding[4];
ULONGLONG gXProbeMs[4];
uint64_t  gXPrevKeys[4], gXPrevSynth[4], gXPrevReal[4];
float     gXPrevAx[4][2], gXPrevSynthAx[4][2];
int       gXFrontLogged = -2;

uint64_t KeysOf(WORD Buttons, BYTE LT, BYTE RT)
{
    uint64_t K = 0;
    for (const FXBit& B : kXBits) if (Buttons & B.Mask) K |= 1ull << B.Key;
    if (LT > 30) K |= 1ull << PK_LT;   // XINPUT_GAMEPAD_TRIGGER_THRESHOLD
    if (RT > 30) K |= 1ull << PK_RT;
    return K;
}
float StickOf(SHORT V) { float F = V / 32767.f; if (F < -1.f) F = -1.f; return fabsf(F) < 0.24f ? 0.f : F; }   // ~XInput left deadzone
} // namespace

static bool FocusUserToViewport(int User);   // Slate section below
static unsigned gFocusSig = 0;                // 0.0.0.19: match up + which slots have a local player, when users 1-3 were last focused

bool Input_XPad(int Slot, FUTSXPad* Out)
{
    if (Slot < 0 || Slot >= 4 || !Out) return false;
    *Out = gXPad[Slot];
    return gXPad[Slot].Connected;
}

void Input_XTick(bool MenuWorld)
{
    if (!pXGetState || !gReady) return;
    ULONGLONG Now = GetTickCount64();
    // 0.0.0.19: in a match, Slate users 1-3 get focus on the game viewport (so pads 1-3 reach InputKey: join, hint); again when
    // the local players change. A pad census goes to the log once per match start.
    {
        unsigned Sig = 0;
        if (!MenuWorld && Players_MatchUp())
        {
            Sig = 1;
            for (int s = 1; s <= 4; ++s) if (Players_SlotLP(s)) Sig |= 1u << s;
        }
        static int AutoFocus = -1;   // test switch -utsplit_slatefocus=0: no proactive focus (exercises the per-event fallback)
        if (AutoFocus < 0) AutoFocus = wcsstr(GetCommandLineW(), L"-utsplit_slatefocus=0") ? 0 : 1;
        if (Sig && Sig != gFocusSig)
        {
            bool Ok = AutoFocus != 0;
            if (Ok) for (int u = 1; u < 4; ++u) Ok &= FocusUserToViewport(u);
            UTSplit_Log(L"slate: Slate users 1-3 %s (%s)", !AutoFocus ? L"left alone (-utsplit_slatefocus=0)" : Ok ? L"focused on the game viewport"
                        : L"NOT focused (no Slate app / export)", gFocusSig ? L"local players changed" : L"match up");
            if (!gFocusSig) Input_PadCensus(L"match start");
        }
        gFocusSig = Sig;
    }
    const int Fg = Cursor_GameWindowForeground();
    const bool Front = Fg != 0;   // -1 (no game window found): do not lock Austin out
    if (Fg != gXFrontLogged)
    {
        gXFrontLogged = Fg;
        UTSplit_Log(L"xinput: game window %s: real pads %s at the main menu", Fg > 0 ? L"in front" : Fg < 0 ? L"not found" : L"not in front",
                    Front ? L"count" : L"are ignored (utsplit.xkey still works)");
    }
    for (int s = 0; s < 4; ++s)
    {
        FXState S = {};
        bool Conn = false;
        if (gXConn[s] || Now - gXProbeMs[s] >= 1000)   // an empty slot is probed once a second (XInputGetState is slow there)
        {
            gXProbeMs[s] = Now;
            Conn = pXGetState((DWORD)s, &S) == 0;
        }
        if (Conn != gXConn[s])
        {
            gXConn[s] = Conn;
            UTSplit_Log(L"xinput: slot %d %s", s, Conn ? L"connected" : L"disconnected");
        }
        if (!Conn) S = FXState{};
        FXSynth& Y = gXS[s];
        if (Y.TapKeys && Now >= Y.TapUntil) { Y.Keys &= ~Y.TapKeys; Y.TapKeys = 0; }   // xkey taps / timed stick
        for (int a = 0; a < 4; ++a) if (Y.AxUntil[a] && Now >= Y.AxUntil[a]) { Y.AxUntil[a] = 0; Y.AxSet[a] = false; Y.Ax[a] = 0.f; }
        bool Present = Conn || Y.Touched;
        if (gXForceOffUntil[s])   // 0.0.0.21 test driver: a pulled pad (also hides its buttons from the poll below)
        {
            if (Now < gXForceOffUntil[s]) { Present = false; Conn = false; S = FXState{}; }
            else { gXForceOffUntil[s] = 0; UTSplit_Log(L"xinput: slot %d no longer forced empty (utsplit.xdisconnect ended)", s); }
        }
        if (Present != gXConnReported[s]) { gXConnReported[s] = Present; Players_PadConnection(s, Present); }
        // state for the cursor (cursor.cpp gates emission on the foreground window itself)
        FUTSXPad& X = gXPad[s];
        X.Connected = Present;
        X.Buttons = S.Gamepad.wButtons; X.LT = S.Gamepad.bLeftTrigger; X.RT = S.Gamepad.bRightTrigger;
        for (const FXBit& B : kXBits) if (Y.Keys & (1ull << B.Key)) X.Buttons |= B.Mask;
        if (Y.Keys & (1ull << PK_LT)) X.LT = 255;
        if (Y.Keys & (1ull << PK_RT)) X.RT = 255;
        SHORT* Th[4] = { &S.Gamepad.sThumbLX, &S.Gamepad.sThumbLY, &S.Gamepad.sThumbRX, &S.Gamepad.sThumbRY };
        int16_t* XT[4] = { &X.LX, &X.LY, &X.RX, &X.RY };
        for (int a = 0; a < 4; ++a) *XT[a] = Y.AxSet[a] ? (int16_t)(Y.Ax[a] * 32767.f) : *Th[a];
        // input for the handler
        uint64_t Real = (Conn && Front) ? KeysOf(S.Gamepad.wButtons, S.Gamepad.bLeftTrigger, S.Gamepad.bRightTrigger) : 0;
        uint64_t Keys = Real | Y.Keys;
        float Ax[2];
        for (int a = 0; a < 2; ++a) Ax[a] = Y.AxSet[a] ? Y.Ax[a] : ((Conn && Front) ? StickOf(*Th[a]) : 0.f);
        if (MenuWorld && Players_Enabled())
        {
            if (!gXFeeding[s])   // starts with what is held now: no edges for buttons already down
            {
                gXFeeding[s] = true;
                gXPrevKeys[s] = Keys; gXPrevReal[s] = Real; gXPrevAx[s][0] = Ax[0]; gXPrevAx[s][1] = Ax[1];
            }
            uint64_t Ch = Keys ^ gXPrevKeys[s];
            for (int k = PK_NUM_AXES; Ch && k < PK_COUNT; ++k)
            {
                const uint64_t Bit = 1ull << k;
                if (!(Ch & Bit)) continue;
                bool Down = (Keys & Bit) != 0;
                if (Down) gPolledDown[s] |= Bit; else gPolledDown[s] &= ~Bit;
                HandleKey(s, k, Down ? 0 : 1, !((Down ? Real : gXPrevReal[s]) & Bit), kViaX);   // synthetic = not from the real pad
            }
            gXPrevKeys[s] = Keys; gXPrevReal[s] = Real;
            for (int a = 0; a < 2; ++a)
                if (fabsf(Ax[a] - gXPrevAx[s][a]) > 0.04f || ((Ax[a] == 0.f) != (gXPrevAx[s][a] == 0.f)))
                {
                    gXPrevAx[s][a] = Ax[a];
                    HandleAxis(s, a == 0 ? PK_LeftX : PK_LeftY, Ax[a], Y.AxSet[a]);
                }
        }
        else
        {
            if (gXFeeding[s])   // left the main menu: release what the poll pressed (the hooks take over)
            {
                gXFeeding[s] = false;
                for (int k = PK_NUM_AXES; gPolledDown[s] && k < PK_COUNT; ++k)
                    if (gPolledDown[s] & (1ull << k)) { gPolledDown[s] &= ~(1ull << k); HandleKey(s, k, 1, true, kViaX); }
                for (int a = 0; a < 2; ++a) if (gXPrevAx[s][a] != 0.f) { gXPrevAx[s][a] = 0.f; HandleAxis(s, a == 0 ? PK_LeftX : PK_LeftY, 0.f, true); }
            }
            // in a match synthetic XInput takes the engine path (UE reads the real pads itself)
            uint64_t Ch = Y.Keys ^ gXPrevSynth[s];
            for (int k = PK_NUM_AXES; Ch && k < PK_COUNT; ++k)
                if (Ch & (1ull << k)) Input_SyntheticKey(s, k, (Y.Keys >> k) & 1, true);
            for (int a = 0; a < 2; ++a)
            {
                float Cur = Y.AxSet[a] ? Y.Ax[a] : 0.f;
                if (Cur != gXPrevSynthAx[s][a]) Input_InjectPadAxis(s, a == 0 ? PK_LeftX : PK_LeftY, Cur);
            }
        }
        gXPrevSynth[s] = Y.Keys;
        for (int a = 0; a < 2; ++a) gXPrevSynthAx[s][a] = Y.AxSet[a] ? Y.Ax[a] : 0.f;
    }
}

// ---------------------------------------------------------------------------
// 0.0.0.17: Slate gate. UE's XInput reader hands every pad event to FSlateApplication::OnControllerButtonPressed /
// Released / OnControllerAnalog (FGenericApplicationMessageHandler virtuals; 'this' = that sub-object at FSlateApplication
// + 0xB8, DESIGN §1.5) before any widget or the game viewport sees it. At the main menu, while our page is open (and for the
// Start press that opens it) the event is kept from UT's Slate menu, so UT's focused button does not react as well.
typedef bool (*SlateBtn_t)(void* This, uint64_t KeyName, int ControllerId, bool IsRepeat);
typedef bool (*SlateAxis_t)(void* This, uint64_t KeyName, int ControllerId, float Value);
static SlateBtn_t  pOrigSlateDown, pOrigSlateUp, pSlateDownEntry, pSlateUpEntry;
static SlateAxis_t pOrigSlateAxis, pSlateAxisEntry;
// 0.0.0.19: FSlateApplication::SetUserFocusToGameViewport(uint32 UserIndex, EFocusCause); 'this' = the application object
typedef void (*SlateFocusGV_t)(void* App, uint32_t UserIndex, int Cause);
static SlateFocusGV_t pSlateFocusGV;
static void**      pSlateApp;            // &FSlateApplication::CurrentApplication (TSharedPtr: object pointer first)
static const size_t OFF_SlateApp_MsgHandler = 0xB8;
static uint64_t    gSlateSwallowed[UTS_MAX_PADS];
static unsigned    gSlateLogged = 0;

static int SlateKey(uint64_t KeyName) { FNameRaw N; memcpy(&N, &KeyName, sizeof(N)); return KeyIndex(N); }
static bool SlateGate(int Cid) { return gReady && Players_Enabled() && Players_InMenuWorld() && Cid >= 0 && Cid < 4; }

// ---------------------------------------------------------------------------
// 0.0.0.19: pads 1..3 in a match. Slate routes a pad event to the focus path of Slate user <ControllerId>; UT only ever puts
// user 0 on the game viewport, so a second pad's events (user 1, no local player yet) went nowhere and never reached
// UGameViewportClient::InputKey: no join, no hint (Austin's 0.0.0.18 test; reproduced with utsplit.slatekey 1 in run1).
// Fix: users 1..3 get focus on the game viewport when a match is up (and when the local players change); and every Slate pad
// event of ids 1..3 in a match that did not reach the viewport hooks (and no widget handled) gets that focus and is retried,
// and as a last resort goes straight to the viewport client like FSceneViewport would hand it.
static const int kFocusSetDirectly = 2;   // EFocusCause::SetDirectly
static unsigned  gSlateDropLogged = 0;
static bool SlateMatchRoute(int Cid) { return gReady && Players_Enabled() && !Players_InMenuWorld() && Cid >= 1 && Cid < 4; }
static bool FocusUserToViewport(int User)
{
    void* App = pSlateApp ? *pSlateApp : nullptr;
    if (!App || !pSlateFocusGV) return false;
    pSlateFocusGV(App, (uint32_t)User, kFocusSetDirectly);
    return true;
}
static bool DirectKey(int Cid, int Idx, int Event)
{
    void* VP = GetFViewport();
    if (!VP || !pInputKeyEntry || !gVC || Idx < PK_NUM_AXES) return false;
    FKeyAbi K = { gKeyFNames[Idx], nullptr, nullptr };   // callee destroys K
    return pInputKeyEntry((uint8_t*)gVC + OFF_UGVC_FViewportClient, VP, Cid, &K, Event, Event == 1 ? 0.f : 1.f, true);
}
static bool DirectAxis(int Cid, int Idx, float V)
{
    void* VP = GetFViewport();
    if (!VP || !pInputAxisEntry || !gVC || Idx < 0 || Idx >= PK_NUM_AXES) return false;
    FKeyAbi K = { gKeyFNames[Idx], nullptr, nullptr };
    // FSceneViewport::OnAnalogValueChanged hands Gamepad_RightY on negated (DESIGN 9 / aim.cpp): do the same
    return pInputAxisEntry((uint8_t*)gVC + OFF_UGVC_FViewportClient, VP, Cid, &K, Idx == PK_RightY ? -V : V, 0.016f, 1, true);
}
// Event: 0 pressed, 1 released, 2 repeat, -1 axis (Value). Orig = the trampoline call of this Slate event.
template <typename F>
static bool SlateInMatch(int Cid, int Idx, int Event, float Value, F Orig)
{
    const int PrevCall = gSlateCall; const bool PrevReached = gSlateReached;
    gSlateCall = Cid; gSlateReached = false;
    bool R = Orig();
    if (!gSlateReached && !R)
    {
        const wchar_t* How = L"no Slate app / focus export";
        if (FocusUserToViewport(Cid))
        {
            gSlateReached = false;
            R = Orig();
            How = gSlateReached ? L"Slate user focus set to the game viewport -> delivered" : L"focus set, still not delivered";
        }
        if (!gSlateReached)
        {
            R = Event >= 0 ? DirectKey(Cid, Idx, Event) : DirectAxis(Cid, Idx, Value);
            How = gSlateReached ? L"delivered straight to the viewport client" : L"NOT delivered (no viewport)";
        }
        if (Event != 2 && (gSlateDropLogged < 12 || LogAllowed()))
        {
            ++gSlateDropLogged;
            UTSplit_Log(L"slate: pad %d %s %s did not reach the game (Slate user %d has no focus on the game viewport): %s", Cid, kNames[Idx],
                        Event < 0 ? L"axis" : EventName(Event), Cid, How);
        }
    }
    gSlateCall = PrevCall; gSlateReached = PrevReached;
    return R;
}

// 0.0.0.20 test switch -utsplit_realpads=0: every real pad event UE's XInput reader hands Slate is dropped (only
// utsplit.slatekey / slateaxis and the engine-path drivers count), so an agent run beside someone playing another game with
// the pads is not driven by them (UE reads XInput even in the background). Off by default; never in a shipped launch.
static bool gSlateSynth = false;
static int  gRealPadsOff = -1;
static bool DropRealPad()
{
    if (gRealPadsOff < 0)
    {
        gRealPadsOff = wcsstr(GetCommandLineW(), L"-utsplit_realpads=0") ? 1 : 0;
        if (gRealPadsOff) UTSplit_Log(L"slate: -utsplit_realpads=0: real pad events are dropped (test switch)");
    }
    return gRealPadsOff == 1 && !gSlateSynth;
}

static bool HookSlateDown(void* This, uint64_t KeyName, int Cid, bool IsRepeat)
{
    if (DropRealPad()) return true;
    int Idx = SlateKey(KeyName);
    if (Idx >= PK_NUM_AXES && SlateGate(Cid))
    {
        const uint64_t Bit = 1ull << Idx;
        bool Open = UTSplit_OverlayIsOpen(1);
        bool Sw = Open || (Idx == PK_Start && UTSplit_OverlayMainMenuReady()) || (IsRepeat && (gSlateSwallowed[Cid] & Bit));
        if (!IsRepeat) { if (Sw) gSlateSwallowed[Cid] |= Bit; else gSlateSwallowed[Cid] &= ~Bit; }
        if (!IsRepeat && (gSlateLogged < 40 || LogAllowed()))
        {
            ++gSlateLogged;
            UTSplit_Log(L"slate: pad %d %s pressed at the main menu -> %s", Cid, kNames[Idx], Sw ? (Open ? L"kept from UT (our page is open)"
                        : L"kept from UT (opens our page)") : L"UT");
        }
        if (Sw) return true;
    }
    if (Idx >= PK_NUM_AXES && SlateMatchRoute(Cid))
        return SlateInMatch(Cid, Idx, IsRepeat ? 2 : 0, 0.f, [&] { return pOrigSlateDown(This, KeyName, Cid, IsRepeat); });
    return pOrigSlateDown(This, KeyName, Cid, IsRepeat);
}

static bool HookSlateUp(void* This, uint64_t KeyName, int Cid, bool IsRepeat)
{
    if (DropRealPad()) return true;
    int Idx = SlateKey(KeyName);
    if (Idx >= PK_NUM_AXES && Cid >= 0 && Cid < UTS_MAX_PADS && (gSlateSwallowed[Cid] & (1ull << Idx)))
    {
        gSlateSwallowed[Cid] &= ~(1ull << Idx);   // a release follows its press (also after leaving the main menu)
        return true;
    }
    if (Idx >= PK_NUM_AXES && SlateMatchRoute(Cid))
        return SlateInMatch(Cid, Idx, 1, 0.f, [&] { return pOrigSlateUp(This, KeyName, Cid, IsRepeat); });
    return pOrigSlateUp(This, KeyName, Cid, IsRepeat);
}

static bool HookSlateAxis(void* This, uint64_t KeyName, int Cid, float Value)
{
    if (DropRealPad()) return true;
    int Idx = SlateKey(KeyName);
    if (Idx >= 0 && Idx < PK_NUM_AXES && SlateGate(Cid) && UTSplit_OverlayIsOpen(1)) return true;
    if (Idx >= 0 && Idx < PK_NUM_AXES && SlateMatchRoute(Cid))
        return SlateInMatch(Cid, Idx, -1, Value, [&] { return pOrigSlateAxis(This, KeyName, Cid, Value); });
    return pOrigSlateAxis(This, KeyName, Cid, Value);
}

// 0.0.0.21: FSlateApplication::OnKeyDown / OnKeyUp (int32 KeyCode = the Windows virtual key, uint32 CharacterCode, bool
// IsRepeat); same 'this' (the message-handler sub-object) as the controller events above.
typedef bool (*SlateKeyVK_t)(void* This, int KeyCode, uint32_t CharCode, bool IsRepeat);
static SlateKeyVK_t pOrigSlateKeyDown, pOrigSlateKeyUp, pSlateKeyDownEntry, pSlateKeyUpEntry;
static bool HookSlateKeyDown(void* This, int KeyCode, uint32_t CharCode, bool IsRepeat)
{
    const int i = KbIndexVK(KeyCode);
    if (i >= 0 && MenuKeyboard(i, IsRepeat ? 2 : 0, L"Slate")) return true;
    return pOrigSlateKeyDown(This, KeyCode, CharCode, IsRepeat);
}
static bool HookSlateKeyUp(void* This, int KeyCode, uint32_t CharCode, bool IsRepeat)
{
    const int i = KbIndexVK(KeyCode);
    if (i >= 0 && MenuKeyboard(i, 1, L"Slate")) return true;
    return pOrigSlateKeyUp(This, KeyCode, CharCode, IsRepeat);
}

bool Input_AnyPadConnected()
{
    for (int s = 0; s < 4; ++s) if (gXPad[s].Connected) return true;
    return false;
}

// 0.0.0.19: one log line per call: what XInput reports per slot and whether a Steam virtual pad is likely (Austin's slot 1
// in the 0.0.0.18 test never produced an event: a real second pad or Steam Input's virtual one?).
void Input_PadCensus(const wchar_t* Why)
{
    wchar_t Line[1024]; size_t L = 0;
    auto Add = [&](const wchar_t* Fmt, auto... A) { if (L < _countof(Line)) { int N = _snwprintf_s(Line + L, _countof(Line) - L, _TRUNCATE, Fmt, A...); L = N < 0 ? _countof(Line) : L + N; } };
    bool SteamPad = false;
    for (int s = 0; s < 4; ++s)
    {
        FXState St = {};
        bool Conn = pXGetState && pXGetState((DWORD)s, &St) == 0;
        Add(L"%sslot %d ", s ? L" | " : L"", s);
        if (!Conn) { Add(L"empty"); continue; }
        int Own = Players_OwnerSlot(s);
        Add(L"connected, %s (engine id %d)", Own ? (Own == 1 ? L"P1" : Own == 2 ? L"P2" : Own == 3 ? L"P3" : L"P4") : L"no player", Players_EngineControllerId(s));
        FXCapsEx C = {};
        if (pXGetCapsEx && pXGetCapsEx(1, (DWORD)s, 0, &C) == 0)
        {
            Add(L", type %u subtype %u flags 0x%x VID %04X PID %04X", C.Type, C.SubType, C.Flags, C.VendorId, C.ProductId);
            if (C.VendorId == 0x28DE) { Add(L" (Valve: Steam virtual pad)"); SteamPad = true; }
            else if (!C.VendorId && !C.ProductId) Add(L" (no VID/PID: virtual?)");
        }
        else if (pXGetCaps && pXGetCaps((DWORD)s, 0, &C) == 0) Add(L", type %u subtype %u flags 0x%x", C.Type, C.SubType, C.Flags);
        else Add(L", capabilities unavailable");
        if (St.Gamepad.wButtons || St.Gamepad.sThumbLX > 8000 || St.Gamepad.sThumbLX < -8000 || St.Gamepad.sThumbLY > 8000 || St.Gamepad.sThumbLY < -8000)
            Add(L", input held now (buttons %04x LX %d LY %d)", St.Gamepad.wButtons, St.Gamepad.sThumbLX, St.Gamepad.sThumbLY);
    }
    bool SteamRunning = false;
    HANDLE Snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (Snap != INVALID_HANDLE_VALUE)
    {
        PROCESSENTRY32W E = { sizeof(E) };
        for (BOOL Ok = Process32FirstW(Snap, &E); Ok; Ok = Process32NextW(Snap, &E))
            if (!_wcsicmp(E.szExeFile, L"steam.exe")) { SteamRunning = true; break; }
        CloseHandle(Snap);
    }
    bool Overlay = GetModuleHandleW(L"GameOverlayRenderer64.dll") != nullptr;
    UTSplit_Log(L"pads: census (%s): %s; Steam %s, Steam overlay %s in UT%s", Why, Line, SteamRunning ? L"running" : L"not running",
                Overlay ? L"loaded (launched through Steam)" : L"not loaded",
                SteamPad ? L"; a Steam virtual pad (Steam Input) holds a slot" : (Overlay ? L"; Steam Input may add a virtual pad" : L""));
}

// Console (after "utsplit."): xkey <slot> <button> <0|1> | xaxis <slot> <LX|LY|RX|RY> <value> | xclear [slot] | xstate |
//   injectaxis <pad> <axis> <value> (engine InputAxis) | slatekey <id> <button> <0|1> (FSlateApplication, as UE's XInput does) |
//   slateaxis <id> <LX|LY|RX|RY|LT|RT> <value> (FSlateApplication::OnControllerAnalog) | padcensus | slatefocus
bool Input_Exec(const wchar_t* Rest)
{
    auto Starts = [](const wchar_t* S, const wchar_t* P) { return _wcsnicmp(S, P, wcslen(P)) == 0; };
    int Slot = 0; wchar_t K[64] = L""; float V = 0.f;
    if (Starts(Rest, L"xkey "))
    {
        int Key = -1;
        if (swscanf_s(Rest + 5, L"%d %63s %f", &Slot, K, (unsigned)_countof(K), &V) == 3) Key = Input_KeyFromName(K);
        if (Slot < 0 || Slot > 3 || Key < PK_NUM_AXES) { UTSplit_Log(L"usage: utsplit.xkey <slot 0..3> <A|B|X|Y|LB|RB|LT|RT|Back|Start|Up|Down|Left|Right|L3|R3> <0|1|2 tap|ms tap>"); return true; }
        gXS[Slot].Touched = true;
        if (V != 0.f) gXS[Slot].Keys |= 1ull << Key; else gXS[Slot].Keys &= ~(1ull << Key);
        if (V >= 2.f)   // a tap: released by the poll after V ms (2 = 100 ms)
        {
            gXS[Slot].TapKeys |= 1ull << Key;
            gXS[Slot].TapUntil = GetTickCount64() + (ULONGLONG)(V > 2.f ? V : 100.f);
        }
        UTSplit_Log(L"xinput: synthetic slot %d %s %s", Slot, kLabels[Key], V >= 2.f ? L"tap" : V != 0.f ? L"down" : L"up");
        return true;
    }
    if (Starts(Rest, L"xaxis "))
    {
        int A = -1, Ms = 0;
        if (swscanf_s(Rest + 6, L"%d %63s %f %d", &Slot, K, (unsigned)_countof(K), &V, &Ms) >= 3)
            A = !_wcsicmp(K, L"LX") ? 0 : !_wcsicmp(K, L"LY") ? 1 : !_wcsicmp(K, L"RX") ? 2 : !_wcsicmp(K, L"RY") ? 3 : -1;
        if (Slot < 0 || Slot > 3 || A < 0) { UTSplit_Log(L"usage: utsplit.xaxis <slot 0..3> <LX|LY|RX|RY> <-1..1> (LY/RY + = up)"); return true; }
        gXS[Slot].Touched = true;
        gXS[Slot].AxSet[A] = V != 0.f;
        gXS[Slot].Ax[A] = V < -1.f ? -1.f : (V > 1.f ? 1.f : V);
        gXS[Slot].AxUntil[A] = (V != 0.f && Ms > 0) ? GetTickCount64() + (ULONGLONG)Ms : 0;   // optional: centred again after Ms
        UTSplit_Log(L"xinput: synthetic slot %d %s %.2f", Slot, K, V);
        return true;
    }
    if (Starts(Rest, L"xdisconnect"))   // 0.0.0.21: utsplit.xdisconnect <slot 0..3> [ms] (0 = end it; default 60000)
    {
        int Ms = 60000;
        int N = swscanf_s(Rest + 11, L"%d %d", &Slot, &Ms);
        if (N < 1 || Slot < 0 || Slot > 3) { UTSplit_Log(L"usage: utsplit.xdisconnect <slot 0..3> [ms, 0 = reconnect now; default 60000]"); return true; }
        gXForceOffUntil[Slot] = Ms > 0 ? GetTickCount64() + (ULONGLONG)Ms : 1;   // 1 = already over: the next poll ends it
        UTSplit_Log(L"xinput: slot %d forced empty for %d ms (utsplit.xdisconnect)", Slot, Ms > 0 ? Ms : 0);
        return true;
    }
    if (Starts(Rest, L"xclear"))
    {
        int From = 0, To = 3;
        if (swscanf_s(Rest + 6, L"%d", &Slot) == 1 && Slot >= 0 && Slot <= 3) From = To = Slot;
        for (int s = From; s <= To; ++s) { gXS[s].Keys = 0; for (int a = 0; a < 4; ++a) { gXS[s].AxSet[a] = false; gXS[s].Ax[a] = 0.f; } gXS[s].Touched = false; }
        UTSplit_Log(L"xinput: synthetic state cleared (slots %d..%d)", From, To);
        return true;
    }
    if (Starts(Rest, L"xstate"))
    {
        for (int s = 0; s < 4; ++s)
            UTSplit_Log(L"xinput: slot %d connected %d (real %d) buttons %04x LX %d LY %d RX %d RY %d -> engine ControllerId %d, owner P%d%s", s,
                        gXPad[s].Connected ? 1 : 0, gXConn[s] ? 1 : 0, gXPad[s].Buttons, gXPad[s].LX, gXPad[s].LY, gXPad[s].RX, gXPad[s].RY,
                        Players_EngineControllerId(s), Players_OwnerSlot(s), s == Players_P1PadSlot() ? L" (player 1's pad)" : L"");
        return true;
    }
    if (Starts(Rest, L"injectaxis "))
    {
        int Key = -1;
        if (swscanf_s(Rest + 11, L"%d %63s %f", &Slot, K, (unsigned)_countof(K), &V) == 3) Key = Input_KeyFromName(K);
        if (Key < 0 || Key >= PK_NUM_AXES) { UTSplit_Log(L"usage: utsplit.injectaxis <pad> <Gamepad_LeftX|LX|...> <value>"); return true; }
        Input_InjectPadAxis(Slot, Key, V);
        return true;
    }
    if (Starts(Rest, L"slatekey "))
    {
        int Key = -1;
        if (swscanf_s(Rest + 9, L"%d %63s %f", &Slot, K, (unsigned)_countof(K), &V) == 3) Key = Input_KeyFromName(K);
        void* App = pSlateApp ? *pSlateApp : nullptr;
        if (Key < PK_NUM_AXES || !App || !pSlateDownEntry) { UTSplit_Log(L"usage: utsplit.slatekey <id> <button> <0|1> (Slate app %p)", App); return true; }
        uint64_t N = 0; memcpy(&N, &gKeyFNames[Key], sizeof(N));
        gSlateSynth = true;
        bool R = (V != 0.f ? pSlateDownEntry : pSlateUpEntry)((uint8_t*)App + OFF_SlateApp_MsgHandler, N, Slot, false);
        gSlateSynth = false;
        UTSplit_Log(L"slate: synthetic %s %s (id %d) -> %d", kNames[Key], V != 0.f ? L"pressed" : L"released", Slot, R ? 1 : 0);
        return true;
    }
    if (Starts(Rest, L"slateaxis "))
    {
        int Key = -1;
        if (swscanf_s(Rest + 10, L"%d %63s %f", &Slot, K, (unsigned)_countof(K), &V) == 3)
        {
            Key = !_wcsicmp(K, L"LT") ? PK_LeftTriggerAxis : !_wcsicmp(K, L"RT") ? PK_RightTriggerAxis : Input_KeyFromName(K);
        }
        void* App = pSlateApp ? *pSlateApp : nullptr;
        if (Key < 0 || Key >= PK_NUM_AXES || !App || !pSlateAxisEntry) { UTSplit_Log(L"usage: utsplit.slateaxis <id> <LX|LY|RX|RY|LT|RT> <value> (XInput sign: + = up; Slate app %p)", App); return true; }
        uint64_t N = 0; memcpy(&N, &gKeyFNames[Key], sizeof(N));
        gSlateSynth = true;
        bool R = pSlateAxisEntry((uint8_t*)App + OFF_SlateApp_MsgHandler, N, Slot, V);
        gSlateSynth = false;
        UTSplit_Log(L"slate: synthetic %s %.2f (id %d) -> %d", kNames[Key], V, Slot, R ? 1 : 0);
        return true;
    }
    if (Starts(Rest, L"slatevk "))   // 0.0.0.21: utsplit.slatevk <virtual key, e.g. 112 = F1> <0|1> through FSlateApplication::OnKeyDown/Up
    {
        int Vk = 0;
        void* App = pSlateApp ? *pSlateApp : nullptr;
        if (swscanf_s(Rest + 8, L"%d %f", &Vk, &V) != 2 || Vk <= 0 || Vk > 255 || !App || !pSlateKeyDownEntry || !pSlateKeyUpEntry)
        {
            UTSplit_Log(L"usage: utsplit.slatevk <virtual key 1..255, F1 = 112> <0|1> (Slate app %p, OnKeyDown %p)", App, pSlateKeyDownEntry);
            return true;
        }
        bool R = (V != 0.f ? pSlateKeyDownEntry : pSlateKeyUpEntry)((uint8_t*)App + OFF_SlateApp_MsgHandler, Vk, 0, false);
        UTSplit_Log(L"slate: synthetic key vk %d %s -> %d", Vk, V != 0.f ? L"down" : L"up", R ? 1 : 0);
        return true;
    }
    if (Starts(Rest, L"padcensus")) { Input_PadCensus(L"console"); return true; }
    if (Starts(Rest, L"slatefocus")) { for (int u = 1; u < 4; ++u) FocusUserToViewport(u); UTSplit_Log(L"slate: users 1-3 focused on the game viewport (console)"); return true; }
    return false;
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
    for (int i = 0; i < kNumKbKeys; ++i)   // 0.0.0.21: keyboard keys of the main-menu page (EKeys::F1, Up, ...)
    {
        FNameOut N = {};
        pFNameCtor(&N, kKbKeys[i].Name, 0 /*FNAME_Find*/);
        memcpy(&gKbFNames[i], &N, sizeof(FNameRaw));
        if (!*(uint32_t*)gKbFNames[i].B && !*(uint32_t*)(gKbFNames[i].B + 4)) UTSplit_Log(L"input: key FName %s not found", kKbKeys[i].Name);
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
    // 0.0.0.17: XInput poll + Slate gate (both optional: without them the main menu falls back to the viewport hooks only)
    HMODULE X = LoadLibraryW(L"xinput1_4.dll");
    if (!X) X = LoadLibraryW(L"xinput1_3.dll");
    if (!X) X = LoadLibraryW(L"xinput9_1_0.dll");
    pXGetState = X ? (XGetState_t)GetProcAddress(X, "XInputGetState") : nullptr;
    HMODULE Sl = GetModuleHandleW(L"UE4-Slate-Win64-Shipping.dll");
    pSlateDownEntry = pOrigSlateDown = Sl ? (SlateBtn_t)GetProcAddress(Sl, "?OnControllerButtonPressed@FSlateApplication@@UEAA_NVFName@@H_N@Z") : nullptr;
    pSlateUpEntry = pOrigSlateUp = Sl ? (SlateBtn_t)GetProcAddress(Sl, "?OnControllerButtonReleased@FSlateApplication@@UEAA_NVFName@@H_N@Z") : nullptr;
    pSlateAxisEntry = pOrigSlateAxis = Sl ? (SlateAxis_t)GetProcAddress(Sl, "?OnControllerAnalog@FSlateApplication@@UEAA_NVFName@@HM@Z") : nullptr;
    pSlateFocusGV = Sl ? (SlateFocusGV_t)GetProcAddress(Sl, "?SetUserFocusToGameViewport@FSlateApplication@@QEAAXIW4EFocusCause@@@Z") : nullptr;
    pXGetCaps = X ? (XGetCaps_t)GetProcAddress(X, "XInputGetCapabilities") : nullptr;
    pXGetCapsEx = X ? (XGetCapsEx_t)GetProcAddress(X, (LPCSTR)108) : nullptr;   // XInputGetCapabilitiesEx (xinput1_4, by ordinal): VID/PID
    pSlateApp = Sl ? (void**)GetProcAddress(Sl, "?CurrentApplication@FSlateApplication@@0V?$TSharedPtr@VFSlateApplication@@$0A@@@A") : nullptr;
    int S1 = -1, S2 = -1, S3 = -1;
    if (pOrigSlateDown && pOrigSlateUp && pOrigSlateAxis)
    {
        S1 = funchook_prepare(Hooks, (void**)&pOrigSlateDown, (void*)&HookSlateDown);
        S2 = funchook_prepare(Hooks, (void**)&pOrigSlateUp, (void*)&HookSlateUp);
        S3 = funchook_prepare(Hooks, (void**)&pOrigSlateAxis, (void*)&HookSlateAxis);
    }
    // 0.0.0.21: keyboard (F1 opens / closes the Splitscreen page at the main menu); optional: the viewport hook sees it otherwise
    pSlateKeyDownEntry = pOrigSlateKeyDown = Sl ? (SlateKeyVK_t)GetProcAddress(Sl, "?OnKeyDown@FSlateApplication@@UEAA_NHI_N@Z") : nullptr;
    pSlateKeyUpEntry = pOrigSlateKeyUp = Sl ? (SlateKeyVK_t)GetProcAddress(Sl, "?OnKeyUp@FSlateApplication@@UEAA_NHI_N@Z") : nullptr;
    int K1 = -1, K2 = -1;
    if (pOrigSlateKeyDown && pOrigSlateKeyUp)
    {
        K1 = funchook_prepare(Hooks, (void**)&pOrigSlateKeyDown, (void*)&HookSlateKeyDown);
        K2 = funchook_prepare(Hooks, (void**)&pOrigSlateKeyUp, (void*)&HookSlateKeyUp);
    }
    UTSplit_Log(L"input: Slate keyboard (F1 at the main menu) prepare OnKeyDown=%d OnKeyUp=%d", K1, K2);
    UTSplit_Log(L"input: XInputGetState %p (main-menu poll %s); Slate gate prepare pressed=%d released=%d analog=%d (app %p); "
                L"SetUserFocusToGameViewport %p; XInputGetCapabilities %p Ex %p", pXGetState,
                pXGetState ? L"on" : L"OFF", S1, S2, S3, pSlateApp, pSlateFocusGV, pXGetCaps, pXGetCapsEx);
    return (R1 == 0 && R2 == 0) ? 0 : -2;
}
