// UTSplit M3 — right-stick aim feel + aim assist. See aim.h and docs/DESIGN.md §9.
//
// Engine pieces (all exported, verified in work/rea-m3-aim.md):
//   APlayerController::AddYawInput/AddPitchInput(float)       RotationInput += v * InputYawScale / InputPitchScale (UT: 2 / -2)
//   APlayerController::GetPlayerViewPoint(FVector&, FRotator&) camera location/rotation of that player
//   APlayerCameraManager::GetFOVAngle()                       current FOV (LockedFOV when a zoom locks it)
//   AUTPlayerController::LineOfSightTo(Other, FVector, bool)   trace from the given view point to Other (body, then head)
//   AActor::K2_GetActorLocation(), AController::GetPawn(), AUTCharacter::IsDead(), UWorld::IsPaused (net mode via Net_Mode())/GetDeltaSeconds
// Fields by UE reflection (UPROPERTY): APlayerController InputYawScale/InputPitchScale/MyHUD/PlayerCameraManager,
//   AController ControlRotation/PlayerState, APlayerCameraManager DefaultFOV, AGameStateBase PlayerArray, AActor Owner.
// Raw offsets (Ghidra, DESIGN §1.5): AUTHUD bShowComsMenu +0x9c1 / bShowWeaponWheel +0x9c2 / bShowDropMenu +0x9c3;
//   AUTPlayerState::Team +0x440, AUTTeamInfo::TeamIndex +0x390 (M1).

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <math.h>

#include "aim.h"
#include "input.h"
#include "players.h"
#include "profiles.h"
#include "controls.h"
#include "overlay.h"
#include "settings.h"
#include "net.h"

namespace
{
struct alignas(8) FNameOut { uint8_t B[16]; };
struct FVec { float X, Y, Z; };
struct FRot { float Pitch, Yaw, Roll; };
struct FArray { void** Data; int32_t Num, Max; };

typedef void  (*FNameCtor_t)(FNameOut* This, const wchar_t* Name, int FindType);
typedef void* (*FindProp_t)(const void* Struct, uint64_t Name);
typedef int   (*PropOffset_t)(const void* Prop);
typedef bool  (*IsChildOf_t)(const void* Struct, const void* Other);
typedef void* (*StaticClass_t)();
typedef void  (*PCFloat_t)(void* PC, float V);
typedef void  (*ViewPoint_t)(const void* PC, FVec* Loc, FRot* Rot);
typedef float (*CamFloat_t)(const void* Cam);
typedef void  (*CamSetFOV_t)(void* Cam, float Fov);
typedef void  (*CamVoid_t)(void* Cam);
typedef bool  (*LOS_t)(const void* PC, const void* Other, FVec* ViewPoint, bool bAlwaysCheck);
typedef FVec* (*ActorLoc_t)(const void* Actor, FVec* Ret);
typedef void* (*GetPawn_t)(const void* Controller);
typedef bool  (*CharBool_t)(const void* Char);
typedef bool  (*WorldBool_t)(const void* World);
typedef float (*WorldFloat_t)(const void* World);
typedef void* (*WorldGS_t)(const void* World);
typedef void  (*SetCtlRot_t)(void* Controller, const FRot* Rot);

FNameCtor_t pFNameCtor; FindProp_t pFindProp; PropOffset_t pPropOffset; IsChildOf_t pIsChildOf;
StaticClass_t pClsPC, pClsCtl, pClsCam, pClsGS, pClsActor, pClsPawn, pClsUTChar, pClsUTPS, pClsUTHUD;
PCFloat_t pAddYaw, pAddPitch;
ViewPoint_t pViewPoint;
CamFloat_t pGetFOV; CamSetFOV_t pSetFOV; CamVoid_t pUnlockFOV;
LOS_t pLOS;
ActorLoc_t pActorLoc;
GetPawn_t pGetPawn;
CharBool_t pIsDead;
WorldBool_t pIsPaused; WorldFloat_t pWorldDelta; WorldGS_t pGetGS;
SetCtlRot_t pSetCtlRot;

bool gReady = false, gAssistReady = false;
int oYawScale = -1, oPitchScale = -1, oMyHUD = -1, oCam = -1, oCtlRot = -1, oCtlPS = -1, oDefFOV = -1, oPlayerArray = -1, oOwner = -1,
    oPawnPS = -1;
const size_t OFF_UObject_Class = 0x10;
const size_t OFF_UPlayer_PlayerController = 0x30;
const size_t OFF_UTHUD_bShowComsMenu = 0x9c1;      // AUTHUD::ToggleComsMenu    @0x1802ddf70 writes [this+0x9c1]
const size_t OFF_UTHUD_bShowWeaponWheel = 0x9c2;   // AUTHUD::ToggleWeaponWheel @0x1802de3c0 writes [this+0x9c2]
const size_t OFF_UTHUD_bShowDropMenu = 0x9c3;      // next bool in UTHUD.h (bShowDropMenu); checked with the two above
const size_t OFF_UTPS_Team = 0x440;
const size_t OFF_UTTeam_TeamIndex = 0x390;

void* gWorld = nullptr;
int   gNetMode = -1;      // ENetMode of the current world (0 standalone, 1 dedicated, 2 listen, 3 client)
int   gLogMode = 0;       // utsplit.aimlog: 0 off, 1 every 250 ms while active
float gLastDt = 0.f;

struct FTest { bool Active; int Pad; ULONGLONG EndMs; FRot Before; float SumYaw, SumPitch; float MaxBoost; int Frames; };
struct FAimSlot
{
    float SmYaw, SmPitch;           // smoothed rates (deg/s)
    float BoostT;                   // seconds above 0.9 deflection
    float AssistW;                  // faded bubble weight 0..1
    ULONGLONG FlickUntil;
    void* Target; float TgtYaw, TgtPitch; bool TgtValid;
    void* LosActor; ULONGLONG LosMs; bool LosOk;
    ULONGLONG LogMs;
    bool  Active;                   // stick outside the inner deadzone last frame
    int   Mark;                     // marker shown (0/1/2)
    int   NameMark;                 // -1 unknown, 0 none, 1 " +" (Low), 2 " ++" (Standard) applied to the name
    int   GateLogged;
    bool  Wheel;
    float LastFactor, LastFollowYaw, LastFollowPitch, LastOff, LastBubble, LastDist;
    ULONGLONG WhyMs; int LastWhyCat;         // 0.0.0.19: aimlog "no target" reason (logged on a new kind of reason, else once a second)
    FTest Test;
};
FAimSlot gS[UTS_MAX_SLOTS + 1];

template <typename T>
bool Res(T& Out, const wchar_t* Mod, const char* Name)
{
    HMODULE M = GetModuleHandleW(Mod);
    Out = M ? (T)GetProcAddress(M, Name) : nullptr;
    if (!Out) UTSplit_Log(L"aim: MISSING export %S", Name);
    return Out != nullptr;
}
int Off(StaticClass_t Cls, const wchar_t* Name)
{
    FNameOut N = {};
    pFNameCtor(&N, Name, 0);
    uint64_t V; memcpy(&V, &N, 8);
    void* C = Cls ? Cls() : nullptr;
    void* P = (V && C) ? pFindProp(C, V) : nullptr;
    int O = P ? pPropOffset(P) : -1;
    if (O <= 0 || O > 0x4000) { UTSplit_Log(L"aim: property %s not found", Name); return -1; }
    return O;
}
bool IsA(const void* Obj, StaticClass_t Cls)
{
    if (!Obj || !Cls) return false;
    void* C = *(void**)((const uint8_t*)Obj + OFF_UObject_Class);
    return C && pIsChildOf(C, Cls());
}
template <typename T> T Fld(const void* Obj, int Off) { return *(const T*)((const uint8_t*)Obj + Off); }

const float kPi = 3.14159265f;
float Deg(float R) { return R * 180.f / kPi; }
float Rad(float D) { return D * kPi / 180.f; }
float Norm180(float A) { while (A > 180.f) A -= 360.f; while (A < -180.f) A += 360.f; return A; }
float Clamp(float V, float Lo, float Hi) { return V < Lo ? Lo : (V > Hi ? Hi : V); }

bool SlotHandled(int Slot)
{
    if (Slot < 1 || Slot > UTS_MAX_SLOTS) return false;
    if (Slot == 1) return Players_P1PadMode();   // P1 aims with its pad only in "Player 1 uses: Gamepad" (0.0.0.17: whichever slot)
    return true;
}

void* PCOf(int Slot)
{
    void* LP = Players_SlotLP(Slot);
    return LP ? *(void**)((uint8_t*)LP + OFF_UPlayer_PlayerController) : nullptr;
}

bool WheelOpen(void* PC)
{
    if (!PC || oMyHUD < 0) return false;
    void* HUD = Fld<void*>(PC, oMyHUD);
    if (!HUD || !IsA(HUD, pClsUTHUD)) return false;
    const uint8_t* H = (const uint8_t*)HUD;
    return H[OFF_UTHUD_bShowComsMenu] == 1 || H[OFF_UTHUD_bShowWeaponWheel] == 1 || H[OFF_UTHUD_bShowDropMenu] == 1;
}

int TeamOfPS(const void* PS)
{
    if (!PS || !IsA(PS, pClsUTPS)) return 255;
    void* Team = Fld<void*>(PS, (int)OFF_UTPS_Team);
    return Team ? *((const uint8_t*)Team + OFF_UTTeam_TeamIndex) : 255;
}

float CurveOf(int C, float M, float E)
{
    switch (C)
    {
    case 0: return M;
    case 1: return M * M;
    case 2: return M * M * (3.f - 2.f * M);   // dynamic: S-curve (smoothstep)
    default: return powf(M, E);
    }
}

FRot CtlRot(void* PC) { FRot R = {}; if (PC && oCtlRot > 0) memcpy(&R, (uint8_t*)PC + oCtlRot, sizeof(R)); return R; }

// 0.0.0.19 (Austin: "Standard does nothing"): range 1500 -> 3000 UU and bubble radius 72 -> 100 UU (UT4 fights are mostly
// 1000-3000 UU away; at 1500 UU the old bubble was 2.7 deg), Standard slowdown x0.45 -> x0.40 and follow 0.6 -> 0.75. Low unchanged.
const float kAssistSlow[3] = { 1.f, 0.64f, 0.40f };
const float kAssistFollow[3] = { 0.f, 0.375f, 0.75f };
const float kAssistRange = 3000.f;    // UU from the camera
const float kAssistRadius = 100.f;    // UU around the target's centre: bubble = atan(radius / dist), capped at 12 deg

// Best target for this player's view: alive non-teammate AUTCharacter within kAssistRange inside its bubble, line of sight.
// Why (optional): when there is none, the reason (aimlog "no target: ...").
void* FindTarget(int Slot, void* PC, const FVec& Cam, const FRot& View, float* OutOff, float* OutBubble, float* OutDist,
                 float* OutYaw, float* OutPitch, bool NeedLos, bool AnyAngle, bool Dbg = false, wchar_t* Why = nullptr, size_t WhyLen = 0, int* WhyCat = nullptr)
{
    FAimSlot& S = gS[Slot];
    if (Why && WhyLen) Why[0] = 0;
    void* GS = (gWorld && pGetGS) ? pGetGS(gWorld) : nullptr;
    if (!GS || oPlayerArray < 0) { if (Why) wcscpy_s(Why, WhyLen, L"no game state"); if (WhyCat) *WhyCat = 1; return nullptr; }
    FArray* PA = (FArray*)((uint8_t*)GS + oPlayerArray);
    if (!PA->Data || PA->Num <= 0 || PA->Num > 128)
    {
        if (Dbg) UTSplit_Log(L"aim: target scan: PlayerArray %d entries", PA->Num);
        if (Why) _snwprintf_s(Why, WhyLen, _TRUNCATE, L"PlayerArray has %d entries", PA->Num);
        if (WhyCat) *WhyCat = 2;
        return nullptr;
    }
    int NEnemy = 0, NRange = 0, NBubble = 0, NNoLos = 0;
    float NearDist = 1e9f, NearRatio = 1e9f, NearOff = 0.f, NearBub = 0.f;
    if (Dbg) UTSplit_Log(L"aim: target scan: %d player states, camera %.0f %.0f %.0f", PA->Num, Cam.X, Cam.Y, Cam.Z);
    void* Own = pGetPawn(PC);
    int MyTeam = oCtlPS > 0 ? TeamOfPS(Fld<void*>(PC, oCtlPS)) : 255;
    float CP = cosf(Rad(View.Pitch)), SP = sinf(Rad(View.Pitch)), CY = cosf(Rad(View.Yaw)), SY = sinf(Rad(View.Yaw));
    FVec F = { CP * CY, CP * SY, SP };
    void* Best = nullptr; float BestScore = 1e9f;
    for (int i = 0; i < PA->Num; ++i)
    {
        void* PS = PA->Data[i];
        if (!PS || oOwner < 0) continue;
        void* Ctl = Fld<void*>(PS, oOwner);
        void* Pawn = (Ctl && IsA(Ctl, pClsCtl)) ? pGetPawn(Ctl) : nullptr;
        bool Char = Pawn && IsA(Pawn, pClsUTChar);
        bool Dead = Char && pIsDead(Pawn);
        int T = TeamOfPS(PS);
        FVec L = {}; if (Char) pActorLoc(Pawn, &L);
        FVec D = { L.X - Cam.X, L.Y - Cam.Y, L.Z - Cam.Z };
        float Dist = sqrtf(D.X * D.X + D.Y * D.Y + D.Z * D.Z);
        if (Dbg) UTSplit_Log(L"aim:   PS %p owner %p pawn %p%s%s%s team %d (mine %d) dist %.0f", PS, Ctl, Pawn, Char ? L"" : L" (not a UTCharacter)",
                             Dead ? L" dead" : L"", Pawn == Own ? L" (own)" : L"", T, MyTeam, Dist);
        if (!Char || Dead || Pawn == Own) continue;
        if (MyTeam != 255 && T == MyTeam) continue;
        ++NEnemy;
        if (Dist < NearDist) NearDist = Dist;
        if (Dist < 1.f || Dist > kAssistRange) continue;
        ++NRange;
        float Dot = (D.X * F.X + D.Y * F.Y + D.Z * F.Z) / Dist;
        float OffDeg = Deg(acosf(Clamp(Dot, -1.f, 1.f)));
        float Bubble = fminf(12.f, Deg(atan2f(kAssistRadius, Dist)));
        float Score = AnyAngle ? Dist : OffDeg / Bubble;
        if (OffDeg / Bubble < NearRatio) { NearRatio = OffDeg / Bubble; NearOff = OffDeg; NearBub = Bubble; }
        if (!AnyAngle && Score >= 1.f) continue;
        ++NBubble;
        if (Score >= BestScore) continue;
        if (NeedLos)
        {
            ULONGLONG Now = GetTickCount64();
            bool Los;
            if (S.LosActor == Pawn && Now - S.LosMs < 100) Los = S.LosOk;
            else
            {
                FVec VP = Cam;   // the callee may write into its by-value FVector copy
                Los = pLOS(PC, Pawn, &VP, true);
                S.LosActor = Pawn; S.LosMs = Now; S.LosOk = Los;
            }
            if (Dbg) UTSplit_Log(L"aim:   -> line of sight %d", Los ? 1 : 0);
            if (!Los) { ++NNoLos; continue; }
        }
        Best = Pawn; BestScore = Score;
        *OutOff = OffDeg; *OutBubble = Bubble; *OutDist = Dist;
        *OutYaw = Deg(atan2f(D.Y, D.X));
        *OutPitch = Deg(atan2f(D.Z, sqrtf(D.X * D.X + D.Y * D.Y)));
    }
    if (!Best && WhyCat) *WhyCat = !NEnemy ? 3 : !NRange ? 4 : !NBubble ? 5 : 6;
    if (!Best && Why)
    {
        if (!NEnemy) _snwprintf_s(Why, WhyLen, _TRUNCATE, L"no live enemy pawn (%d player states)", PA->Num);
        else if (!NRange) _snwprintf_s(Why, WhyLen, _TRUNCATE, L"%d enemies, nearest %.0f UU away (range %.0f)", NEnemy, NearDist, kAssistRange);
        else if (!NBubble) _snwprintf_s(Why, WhyLen, _TRUNCATE, L"%d in range, closest to the crosshair %.1f deg off (bubble %.1f)", NRange, NearOff, NearBub);
        else _snwprintf_s(Why, WhyLen, _TRUNCATE, L"%d in the bubble, no line of sight", NNoLos);
    }
    return Best;
}

void TickSlot(int Slot, float Dt)
{
    FAimSlot& S = gS[Slot];
    int Pad = Players_SlotPad(Slot);
    void* PC = PCOf(Slot);
    const FPadState* P = Input_Pad(Pad);
    FUTSProfile* D = Profiles_SlotData(Slot);
    bool Menu = UTSplit_OverlayIsOpen(Slot);
    S.Wheel = WheelOpen(PC);
    int Gate = Aim_AssistGate();
    int Level = (D->AimAssist >= 0 && D->AimAssist <= 2) ? D->AimAssist : 0;
    int Eff = (Gate == 0 && gAssistReady) ? Level : 0;
    // marker + name suffix while assist is on for this player
    S.Mark = Eff;
    if (Level && Gate != S.GateLogged)
    {
        S.GateLogged = Gate;
        UTSplit_Log(L"aim: P%d aim assist %s (%s, net mode %d)", Slot, Eff ? (Level == 1 ? L"Low ON" : L"Standard ON") : L"OFF",
                    Gate == 0 ? L"local game, host allows" : Gate == 1 ? L"not a local game" : L"host switch off", gNetMode);
    }
    if (Slot >= 2 && PC && Eff != S.NameMark)
    {
        S.NameMark = Eff;
        UTSplit_SetSlotMark(Slot, Eff, oCtlPS > 0 ? Fld<void*>(PC, oCtlPS) : nullptr);
    }
    if (!PC || !P || Pad < 0) return;
    // 0.0.0.10: the engine's FSceneViewport::OnAnalogValueChanged hands Gamepad_RightY to InputAxis NEGATED (stick up arrives
    // as < 0, to match UT's LookUpRate mapping with InputPitchScale -2). Our model wants stick up = +1 = look up (UE pitch +),
    // so undo that here; 0.0.0.9 used the engine value as-is and pads looked inverted with Invert off.
    float RX = P->Axis[PK_RightX], RY = -P->Axis[PK_RightY];
    if (Menu || S.Wheel) RX = RY = 0.f;
    // 1) radial inner deadzone with rescale, outer deadzone
    float In = Clamp(D->DeadZone, 0.f, 0.9f), Out = Clamp(D->DeadZoneOuter, In + 0.05f, 1.f);
    float Mag = sqrtf(RX * RX + RY * RY);
    float M = Mag <= In ? 0.f : Clamp((Mag - In) / (Out - In), 0.f, 1.f);
    // 2) curve on the magnitude, direction kept
    float C = M > 0.f ? CurveOf(D->AimCurve, M, Clamp(D->AimExponent, 0.5f, 4.f)) : 0.f;
    float VX = M > 0.f ? RX / Mag * C : 0.f, VY = M > 0.f ? RY / Mag * C : 0.f;
    // 3) turn boost (yaw): ramps over TurnBoostMs while deflection > 0.9, reset on release
    if (M > 0.9f) S.BoostT += Dt; else S.BoostT = 0.f;
    float Ramp = D->TurnBoostMs > 1.f ? Clamp(S.BoostT * 1000.f / D->TurnBoostMs, 0.f, 1.f) : (M > 0.9f ? 1.f : 0.f);
    float Boost = 1.f + (Clamp(D->TurnBoost, 1.f, 3.f) - 1.f) * Ramp;
    // 4) zoom: look speed x z^e, z = tan(fov/2) / tan(unzoomed fov/2), clamped 0.02..1
    void* Cam = oCam > 0 ? Fld<void*>(PC, oCam) : nullptr;
    float Fov = 0.f, Base = 0.f, Z = 1.f, ZF = 1.f;
    if (Cam && IsA(Cam, pClsCam))
    {
        Fov = pGetFOV(Cam);
        Base = oDefFOV > 0 ? Fld<float>(Cam, oDefFOV) : 0.f;
        if (Fov > 1.f && Fov < 179.f && Base > 1.f && Base < 179.f)
        {
            Z = Clamp(tanf(Rad(Fov) * 0.5f) / tanf(Rad(Base) * 0.5f), 0.02f, 1.f);
            ZF = powf(Z, Clamp(D->ZoomSens, 0.25f, 2.f));
        }
    }
    float YawRate = Clamp(D->YawSpeed, 10.f, 1000.f) * VX * Boost * ZF;
    float PitchRate = Clamp(D->PitchSpeed, 10.f, 1000.f) * VY * ZF * (D->InvertLook ? -1.f : 1.f);
    // 5) optional light smoothing (~50 ms time constant)
    if (D->AimSmooth) { float A = 1.f - expf(-Dt / 0.05f); S.SmYaw += (YawRate - S.SmYaw) * A; S.SmPitch += (PitchRate - S.SmPitch) * A; }
    else { S.SmYaw = YawRate; S.SmPitch = PitchRate; }
    YawRate = S.SmYaw; PitchRate = S.SmPitch;
    // 6) aim assist: slowdown in the target bubble + rotational follow (only with move/look input); a flick disables both
    ULONGLONG Now = GetTickCount64();
    float Factor = 1.f, FYaw = 0.f, FPitch = 0.f;
    if (fabsf(YawRate) > 300.f || fabsf(PitchRate) > 300.f) S.FlickUntil = Now + 150;
    bool Pawned = pGetPawn(PC) != nullptr;
    wchar_t Why[160] = L"";
    int WhyCat = !Eff ? 10 : !Pawned ? 11 : Menu ? 12 : Now < S.FlickUntil ? 13 : 0;
    if (!Eff) wcscpy_s(Why, Level ? (Gate == 1 ? L"assist off: not a local game" : Gate == 2 ? L"assist off: host switch" : L"assist not ready")
                                  : L"assist off for this player (Aim assist: Off)");
    else if (!Pawned) wcscpy_s(Why, L"no pawn (dead / spectating)");
    else if (Menu) wcscpy_s(Why, L"menu open");
    else if (Now < S.FlickUntil) _snwprintf_s(Why, _countof(Why), _TRUNCATE, L"flick (look rate %.0f,%.0f deg/s > 300)", YawRate, PitchRate);
    if (Eff && Pawned && !Menu && Now >= S.FlickUntil)
    {
        FVec CL; FRot CR; pViewPoint(PC, &CL, &CR);
        float OffD = 0, Bub = 1, Dist = 0, TY = 0, TP = 0;
        void* T = FindTarget(Slot, PC, CL, CR, &OffD, &Bub, &Dist, &TY, &TP, true, false, false, gLogMode ? Why : nullptr, _countof(Why), &WhyCat);
        float W = 0.f;
        if (T)
        {
            float Tn = OffD / Bub;
            W = Tn <= 0.4f ? 1.f : Clamp((1.f - Tn) / 0.6f, 0.f, 1.f);
        }
        float Step = Dt / 0.1f;   // ~100 ms fade
        S.AssistW += Clamp(W - S.AssistW, -Step, Step);
        Factor = 1.f - (1.f - kAssistSlow[Eff]) * S.AssistW;
        bool Input = M > 0.f || fabsf(P->Axis[PK_LeftX]) > 0.25f || fabsf(P->Axis[PK_LeftY]) > 0.25f;
        if (T && T == S.Target && S.TgtValid && Dt > 1e-4f && Input)
        {
            float VYaw = Norm180(TY - S.TgtYaw) / Dt, VPitch = (TP - S.TgtPitch) / Dt;
            FYaw = Clamp(kAssistFollow[Eff] * VYaw * S.AssistW, -120.f, 120.f);
            FPitch = Clamp(kAssistFollow[Eff] * VPitch * S.AssistW, -120.f, 120.f);
        }
        S.Target = T; S.TgtYaw = TY; S.TgtPitch = TP; S.TgtValid = T != nullptr;
        S.LastOff = OffD; S.LastBubble = Bub; S.LastDist = Dist;
    }
    else
    {
        S.AssistW = 0.f; S.Target = nullptr; S.TgtValid = false;
    }
    S.LastFactor = Factor; S.LastFollowYaw = FYaw; S.LastFollowPitch = FPitch;
    float DYaw = (YawRate * Factor + FYaw) * Dt, DPitch = (PitchRate * Factor + FPitch) * Dt;
    float YS = oYawScale > 0 ? Fld<float>(PC, oYawScale) : 0.f, PS = oPitchScale > 0 ? Fld<float>(PC, oPitchScale) : 0.f;
    bool Turned = false;
    if (DYaw != 0.f && fabsf(YS) > 1e-3f) { pAddYaw(PC, DYaw / YS); Turned = true; }
    if (DPitch != 0.f && fabsf(PS) > 1e-3f) { pAddPitch(PC, DPitch / PS); Turned = true; }
    bool Active = M > 0.f;
    if (Active != S.Active)
    {
        S.Active = Active;
        FRot R = CtlRot(PC);
        UTSplit_Log(L"aim: P%d right stick %s (raw %.2f %.2f) control rotation yaw %.1f pitch %.1f", Slot, Active ? L"active" : L"idle", RX, RY,
                    R.Yaw, R.Pitch);
    }
    if (S.Test.Active)
    {
        S.Test.SumYaw += DYaw; S.Test.SumPitch += DPitch; ++S.Test.Frames;
        if (Boost > S.Test.MaxBoost) S.Test.MaxBoost = Boost;
    }
    if (gLogMode && (Active || Factor < 1.f || FYaw != 0.f) && (Now - S.LogMs >= 250 || (S.Test.Active && S.Target)))   // every frame while an assisted test has a target
    {
        S.LogMs = Now;
        FRot R = CtlRot(PC);
        UTSplit_Log(L"aim: P%d raw %.2f,%.2f mag %.2f -> m %.2f curve%d %.3f boost %.2f (%.0f ms) fov %.1f/%.1f z %.3f zf %.3f -> yaw %.1f pitch %.1f "
                    L"deg/s; assist lvl %d w %.2f factor %.2f follow %.1f,%.1f (off %.1f bubble %.1f dist %.0f)%s; dt %.4f (world %.4f) "
                    L"scale %.1f/%.1f; ctl yaw %.1f pitch %.1f%s", Slot, RX, RY, Mag, M, D->AimCurve, C, Boost, S.BoostT * 1000.f, Fov, Base, Z, ZF,
                    YawRate, PitchRate, Eff, S.AssistW, Factor, FYaw, FPitch, S.LastOff, S.LastBubble, S.LastDist,
                    Now < S.FlickUntil ? L" FLICK" : L"", Dt, pWorldDelta ? pWorldDelta(gWorld) : -1.f, YS, PS, R.Yaw, R.Pitch,
                    Turned ? L"" : L" (no turn)");
    }
    // 0.0.0.19: with aimlog on, say why there is no target (on change, else once a second), so a field log is diagnosable
    if (gLogMode && !S.Target && Why[0] && (Now - S.WhyMs >= 1000 || WhyCat != S.LastWhyCat))
    {
        S.WhyMs = Now;
        S.LastWhyCat = WhyCat;
        UTSplit_Log(L"aim: P%d assist lvl %d: no target: %s", Slot, Eff, Why);
    }
}

void EndTest(int Slot)
{
    FAimSlot& S = gS[Slot];
    if (!S.Test.Active) return;
    FRot A = CtlRot(PCOf(Slot));
    Input_SyntheticAxis(S.Test.Pad, PK_RightX, 0.f);
    Input_SyntheticAxis(S.Test.Pad, PK_RightY, 0.f);
    S.Test.Active = false;
    // AddYawInput lands in RotationInput and is applied at the PC's next PlayerTick: the last frame may still be pending.
    UTSplit_Log(L"aimtest: P%d end after %d frames: control rotation yaw %.2f -> %.2f (delta %.2f), pitch %.2f -> %.2f (delta %.2f); "
                L"applied by us yaw %.2f pitch %.2f deg; max boost %.2f", Slot, S.Test.Frames, S.Test.Before.Yaw, A.Yaw,
                Norm180(A.Yaw - S.Test.Before.Yaw), S.Test.Before.Pitch, A.Pitch, Norm180(A.Pitch - S.Test.Before.Pitch), S.Test.SumYaw,
                S.Test.SumPitch, S.Test.MaxBoost);
}

int MarkFor(int Slot) { return (Slot >= 1 && Slot <= UTS_MAX_SLOTS && SlotHandled(Slot)) ? gS[Slot].Mark : 0; }
} // namespace

void Aim_Init()
{
    const wchar_t* Core = L"UE4-Core-Win64-Shipping.dll";
    const wchar_t* CUO = L"UE4-CoreUObject-Win64-Shipping.dll";
    const wchar_t* Eng = L"UE4-Engine-Win64-Shipping.dll";
    const wchar_t* UT = L"UE4-UnrealTournament-Win64-Shipping.dll";
    bool Ok = true;
    Ok &= Res(pFNameCtor, Core, "??0FName@@QEAA@PEB_WW4EFindName@@@Z");
    Ok &= Res(pFindProp, CUO, "?FindPropertyByName@UStruct@@QEBAPEAVUProperty@@VFName@@@Z");
    Ok &= Res(pPropOffset, CUO, "?GetOffset_ForInternal@UProperty@@QEBAHXZ");
    Ok &= Res(pIsChildOf, CUO, "?IsChildOf@UStruct@@QEBA_NPEBV1@@Z");
    Ok &= Res(pClsPC, Eng, "?StaticClass@APlayerController@@SAPEAVUClass@@XZ");
    Ok &= Res(pClsCtl, Eng, "?StaticClass@AController@@SAPEAVUClass@@XZ");
    Ok &= Res(pClsCam, Eng, "?StaticClass@APlayerCameraManager@@SAPEAVUClass@@XZ");
    Ok &= Res(pAddYaw, Eng, "?AddYawInput@APlayerController@@UEAAXM@Z");
    Ok &= Res(pAddPitch, Eng, "?AddPitchInput@APlayerController@@UEAAXM@Z");
    Ok &= Res(pGetFOV, Eng, "?GetFOVAngle@APlayerCameraManager@@UEBAMXZ");
    Ok &= Res(pGetPawn, Eng, "?GetPawn@AController@@QEBAPEAVAPawn@@XZ");
    Ok &= Res(pIsPaused, Eng, "?IsPaused@UWorld@@QEBA_NXZ");
    Ok &= Res(pClsUTHUD, UT, "?StaticClass@AUTHUD@@SAPEAVUClass@@XZ");
    Ok &= Res(pClsUTPS, UT, "?StaticClass@AUTPlayerState@@SAPEAVUClass@@XZ");
    Res(pWorldDelta, Eng, "?GetDeltaSeconds@UWorld@@QEBAMXZ");   // logged next to the Tick delta (verification only)
    Res(pSetFOV, Eng, "?SetFOV@APlayerCameraManager@@UEAAXM@Z");   // utsplit.aimfov (test)
    Res(pUnlockFOV, Eng, "?UnlockFOV@APlayerCameraManager@@UEAAXXZ");
    Res(pSetCtlRot, Eng, "?SetControlRotation@AController@@UEAAXAEBUFRotator@@@Z");   // utsplit.aimface (test)
    bool A = true;
    A &= Res(pClsGS, Eng, "?StaticClass@AGameStateBase@@SAPEAVUClass@@XZ");
    A &= Res(pClsActor, Eng, "?StaticClass@AActor@@SAPEAVUClass@@XZ");
    A &= Res(pClsPawn, Eng, "?StaticClass@APawn@@SAPEAVUClass@@XZ");
    A &= Res(pClsUTChar, UT, "?StaticClass@AUTCharacter@@SAPEAVUClass@@XZ");
    A &= Res(pViewPoint, Eng, "?GetPlayerViewPoint@APlayerController@@UEBAXAEAUFVector@@AEAUFRotator@@@Z");
    A &= Res(pLOS, UT, "?LineOfSightTo@AUTPlayerController@@UEBA_NPEBVAActor@@UFVector@@_N@Z");
    A &= Res(pActorLoc, Eng, "?K2_GetActorLocation@AActor@@QEBA?AUFVector@@XZ");
    A &= Res(pIsDead, UT, "?IsDead@AUTCharacter@@QEBA_NXZ");
    A &= Res(pGetGS, Eng, "?GetGameState@UWorld@@QEBAPEAVAGameStateBase@@XZ");
    if (Ok)
    {
        oYawScale = Off(pClsPC, L"InputYawScale");
        oPitchScale = Off(pClsPC, L"InputPitchScale");
        oMyHUD = Off(pClsPC, L"MyHUD");
        oCam = Off(pClsPC, L"PlayerCameraManager");
        oCtlRot = Off(pClsCtl, L"ControlRotation");
        oCtlPS = Off(pClsCtl, L"PlayerState");
        oDefFOV = Off(pClsCam, L"DefaultFOV");
    }
    if (Ok && A)
    {
        oPlayerArray = Off(pClsGS, L"PlayerArray");
        oOwner = Off(pClsActor, L"Owner");
        oPawnPS = Off(pClsPawn, L"PlayerState");
    }
    gReady = Ok && oYawScale > 0 && oPitchScale > 0 && oCam > 0 && oCtlRot > 0;
    gAssistReady = gReady && A && oPlayerArray > 0 && oOwner > 0 && oCtlPS > 0;
    if (gReady) gUTSplitAssistMark = &MarkFor;
    UTSplit_Log(L"aim: %s; assist %s; reflected APlayerController InputYawScale +0x%x InputPitchScale +0x%x MyHUD +0x%x PlayerCameraManager +0x%x; "
                L"AController ControlRotation +0x%x PlayerState +0x%x; APlayerCameraManager DefaultFOV +0x%x; AGameStateBase PlayerArray +0x%x; "
                L"AActor Owner +0x%x; APawn PlayerState +0x%x; AUTHUD radial bools +0x%x..0x%x (Ghidra)", gReady ? L"ready" : L"OFF",
                gAssistReady ? L"ready" : L"OFF", oYawScale, oPitchScale, oMyHUD, oCam, oCtlRot, oCtlPS, oDefFOV, oPlayerArray, oOwner, oPawnPS,
                (unsigned)OFF_UTHUD_bShowComsMenu, (unsigned)OFF_UTHUD_bShowDropMenu);
    for (FAimSlot& S : gS) { S = FAimSlot{}; S.NameMark = -1; S.GateLogged = -1; }
}

int Aim_AxisRoute(int Slot)
{
    if (!gReady || !SlotHandled(Slot) || Players_InMenuWorld()) return 0;
    void* PC = PCOf(Slot);
    if (!PC) return 0;
    return WheelOpen(PC) ? 2 : 1;
}

int Aim_AssistGate()
{
    if (gNetMode != 0 && gNetMode != 2) return 1;   // NM_Standalone / NM_ListenServer only
    if (!Settings_AimAssistAllowed()) return 2;
    return 0;
}

void Aim_Tick(void* GI, void* World, float Dt)
{
    (void)GI;
    if (!gReady || !World) return;
    if (World != gWorld)
    {
        gWorld = World;
        for (FAimSlot& S : gS) { S.Target = nullptr; S.TgtValid = false; S.LosActor = nullptr; S.AssistW = 0.f; }
    }
    int NM = Net_Mode();   // one net-mode reader: net.cpp (cached; Net_Tick runs before Aim_Tick)
    if (NM != gNetMode) { UTSplit_Log(L"aim: world net mode %d (0 standalone, 2 listen server, 3 client)", NM); gNetMode = NM; }
    gLastDt = Dt;
    if (Players_InMenuWorld() || pIsPaused(World) || Dt <= 0.f || Dt > 0.25f) return;
    for (int s = 1; s <= UTS_MAX_SLOTS; ++s)
    {
        if (!SlotHandled(s) || !Players_SlotLP(s))
        {
            gS[s].Mark = 0;
            if (gS[s].NameMark > 0) { UTSplit_SetSlotMark(s, 0, nullptr); gS[s].NameMark = 0; }   // left: no " +" for the next joiner
            continue;
        }
        TickSlot(s, Dt);
        if (gS[s].Test.Active && GetTickCount64() >= gS[s].Test.EndMs) EndTest(s);
    }
}

namespace
{
void StartTest(int Slot, float RX, float RY, int Ms)
{
    FAimSlot& S = gS[Slot];
    if (S.Test.Active) EndTest(Slot);
    S.Test = FTest{};
    S.Test.Active = true; S.Test.Pad = Players_SlotPad(Slot); S.Test.EndMs = GetTickCount64() + (ULONGLONG)(Ms > 0 ? Ms : 0);
    S.Test.Before = CtlRot(PCOf(Slot));
    const FUTSProfile* D = Profiles_SlotData(Slot);
    UTSplit_Log(L"aimtest: P%d (pad %d) right stick %.2f,%.2f for %d ms; yaw %.0f pitch %.0f curve %d boost %.1fx/%.0f ms assist %d; control rotation yaw %.2f pitch %.2f",
                Slot, S.Test.Pad, RX, RY, Ms, D->YawSpeed, D->PitchSpeed, D->AimCurve, D->TurnBoost, D->TurnBoostMs, D->AimAssist, S.Test.Before.Yaw,
                S.Test.Before.Pitch);
    Input_SyntheticAxis(S.Test.Pad, PK_RightX, RX);
    Input_SyntheticAxis(S.Test.Pad, PK_RightY, -RY);   // <ry> is the physical stick (+ = up); the viewport delivers it negated
}
} // namespace

// Console (after "utsplit."):
//   aim                                  status per player
//   aimlog <0|1>                         model log every 250 ms (100 ms during an assisted test) while a stick is active / assist acts
//   aimset <slot> <keyword> <value>      set a profile field as in the profile file (yaw_speed, aim_curve, aim_assist, ...)
//   aimtest <slot> <rx> <ry> <ms>        hold the right stick (synthetic; ry + = stick up) and log control rotation before/after
//   aimface <slot> [<rx> <ms>]           turn that player to the nearest visible enemy within 3000, then optionally hold the stick (test)
//   aimfov <slot> <deg|0>                lock that player's camera FOV (0 = unlock): zoom factor test
bool Aim_Exec(const wchar_t* Rest)
{
    if (_wcsnicmp(Rest, L"aim", 3) != 0) return false;
    const wchar_t* A = Rest + 3;
    if (!gReady) { UTSplit_Log(L"aim: not ready"); return true; }
    if (!_wcsnicmp(A, L"log", 3)) { gLogMode = _wtoi(A + 3); UTSplit_Log(L"aim: log %d", gLogMode); return true; }
    if (!_wcsnicmp(A, L"set ", 4))
    {
        int Slot = 0; wchar_t Kw[64] = L"", Val[64] = L"";
        if (swscanf_s(A + 4, L"%d %63s %63s", &Slot, Kw, (unsigned)_countof(Kw), Val, (unsigned)_countof(Val)) != 3 || Slot < 1 || Slot > 4)
        { UTSplit_Log(L"usage: utsplit.aimset <slot> <keyword> <value>"); return true; }
        FUTSProfile* D = Profiles_SlotData(Slot);
        bool Bad = false;
        bool Known = Controls_ParseKV(*D, Kw, Val, L"", &Bad);
        if (!_wcsicmp(Kw, L"invert_look")) { D->InvertLook = _wtoi(Val) ? 1 : 0; Known = true; }
        UTSplit_Log(L"aimset: P%d %s \"%s\" -> %s; yaw %.0f pitch %.0f curve %d exp %.1f boost %.1f/%.0f ms zoom %.2f smooth %d dz %.2f/%.2f assist %d",
                    Slot, Kw, Val, !Known ? L"unknown keyword" : Bad ? L"REJECTED (out of range)" : L"ok", D->YawSpeed, D->PitchSpeed,
                    D->AimCurve, D->AimExponent, D->TurnBoost, D->TurnBoostMs, D->ZoomSens, D->AimSmooth, D->DeadZone, D->DeadZoneOuter, D->AimAssist);
        if (Known && !Bad) Profiles_Edited(Slot);
        return true;
    }
    if (!_wcsnicmp(A, L"test ", 5))
    {
        int Slot = 0, Ms = 0; float RX = 0, RY = 0;
        if (swscanf_s(A + 5, L"%d %f %f %d", &Slot, &RX, &RY, &Ms) != 4 || !SlotHandled(Slot) || !PCOf(Slot))
        { UTSplit_Log(L"usage: utsplit.aimtest <slot> <rx> <ry> <ms> (a joined pad player)"); return true; }
        StartTest(Slot, RX, RY, Ms);
        return true;
    }
    if (!_wcsnicmp(A, L"face ", 5))
    {
        int Slot = 0, Ms = 0; float RX = 0;
        int N = swscanf_s(A + 5, L"%d %f %d", &Slot, &RX, &Ms);
        void* PC = (Slot >= 1 && Slot <= 4) ? PCOf(Slot) : nullptr;
        if (!PC || !gAssistReady || !pSetCtlRot) { UTSplit_Log(L"aimface: no player %d / assist not ready", Slot); return true; }
        FVec CL; FRot CR; pViewPoint(PC, &CL, &CR);
        float OffD, Bub, Dist, TY, TP;
        void* T = FindTarget(Slot, PC, CL, CR, &OffD, &Bub, &Dist, &TY, &TP, true, true, true);
        if (!T) { UTSplit_Log(L"aimface: P%d no visible enemy within %.0f", Slot, kAssistRange); return true; }
        FRot R = CtlRot(PC); R.Yaw = TY; R.Pitch = TP;
        pSetCtlRot(PC, &R);
        UTSplit_Log(L"aimface: P%d faces %p at %.0f UU (yaw %.1f pitch %.1f; was %.1f off-axis)", Slot, T, Dist, TY, TP, OffD);
        if (N == 3 && SlotHandled(Slot)) StartTest(Slot, RX, 0.f, Ms);   // then hold the stick at once
        return true;
    }
    if (!_wcsnicmp(A, L"fov ", 4))
    {
        int Slot = 0; float F = 0;
        if (swscanf_s(A + 4, L"%d %f", &Slot, &F) != 2 || Slot < 1 || Slot > 4 || !PCOf(Slot)) { UTSplit_Log(L"usage: utsplit.aimfov <slot> <deg|0>"); return true; }
        void* Cam = oCam > 0 ? Fld<void*>(PCOf(Slot), oCam) : nullptr;
        if (!Cam || !pSetFOV || !pUnlockFOV) { UTSplit_Log(L"aimfov: no camera"); return true; }
        if (F > 0.f) pSetFOV(Cam, F); else pUnlockFOV(Cam);
        UTSplit_Log(L"aimfov: P%d camera %p %s -> GetFOVAngle %.1f (DefaultFOV %.1f)", Slot, Cam, F > 0.f ? L"SetFOV" : L"UnlockFOV", pGetFOV(Cam),
                    oDefFOV > 0 ? Fld<float>(Cam, oDefFOV) : -1.f);
        return true;
    }
    // status
    UTSplit_Log(L"aim: net mode %d, gate %d (host switch %s), last dt %.4f", gNetMode, Aim_AssistGate(), Settings_AimAssistAllowed() ? L"on" : L"off", gLastDt);
    for (int s = 1; s <= UTS_MAX_SLOTS; ++s)
    {
        if (!Players_SlotLP(s)) continue;
        const FUTSProfile* D = Profiles_SlotData(s);
        FRot R = CtlRot(PCOf(s));
        void* Pawn = PCOf(s) ? pGetPawn(PCOf(s)) : nullptr;
        FVec L = {};
        if (Pawn && pActorLoc) pActorLoc(Pawn, &L);   // 0.0.0.10: pawn location (keyboard W moves P1 in pad mode: test evidence)
        UTSplit_Log(L"aim: P%d pawn %p at %.0f,%.0f,%.0f", s, Pawn, L.X, L.Y, L.Z);
        UTSplit_Log(L"aim: P%d %s pad %d; yaw %.0f pitch %.0f curve %d exp %.1f boost %.1fx/%.0f ms zoom %.2f smooth %d dz %.2f/%.2f invert %d assist %d "
                    L"(marker %d); ctl yaw %.1f pitch %.1f", s, SlotHandled(s) ? L"aim on" : L"UT's own (keyboard/mouse)", Players_SlotPad(s),
                    D->YawSpeed, D->PitchSpeed, D->AimCurve, D->AimExponent, D->TurnBoost, D->TurnBoostMs, D->ZoomSens, D->AimSmooth, D->DeadZone,
                    D->DeadZoneOuter, D->InvertLook, D->AimAssist, gS[s].Mark, R.Yaw, R.Pitch);
    }
    return true;
}
