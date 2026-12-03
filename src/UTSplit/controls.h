// UTSplit M2 T3 — per-player Controls page and Button bindings page (DESIGN.md §5.3, reference §3.2/§3.3).
//
// Profile fields (profiles.h FUTSProfile): DeadZone, CrouchToggle, HasBinds + Bind[] (stored as `bind <Gamepad_Key>
// "<GameActionTag>"` lines). The pad table is applied per player: the player's own UUTProfileSettings::GameActions
// (GamepadKey of each action) is rewritten and UUTProfileSettings::ApplyInputSettings(LP) rebuilds THAT PC's
// PlayerInput mappings; crouch toggle renames that PlayerInput's pad "Crouch" mappings to UT's bound "ToggleCrouch"
// action; the deadzone is UPlayerInput::SetAxisProperties on the four stick axes of that PlayerInput.
#pragma once
#include <stddef.h>
#include "profiles.h"

void Controls_Defaults(FUTSProfile& P);
void Controls_AimDefaults(FUTSProfile& P);   // M3 aim-feel fields only (reference §2.2 defaults)
bool Controls_ParseKV(FUTSProfile& P, const wchar_t* Kw, const wchar_t* Val, const wchar_t* Rest, bool* Bad);   // true = ours
void Controls_ParseDone(FUTSProfile& P);   // after a file was read
void Controls_SaveText(const FUTSProfile& P, wchar_t* Out, size_t Count);   // appends our lines
// From profiles.cpp ApplyFields (slots 2..4): ProfileObj = that player's UUTProfileSettings (or null), PI = PC's PlayerInput.
// 0.0.0.19 slot 1 (Player 1 on Guest / named): live PlayerInput only; UT's GameActions are put back after ApplyInputSettings.
void Controls_Apply(int Slot, void* LP, void* ProfileObj, void* PC, void* PI, const wchar_t* Why);
void Controls_P1Restore(void* LP, void* ProfileObj, void* PC, void* PI);   // 0.0.0.19: P1 back on UT's own binds / deadzones
void Controls_Init();                       // resolve exports, register the pages (call after Overlay_Prepare)
void Controls_P1Tick();                     // 0.0.0.10: P1 on a pad: live RB-next / LB-previous swap (1 Hz check), UT's own only;
                                            // 0.0.0.19: every frame Profiles_Watch(1) (Player 1's Guest / named profile)
bool Controls_Exec(const wchar_t* Rest);    // utsplit.binds: log every player's pad table and P1's
