// UTSplit M1 T1 — gamepad input hooks (UGameViewportClient::InputKey / InputAxis) and per-pad state.
#pragma once
#include <stdint.h>
#include <windows.h>
#include "funchook.h"

// Pads are indexed by the ControllerId the engine passes to UGameViewportClient::InputKey, i.e. the
// XInput slot BEFORE the engine applies bOffsetPlayerGamepadIds ("raw pad id").
enum { UTS_MAX_PADS = 8 };

// Gamepad keys we track (names = EKeys::Gamepad_* FNames in InputCore, 4.15).
enum EPadKey
{
    PK_LeftX, PK_LeftY, PK_RightX, PK_RightY, PK_LeftTriggerAxis, PK_RightTriggerAxis,   // axes (first 6)
    PK_LeftThumbstick, PK_RightThumbstick, PK_Back /*Special_Left*/, PK_Start /*Special_Right*/,
    PK_A, PK_B, PK_X, PK_Y, PK_LB, PK_RB, PK_LT, PK_RT,
    PK_DPadUp, PK_DPadDown, PK_DPadRight, PK_DPadLeft,
    PK_LSUp, PK_LSDown, PK_LSRight, PK_LSLeft, PK_RSUp, PK_RSDown, PK_RSRight, PK_RSLeft,
    PK_COUNT
};
enum { PK_NUM_AXES = 6 };

struct FPadState
{
    uint64_t  Down;                 // bit per EPadKey (buttons)
    ULONGLONG DownMs[PK_COUNT];     // GetTickCount64 at the last press
    ULONGLONG LastRealMs;           // last press / repeat / axis beyond 0.3 (0 = never)
    ULONGLONG LastEventMs;
    float     Axis[PK_NUM_AXES];
    uint32_t  Events;               // presses seen
};

bool             Input_Init();                         // resolve exports + key FNames (call before PrepareHooks)
int              Input_PrepareHooks(funchook_t* Hooks); // 0 = both hooks prepared
void             Input_SetViewportClient(void* VC);     // for the engine-path injection
const FPadState* Input_Pad(int Pad);
bool             Input_IsDown(int Pad, int Key);
int              Input_KeyFromName(const wchar_t* Name);   // full EKeys name or short label (A, B, X, Y, LB, RB, LT, RT, Back, Start)
const wchar_t*   Input_KeyName(int Key);                    // "Gamepad_FaceButton_Bottom"
const wchar_t*   Input_KeyLabel(int Key);                   // "A"

// Synthetic events (console / scripted runs). ViaEngine = call the engine's (hooked) UGameViewportClient::InputKey
// with a real FViewport, so the event takes the same route as a pad; otherwise call our handler directly.
void             Input_SyntheticKey(int Pad, int Key, bool Pressed, bool ViaEngine);
void             Input_SyntheticAxis(int Pad, int Key, float Value);
void             Input_ReleaseToGame(int Pad, int Key);   // 0.0.0.12: a release straight to UT (not through our hook)
void             Input_InjectKbm(const wchar_t* KeyName, float Value, bool Axis);   // M3: ControllerId 0 key/axis via the engine path
void             Input_InjectPadAxis(int Pad, int Key, float Value);   // 0.0.0.17: a pad axis (raw pad id) via the engine path (utsplit.injectaxis)

// 0.0.0.17: XInput slots 0..3 read every viewport Tick (DESIGN §4.6). At the main menu UT's Slate widgets consume pad input
// before UGameViewportClient::InputKey, so there the poll is the pad input: press/release edges and the left stick go into
// the same handler as the hooks (Start opens the Splitscreen page, d-pad/stick/A/B drive it). Real pads count only while the
// game window is in front; `utsplit.xkey` / `utsplit.xaxis` add synthetic state (any time; in a match they go through the
// engine InputKey/InputAxis path like UE's own XInput reader). The poll also reports pad (dis)connection (Player 1's pad).
struct FUTSXPad { bool Connected; uint16_t Buttons; uint8_t LT, RT; int16_t LX, LY, RX, RY; };
void             Input_XTick(bool MenuWorld);
bool             Input_XPad(int Slot, FUTSXPad* Out);   // last polled state (real pad merged with utsplit.xkey/xaxis); false = none
bool             Input_Exec(const wchar_t* Rest);        // utsplit.xkey / xaxis / xstate / injectaxis / slatekey / slateaxis / padcensus
void             Input_PadCensus(const wchar_t* Why);     // 0.0.0.19: one log line: XInput slots (VID/PID), local players, Steam
bool             Input_AnyPadConnected();                 // 0.0.0.21: an XInput slot 0..3 reads a pad (real or utsplit.xkey)
