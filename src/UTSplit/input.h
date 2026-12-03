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
