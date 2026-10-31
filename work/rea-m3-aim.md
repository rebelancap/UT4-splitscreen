# REA / Ghidra findings for M3 part A (aim feel, aim assist) — 2026-10-31

Targets: shipped `UE4-UnrealTournament-Win64-Shipping.dll` (sha256 a775de34…6485, Ghidra 12.1.4 via REA, fresh
import; the old `work/rea/ut-game-dll.rea-snapshot` no longer validates) and the export lists in `work/rea/*.txt`.

## Raw offsets (Ghidra)

| Field | Offset | Evidence |
|---|---|---|
| `AUTHUD::bShowComsMenu` (bool, not a UPROPERTY) | +0x9c1 | `AUTHUD::ToggleComsMenu` @0x1802ddf70: `MOV byte ptr [RBX + 0x9c1], SIL` |
| `AUTHUD::bShowWeaponWheel` | +0x9c2 | `AUTHUD::ToggleWeaponWheel` @0x1802de3c0: `MOV byte ptr [RCX + 0x9c2], DL` |
| `AUTHUD::bShowDropMenu` | +0x9c3 | next declared bool in UTHUD.h (comms, wheel, drop are consecutive); not separately disassembled |

## Calling conventions checked

- `AUTPlayerController::LineOfSightTo(const AActor* Other, FVector ViewPoint, bool bAlwaysCheck)` @0x1803fdab0
  (export `?LineOfSightTo@AUTPlayerController@@UEBA_NPEBVAActor@@UFVector@@_N@Z`): ViewPoint arrives as a pointer to the
  caller's copy (12-byte struct by reference) and the callee **writes into it** when it is zero (eye point fallback) —
  pass a scratch copy. It builds `FCollisionQueryParams("LineOfSight", true, Pawn)`, ignores Other, traces
  `LineTraceSingleByChannel(ECC_Visibility)` to `Other->GetTargetLocation()`, then (UTCharacter) to the head; returns
  true when visible. Safe to call from the game thread with any PC.
- `APlayerController::AddYawInput/AddPitchInput(float)` exported (`UEAAXM@Z`), not overridden in UT;
  `AUTPlayerController::TurnAtRate` = `AddYawInput(Rate * BaseTurnRate * World->GetDeltaSeconds())` (source). The engine
  multiplies by `InputYawScale` / `InputPitchScale` (UPROPERTY config; UT DefaultGame.ini 2 / -2, read at runtime).
  `AUTPlayerController::UpdateRotation` only rescales RotationInput when `UUTPlayerInput::AccelerationPower > 0`
  (mouse acceleration, default 0).
- Other exports used, all plain (no overrides in UT's export table): `APlayerController::GetPlayerViewPoint`,
  `APlayerCameraManager::GetFOVAngle/SetFOV/UnlockFOV`, `AActor::K2_GetActorLocation` (FVector via hidden return
  pointer, RDX), `AController::GetPawn/SetControlRotation`, `AUTCharacter::IsDead`, `UWorld::GetNetMode/IsPaused/
  GetDeltaSeconds/GetGameState`.

## Reflected (UPROPERTY, read at runtime with FindPropertyByName; values logged by 0.0.0.8)

APlayerController InputYawScale +0x584, InputPitchScale +0x588, MyHUD +0x418, PlayerCameraManager +0x420;
AController ControlRotation +0x3b8, PlayerState +0x3a8; APlayerCameraManager DefaultFOV +0x3a0;
AGameStateBase PlayerArray +0x3a0; AActor Owner +0x98; APawn PlayerState +0x3a8.

## Runtime-verified (work/m3/aim/run1, run2a)

- UGameViewportClient::Tick's DeltaSeconds equals `UWorld::GetDeltaSeconds()` at game speed 100 % (both 0.0083 at 120 fps).
- deg applied by us = control-rotation change (e.g. 101.25 applied / 100.41 seen; the last frame is still pending in
  RotationInput when the test ends).
- `GetFOVAngle` follows `SetFOV(40)` at once (40.0) with DefaultFOV 100: zoom factor tan20/tan50 = 0.305 measured.
- `UWorld::GetNetMode` = 0 in an agent standalone match.
