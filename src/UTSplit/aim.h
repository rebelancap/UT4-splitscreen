// UTSplit M3 — right-stick aim feel and aim assist for pad players (DESIGN.md §9, reference §2.2/§6).
//
// The InputAxis hook stores the raw right stick of a joined pad (input.cpp FPadState::Axis) and hands the engine a centred
// value, so UT's own TurnRate/LookUpRate path never turns the pad player. Every frame (viewport Tick) Aim_Tick runs the
// reference model per player — radial inner/outer deadzone, curve, turn boost, zoom factor, smoothing, then aim assist —
// and calls the exported APlayerController::AddYawInput/AddPitchInput on that player's PC (deg = rate x DeltaTime,
// divided by the PC's InputYawScale/InputPitchScale, which AddYawInput multiplies back in).
#pragma once

void Aim_Init();                         // resolve exports + reflected offsets; wires the overlay marker (call after Overlay_Prepare)
// From input.cpp for Gamepad_RightX/RightY of a pad whose owner is Slot (1..4):
//   0 = not ours (normal path), 1 = ours (the engine gets a centred stick), 2 = ours but UT's radial menu (weapon wheel,
//   comms, drop) is open: pass the raw value to UT and do not turn.
int  Aim_AxisRoute(int Slot);
void Aim_Tick(void* GI, void* World, float DeltaSeconds);   // from the viewport Tick hook, every frame
int  Aim_AssistGate();                   // 0 allowed, 1 not a local game (client), 2 host switch off
bool Aim_Exec(const wchar_t* Rest);      // utsplit.aim* console commands (see aim.cpp)
