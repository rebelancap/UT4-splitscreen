// UTSplit M2 T3 — Controls + Button bindings pages, per player and for the Guest defaults. See controls.h.
//
// Layouts (UE 4.15 / UT CL 3525360), none hard-coded where reflection can give them:
//   UUTProfileSettings::GameActions   TArray<FKeyConfigurationInfo>, offset by reflection (UPROPERTY)
//   FKeyConfigurationInfo             GameActionTag / GamepadKey offsets by reflection on its UScriptStruct; the element
//                                     stride = Align(UStruct::PropertiesSize @+0x40, UStruct::MinAlignment @+0x44)
//   UPlayerInput::ActionMappings      +0x140 (NOT a UPROPERTY: read from the shipped ForceRebuildingKeyMaps @0x180a9f6a0,
//                                     which copies UInputSettings ActionMappings (+0x48) into PlayerInput+0x140)
//   FInputActionKeyMapping            ActionName / Key offsets and stride by reflection (UScriptStruct)
//   FKey                              { FName (8), TSharedPtr<FKeyDetails> (16) } = 24 bytes

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <math.h>

#include "controls.h"
#include "profiles.h"
#include "players.h"
#include "overlay.h"
#include "input.h"
#include "settings.h"
#include "aim.h"

namespace
{
struct alignas(8) FNameOut { uint8_t B[16]; };
struct FKeyAbi { uint64_t Name; void* DetailsObj; void* DetailsRef; };
struct FInputAxisProperties { float DeadZone, Sensitivity, Exponent; uint8_t bInvert; uint8_t Pad[3]; };
struct FArray { uint8_t* Data; int32_t Num, Max; };

typedef void  (*FNameCtor_t)(FNameOut* This, const wchar_t* Name, int FindType);
typedef void* (*FindProp_t)(const void* Struct, uint64_t Name);
typedef int   (*PropOffset_t)(const void* Prop);
typedef void* (*StaticObj_t)();
typedef void  (*ApplyInput_t)(void* Profile, void* LP);
typedef void  (*GetDefaults_t)(void* Profile, FArray* Out);
typedef void  (*Rebuild_t)(void* PI, bool bRestoreDefaults);
typedef bool  (*GetAxisProps_t)(void* PI, FKeyAbi* Key, FInputAxisProperties* Out);
typedef void  (*SetAxisProps_t)(void* PI, FKeyAbi* Key, const FInputAxisProperties* In);
typedef uint32_t (*PPO_t)();
typedef void* (*VPGetGI_t)(void* VC);
typedef void* (*GIFirstLP_t)(void* GI);

FNameCtor_t pFNameCtor; FindProp_t pFindProp; PropOffset_t pPropOffset;
StaticObj_t pClsProfile, pStructKCI, pStructAKM;
ApplyInput_t pApplyInput; GetDefaults_t pGetDefaults; Rebuild_t pRebuild;
GetAxisProps_t pGetAxis; SetAxisProps_t pSetAxis;
VPGetGI_t pVPGetGI; GIFirstLP_t pFirstLP;
uint32_t gOffCurProfile = 0;

const size_t OFF_UStruct_PropertiesSize = 0x40, OFF_UStruct_MinAlignment = 0x44;
const size_t OFF_UPlayerInput_ActionMappings = 0x140;

bool gReady = false, gLayoutTried = false, gLayoutOk = false;
int  oGameActions = -1, oTag = -1, oPadKey = -1, gKciStride = 0;
int  oActName = -1, oActKey = -1, gAkmStride = 0;
uint64_t gNameCrouch = 0, gNameToggleCrouch = 0;
uint64_t gPadName[PK_COUNT];
uint64_t gAxisName[4];

// Bindable actions (GameActionTag as UT spells it; "ToggleWepaonWheel" is UT's own typo).
struct FAct { const wchar_t* Tag; const wchar_t* Label; };
const FAct kActs[] = {
    { L"Jump", L"Jump" }, { L"Crouch", L"Crouch" }, { L"SingleTapDodge", L"Dodge" }, { L"Slide", L"Slide" },
    { L"Fire", L"Fire" }, { L"AltFire", L"Alt fire" }, { L"NextWeapon", L"Next weapon" }, { L"PrevWeapon", L"Previous weapon" },
    { L"BestWeapon", L"Best weapon" }, { L"ToggleWepaonWheel", L"Weapon wheel" }, { L"ThrowWeapon", L"Throw weapon" },
    { L"ActivateSpecial", L"Powerup / translocator" }, { L"ShowScores", L"Scores" }, { L"ComsMenu", L"Comms menu" },
    { L"RequestRally", L"Request rally" }, { L"DropCarriedObject", L"Drop flag" }, { L"FeignDeath", L"Feign death" },
    { L"Taunt1", L"Taunt 1" }, { L"Taunt2", L"Taunt 2" }, { L"GroupTaunt", L"Group taunt" },
};
const int kNumActs = (int)(sizeof(kActs) / sizeof(kActs[0]));
static_assert(sizeof(kActs) / sizeof(kActs[0]) <= UTS_BIND_ACTIONS, "Bind[] too small");
uint64_t gActName[UTS_BIND_ACTIONS];

// Buttons a player can bind (Start opens the menu; the Guide button never reaches UE4).
const int kBindable[] = { PK_A, PK_B, PK_X, PK_Y, PK_LB, PK_RB, PK_LT, PK_RT, PK_LeftThumbstick, PK_RightThumbstick, PK_Back,
                          PK_DPadUp, PK_DPadDown, PK_DPadLeft, PK_DPadRight };

int8_t gDefBind[UTS_BIND_ACTIONS];   // our default pad layout: UT's GetDefaultGameActions gamepad keys, shoulders swapped
int8_t gUTDefBind[UTS_BIND_ACTIONS]; // UT's own (NextWeapon = LB, PrevWeapon = RB in CL 3525360)
const int ACT_NEXTWEAPON = 6, ACT_PREVWEAPON = 7;   // kActs indices
uint64_t gNameNextWeapon = 0, gNamePrevWeapon = 0;
StaticObj_t pClsPC; int oPCInput = -1;
ULONGLONG gP1CheckMs = 0; void* gP1SwapPI = nullptr; int gP1SwapLogged = -1;
bool   gDefOk = false;
bool   gActPresent[UTS_BIND_ACTIONS];

struct FApplied { void* PI; void* Obj; uint32_t Hash; void* DzPI; float Dz; uint32_t Live; };   // Live: P1 only (0.0.0.19)
FApplied gApplied[UTS_MAX_SLOTS + 1];
// 0.0.0.19: Player 1's own stick deadzones (UT's, per PlayerInput) before we first changed them, for "UT's own" again
void* gP1BaseDzPI = nullptr; float gP1BaseDz[4]; bool gP1BaseDzHave[4];

int  gCapture[UTS_MAX_SLOTS + 1];     // action being captured on the Buttons page, -1 none
bool gCaptureGuest[UTS_MAX_SLOTS + 1];

const wchar_t* const kOffOn[] = { L"Off", L"On" };
const wchar_t* const kCrouch[] = { L"Hold", L"Toggle" };
const wchar_t* const kCurve[] = { L"Linear", L"Standard", L"Dynamic", L"Custom" };
const wchar_t* const kAssist[] = { L"Off", L"Low", L"Standard" };
// percent views of 0..1 fields (rebuilt from the profile every frame, written back in Change)
float gUiZoom[UTS_MAX_SLOTS + 1], gUiDzIn[UTS_MAX_SLOTS + 1], gUiDzOut[UTS_MAX_SLOTS + 1];

template <typename T>
bool Res(T& Out, const wchar_t* Mod, const char* Name)
{
    HMODULE M = GetModuleHandleW(Mod);
    Out = M ? (T)GetProcAddress(M, Name) : nullptr;
    if (!Out) UTSplit_Log(L"controls: MISSING export %S", Name);
    return Out != nullptr;
}

uint64_t NameOf(const wchar_t* S)
{
    FNameOut N = {};
    pFNameCtor(&N, S, 0 /*FNAME_Find*/);
    uint64_t V; memcpy(&V, &N, 8);
    return V;
}

int Off(void* Struct, const wchar_t* Name)
{
    uint64_t N = NameOf(Name);
    void* P = (N && Struct) ? pFindProp(Struct, N) : nullptr;
    int O = P ? pPropOffset(P) : -1;
    if (O < 0) UTSplit_Log(L"controls: property %s not found", Name);
    return O;
}

int Stride(void* Struct)
{
    int Size = *(int32_t*)((uint8_t*)Struct + OFF_UStruct_PropertiesSize);
    int Align = *(int32_t*)((uint8_t*)Struct + OFF_UStruct_MinAlignment);
    if (Align < 1 || Align > 16 || (Align & (Align - 1))) return 0;
    if (Size <= 0 || Size > 0x1000) return 0;
    return (Size + Align - 1) & ~(Align - 1);
}

bool ResolveLayout()
{
    if (gLayoutTried) return gLayoutOk;
    gLayoutTried = true;
    void* KCI = pStructKCI(); void* AKM = pStructAKM();
    oGameActions = Off(pClsProfile(), L"GameActions");
    oTag = Off(KCI, L"GameActionTag");
    oPadKey = Off(KCI, L"GamepadKey");
    gKciStride = KCI ? Stride(KCI) : 0;
    oActName = Off(AKM, L"ActionName");
    oActKey = Off(AKM, L"Key");
    gAkmStride = AKM ? Stride(AKM) : 0;
    gNameCrouch = NameOf(L"Crouch");
    gNameToggleCrouch = NameOf(L"ToggleCrouch");
    gNameNextWeapon = NameOf(L"NextWeapon");
    gNamePrevWeapon = NameOf(L"PrevWeapon");
    if (pClsPC) oPCInput = Off(pClsPC(), L"PlayerInput");
    for (int k = PK_NUM_AXES; k < PK_COUNT; ++k) gPadName[k] = NameOf(Input_KeyName(k));
    const wchar_t* Ax[4] = { L"Gamepad_LeftX", L"Gamepad_LeftY", L"Gamepad_RightX", L"Gamepad_RightY" };
    for (int i = 0; i < 4; ++i) gAxisName[i] = NameOf(Ax[i]);
    for (int a = 0; a < kNumActs; ++a) gActName[a] = NameOf(kActs[a].Tag);
    gLayoutOk = oGameActions > 0 && oTag >= 0 && oPadKey > 0 && gKciStride >= oPadKey + 24 && oActName >= 0 && oActKey >= 0 &&
                gAkmStride >= oActKey + 24 && gNameCrouch && gNameToggleCrouch;
    UTSplit_Log(L"controls: layout: UUTProfileSettings GameActions +0x%x; FKeyConfigurationInfo GameActionTag +0x%x GamepadKey +0x%x "
                L"stride 0x%x; FInputActionKeyMapping ActionName +0x%x Key +0x%x stride 0x%x; UPlayerInput ActionMappings +0x%x "
                L"(Ghidra) -> %s", oGameActions, oTag, oPadKey, gKciStride, oActName, oActKey, gAkmStride,
                (unsigned)OFF_UPlayerInput_ActionMappings, gLayoutOk ? L"ok" : L"FAILED (bindings off)");
    return gLayoutOk;
}

int PadKeyOf(uint64_t Name)
{
    if (!Name) return -1;
    for (int k = PK_NUM_AXES; k < PK_COUNT; ++k) if (gPadName[k] == Name) return k;
    return -1;
}
bool IsBindable(int K) { for (int B : kBindable) if (B == K) return true; return false; }
const wchar_t* BtnLabel(int K) { return K < 0 ? L"--" : Input_KeyLabel(K); }

FArray* GameActions(void* Obj) { return (Obj && oGameActions > 0) ? (FArray*)((uint8_t*)Obj + oGameActions) : nullptr; }

uint8_t* FindAction(void* Obj, int A)
{
    FArray* GA = GameActions(Obj);
    if (!GA || !GA->Data || GA->Num < 0 || GA->Num > 512 || !gActName[A]) return nullptr;
    for (int i = 0; i < GA->Num; ++i)
    {
        uint8_t* E = GA->Data + (size_t)i * gKciStride;
        if (*(uint64_t*)(E + oTag) == gActName[A]) return E;
    }
    return nullptr;
}

void ReadTable(void* Obj, int8_t* Out)
{
    for (int a = 0; a < UTS_BIND_ACTIONS; ++a) Out[a] = -1;
    for (int a = 0; a < kNumActs; ++a)
        if (uint8_t* E = FindAction(Obj, a)) Out[a] = (int8_t)PadKeyOf(*(uint64_t*)(E + oPadKey));
}

void WriteTable(void* Obj, const int8_t* In)
{
    for (int a = 0; a < kNumActs; ++a)
    {
        uint8_t* E = FindAction(Obj, a);
        if (!E) continue;
        FKeyAbi* K = (FKeyAbi*)(E + oPadKey);
        uint64_t Want = (In[a] >= PK_NUM_AXES && In[a] < PK_COUNT) ? gPadName[In[a]] : 0;
        if (K->Name == Want) continue;
        // New key name; drop the cached details pointer (looked up again on demand, like FKey(FName)). The old details
        // reference leaks one count; FKeyDetails live for the whole process.
        K->Name = Want; K->DetailsObj = nullptr; K->DetailsRef = nullptr;
    }
}

// 0.0.0.10: UT's stock pad layout has NextWeapon on LB and PrevWeapon on RB (UTProfileSettings.cpp GetDefaultGameActions);
// the reference (and Austin's first pad test) wants RB = next, LB = previous. Swaps only that exact stock pair.
bool SwapShoulders(int8_t* T)
{
    if (T[ACT_NEXTWEAPON] != PK_LB || T[ACT_PREVWEAPON] != PK_RB) return false;
    T[ACT_NEXTWEAPON] = PK_RB; T[ACT_PREVWEAPON] = PK_LB;
    return true;
}

void LoadDefaults(void* AnyProfileObj)
{
    if (gDefOk || !AnyProfileObj || !pGetDefaults || !ResolveLayout()) return;
    // GetDefaultGameActions fills a TArray<FKeyConfigurationInfo>. Kept for the whole process (one array, never freed:
    // destroying FKeyConfigurationInfo header-free would need its FText/TArray destructors).
    static FArray Defaults = {};
    pGetDefaults(AnyProfileObj, &Defaults);
    if (!Defaults.Data || Defaults.Num <= 0 || Defaults.Num > 512) { UTSplit_Log(L"controls: GetDefaultGameActions gave %d entries", Defaults.Num); return; }
    static uint8_t FakeObj[0x4000];   // FindAction reads GameActions at oGameActions: point a fake object at the defaults
    if (oGameActions + (int)sizeof(FArray) > (int)sizeof(FakeObj)) return;
    memcpy(FakeObj + oGameActions, &Defaults, sizeof(FArray));
    wchar_t Line[1024] = L"";
    for (int a = 0; a < kNumActs; ++a)
    {
        uint8_t* E = FindAction(FakeObj, a);
        gActPresent[a] = E != nullptr;
        gDefBind[a] = E ? (int8_t)PadKeyOf(*(uint64_t*)(E + oPadKey)) : -1;
        wchar_t P[48]; _snwprintf_s(P, _countof(P), _TRUNCATE, L" %s=%s%s", kActs[a].Tag, BtnLabel(gDefBind[a]), E ? L"" : L"(absent)");
        wcscat_s(Line, P);
    }
    for (int a = kNumActs; a < UTS_BIND_ACTIONS; ++a) gDefBind[a] = -1;
    memcpy(gUTDefBind, gDefBind, UTS_BIND_ACTIONS);
    gDefOk = true;
    UTSplit_Log(L"controls: UT default pad layout (%d GameActions):%s", Defaults.Num, Line);
    if (SwapShoulders(gDefBind))
        UTSplit_Log(L"controls: our default pad layout = UT's with the shoulders swapped: NextWeapon=%s PrevWeapon=%s (reference: RB next, LB "
                    L"previous; UT's own has NextWeapon=LB)", BtnLabel(gDefBind[ACT_NEXTWEAPON]), BtnLabel(gDefBind[ACT_PREVWEAPON]));
}

void TableText(const int8_t* T, wchar_t* Out, size_t N)
{
    Out[0] = 0;
    for (int a = 0; a < kNumActs; ++a)
    {
        wchar_t P[48]; _snwprintf_s(P, _countof(P), _TRUNCATE, L"%s%s=%s", a ? L" " : L"", kActs[a].Tag, BtnLabel(T[a]));
        wcscat_s(Out, N, P);
    }
}

void* ProfileObjOf(void* LP) { return (LP && gOffCurProfile) ? *(void**)((uint8_t*)LP + gOffCurProfile) : nullptr; }
void* P1LP()
{
    void* VC = UTSplit_ViewportClient();
    void* GI = (VC && pVPGetGI) ? pVPGetGI(VC) : nullptr;
    return (GI && pFirstLP) ? pFirstLP(GI) : nullptr;
}

// Pad "Crouch" mappings <-> "ToggleCrouch" (UT binds ToggleCrouch in AUTPlayerController::SetupInputComponent but no
// GameAction uses it). Returns the number renamed.
int RenameCrouch(void* PI, uint64_t From, uint64_t To)
{
    FArray* AM = (FArray*)((uint8_t*)PI + OFF_UPlayerInput_ActionMappings);
    if (!AM->Data || AM->Num <= 0 || AM->Num > 4096 || AM->Max < AM->Num) return 0;
    int N = 0;
    for (int i = 0; i < AM->Num; ++i)
    {
        uint8_t* E = AM->Data + (size_t)i * gAkmStride;
        uint64_t* Nm = (uint64_t*)(E + oActName);
        if (*Nm == From && PadKeyOf(*(uint64_t*)(E + oActKey)) >= 0) { *Nm = To; ++N; }
    }
    return N;
}

uint32_t TableHash(const FUTSProfile* D)
{
    uint32_t H = 2166136261u;
    auto Mix = [&](uint32_t V) { H = (H ^ V) * 16777619u; };
    Mix((uint32_t)D->HasBinds); Mix((uint32_t)D->CrouchToggle);
    if (D->HasBinds) for (int a = 0; a < kNumActs; ++a) Mix((uint32_t)(uint8_t)D->Bind[a]);
    return H;
}

// The table shown on a Buttons page (slot = that player's, guest = the template)
void ShownTable(int Slot, bool Guest, int8_t* T)
{
    const FUTSProfile* D = Guest ? Profiles_GuestDefaults() : Profiles_SlotData(Slot);
    if (D->HasBinds) { memcpy(T, D->Bind, UTS_BIND_ACTIONS); return; }
    void* Obj = Guest ? nullptr : ProfileObjOf(Profiles_SlotLP(Slot));
    if (Obj && ResolveLayout())
    {
        ReadTable(Obj, T);
        if (Slot == 1) SwapShoulders(T);   // 0.0.0.19: P1's GameActions stay UT's; the live table is UT's with RB next / LB previous
        return;
    }
    if (gDefOk) { memcpy(T, gDefBind, UTS_BIND_ACTIONS); return; }
    for (int a = 0; a < UTS_BIND_ACTIONS; ++a) T[a] = -1;
}

FUTSProfile* EditData(int Slot, bool Guest) { return Guest ? Profiles_GuestDefaultsEdit() : Profiles_SlotData(Slot); }
void Commit(int Slot, bool Guest)
{
    if (Guest) Profiles_GuestDefaultsSave();
    else Profiles_Edited(Slot);   // applies to this player's PC at once; a named profile autosaves 1 s later
}

// The live pad mappings of NextWeapon / PrevWeapon in that player's UPlayerInput (what the game actually uses)
void LiveWeapons(void* LP, wchar_t* Out, size_t N)
{
    Out[0] = 0;
    void* PC = LP ? *(void**)((uint8_t*)LP + 0x30 /*UPlayer::PlayerController*/) : nullptr;
    void* PI = (PC && oPCInput > 0) ? *(void**)((uint8_t*)PC + oPCInput) : nullptr;
    if (!PI) { wcscpy_s(Out, N, L"(no PlayerInput)"); return; }
    FArray* AM = (FArray*)((uint8_t*)PI + OFF_UPlayerInput_ActionMappings);
    if (!AM->Data || AM->Num <= 0 || AM->Num > 4096) { wcscpy_s(Out, N, L"(no mappings)"); return; }
    for (int i = 0; i < AM->Num; ++i)
    {
        uint8_t* E = AM->Data + (size_t)i * gAkmStride;
        uint64_t Nm = *(uint64_t*)(E + oActName);
        int K = PadKeyOf(*(uint64_t*)(E + oActKey));
        if (K < 0 || (Nm != gNameNextWeapon && Nm != gNamePrevWeapon)) continue;
        wchar_t P[48]; _snwprintf_s(P, _countof(P), _TRUNCATE, L" %s=%s", Nm == gNameNextWeapon ? L"NextWeapon" : L"PrevWeapon", BtnLabel(K));
        wcscat_s(Out, N, P);
    }
    if (!Out[0]) wcscpy_s(Out, N, L"(no pad weapon mappings)");
}

void LogTables(const wchar_t* Why)
{
    wchar_t T[1024], W[256];
    if (void* Obj1 = ProfileObjOf(P1LP()))
    {
        int8_t B[UTS_BIND_ACTIONS]; ReadTable(Obj1, B); TableText(B, T, _countof(T));
        LiveWeapons(P1LP(), W, _countof(W));
        UTSplit_Log(L"controls: [%s] P1 GameActions (obj %p, UT's own, never saved with ours): %s; P1 live pad mappings:%s; P1 plays as %s", Why,
                    Obj1, T, W, Profiles_SlotUTOwn(1) ? L"UT's own" : Profiles_SlotName(1));
    }
    for (int s = 2; s <= UTS_MAX_SLOTS; ++s)
    {
        void* Obj = ProfileObjOf(Profiles_SlotLP(s));
        if (!Obj) continue;
        int8_t B[UTS_BIND_ACTIONS]; ReadTable(Obj, B); TableText(B, T, _countof(T));
        LiveWeapons(Profiles_SlotLP(s), W, _countof(W));
        UTSplit_Log(L"controls: [%s] P%d GameActions (obj %p): %s; live pad mappings:%s", Why, s, Obj, T, W);
    }
}

// ---------------------------------------------------------------------------
// Pages
// ---------------------------------------------------------------------------
enum { CA_Buttons = 1, CA_ResetCtl, CA_Bind, CA_ResetBtn, CA_Field };

bool IsGuestPage(int Page) { return Page == UTS_PAGE_CONTROLS_GUEST || Page == UTS_PAGE_BUTTONS_GUEST; }

void BuildControls(int Slot, bool Guest, FUTSExtPage& O)
{
    FUTSProfile* D = EditData(Slot, Guest);
    if (Guest) _snwprintf_s(O.Title, _countof(O.Title), _TRUNCATE, L"Guest defaults - Player Settings");
    else _snwprintf_s(O.Title, _countof(O.Title), _TRUNCATE, L"Player %d - Player Settings", Slot);
    if (Guest) UTSplit_ExtAdd(O, UTS_EXT_TEXT, 0, L"New Guests and new profiles start from these.");
    const bool P1 = !Guest && Slot == 1 && Profiles_SlotUTOwn(1);   // P1 on "UT's own": aim rows only (the rest is UT's, Esc menu)
    gUiZoom[Slot] = D->ZoomSens * 100.f; gUiDzIn[Slot] = D->DeadZone * 100.f; gUiDzOut[Slot] = D->DeadZoneOuter * 100.f;
    FUTSExtRow* R = &UTSplit_ExtAdd(O, UTS_EXT_SLIDER, CA_Field, L"Look speed horizontal", L"Turn speed at full right stick, degrees per second.");
    R->SliderVal = &D->YawSpeed; R->Min = 60.f; R->Max = 900.f; R->Step = 20.f; R->Fmt = L"%.0f";
    R = &UTSplit_ExtAdd(O, UTS_EXT_SLIDER, CA_Field, L"Look speed vertical", L"Up/down speed at full right stick, degrees per second.");
    R->SliderVal = &D->PitchSpeed; R->Min = 40.f; R->Max = 600.f; R->Step = 20.f; R->Fmt = L"%.0f";
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, CA_Field, L"Invert look up/down", L"Right stick up looks down.");
    R->Choices = kOffOn; R->NumChoices = 2; R->ChoiceVal = &D->InvertLook;
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, CA_Field, L"Aim curve", L"Standard: fine aim near the centre. Dynamic: S-curve.");
    R->Choices = kCurve; R->NumChoices = 4; R->ChoiceVal = &D->AimCurve;
    if (D->AimCurve == 3)
    {
        R = &UTSplit_ExtAdd(O, UTS_EXT_SLIDER, CA_Field, L"Custom curve exponent", L"1 = linear; higher = finer near the centre.");
        R->SliderVal = &D->AimExponent; R->Min = 0.5f; R->Max = 4.f; R->Step = 0.1f; R->Fmt = L"%.1f";
    }
    else
    {
        wchar_t V[24]; _snwprintf_s(V, _countof(V), _TRUNCATE, L"%.1f (Custom only)", D->AimExponent);
        UTSplit_ExtAdd(O, UTS_EXT_DISABLED, 0, L"Custom curve exponent", nullptr, V);
    }
    R = &UTSplit_ExtAdd(O, UTS_EXT_SLIDER, CA_Field, L"Turn boost (full stick)", L"Extra turn speed while the stick is held at the edge.");
    R->SliderVal = &D->TurnBoost; R->Min = 1.f; R->Max = 3.f; R->Step = 0.1f; R->Fmt = L"%.1fx";
    R = &UTSplit_ExtAdd(O, UTS_EXT_SLIDER, CA_Field, L"Turn boost ramp", L"Time to reach the full boost, milliseconds.");
    R->SliderVal = &D->TurnBoostMs; R->Min = 0.f; R->Max = 1000.f; R->Step = 50.f; R->Fmt = L"%.0f ms";
    R = &UTSplit_ExtAdd(O, UTS_EXT_SLIDER, CA_Field, L"Zoom sensitivity", L"How much the look speed drops when zoomed. 100% = proportional to the zoom.");
    R->SliderVal = &gUiZoom[Slot]; R->Min = 25.f; R->Max = 200.f; R->Step = 5.f; R->Fmt = L"%.0f%%";
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, CA_Field, L"Aim smoothing", L"Light smoothing of the right stick.");
    R->Choices = kOffOn; R->NumChoices = 2; R->ChoiceVal = &D->AimSmooth;
    int Gate = Guest ? 0 : Aim_AssistGate();
    if (Gate == 1) UTSplit_ExtAdd(O, UTS_EXT_DISABLED, 0, L"Aim assist - local games only", nullptr, L"off");
    else if (Gate == 2) UTSplit_ExtAdd(O, UTS_EXT_DISABLED, 0, L"Aim assist - host: not allowed", nullptr, L"off");
    else
    {
        R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, CA_Field, L"Aim assist", L"Slows and follows near a visible enemy. + after your name (Low) / ++ (Standard).");
        R->Choices = kAssist; R->NumChoices = 3; R->ChoiceVal = &D->AimAssist;
    }
    R = &UTSplit_ExtAdd(O, UTS_EXT_SLIDER, CA_Field, L"Inner deadzone", P1 ? L"Right-stick tilt ignored at the centre." : L"Stick tilt ignored at the centre (both sticks).");
    R->SliderVal = &gUiDzIn[Slot]; R->Min = 0.f; R->Max = 50.f; R->Step = 5.f; R->Fmt = L"%.0f%%";
    R = &UTSplit_ExtAdd(O, UTS_EXT_SLIDER, CA_Field, L"Outer deadzone", L"Full speed at this stick tilt; lower = sooner.");
    R->SliderVal = &gUiDzOut[Slot]; R->Min = 50.f; R->Max = 100.f; R->Step = 5.f; R->Fmt = L"%.0f%%";
    if (P1)
    {
        UTSplit_ExtAdd(O, UTS_EXT_DISABLED, 0, L"Crouch, field of view, buttons", nullptr, L"UT's own (Esc menu)");
        UTSplit_ExtAdd(O, UTS_EXT_TEXT, 0, L"Pick Guest or a profile (Profile > Switch) for all of them.");
        UTSplit_ExtAdd(O, UTS_EXT_ACTION, CA_ResetCtl, L"Reset player settings to defaults", L"Look speeds, curve, boost, zoom, deadzones, aim assist.");
        return;
    }
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, CA_Field, L"Crouch", L"Toggle: press to crouch, press again to stand.");
    R->Choices = kCrouch; R->NumChoices = 2; R->ChoiceVal = &D->CrouchToggle;
    R = &UTSplit_ExtAdd(O, UTS_EXT_SLIDER, CA_Field, L"Field of view", L"Degrees (UT allows 80 to 120).");
    R->SliderVal = &D->Fov; R->Min = 80.f; R->Max = 120.f; R->Step = 5.f; R->Fmt = L"%.0f";
    R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, CA_Field, L"Auto weapon switch", L"Switch to a better weapon when you pick it up.");
    R->Choices = kOffOn; R->NumChoices = 2; R->ChoiceVal = &D->AutoSwitch;
    if (Guest)   // 0.0.0.21: HUD / crosshair / hand / character for new Guests and profiles (players: their Profile page)
    {
        const FUTSHudRow* HR = nullptr;
        int NH = Profiles_HudRows(&HR);
        for (int h = 0; h < NH; ++h)
        {
            if (Profiles_HudRowNeedsCrosshair(HR[h]) && D->Crosshair <= 0)
            {
                UTSplit_ExtAdd(O, UTS_EXT_DISABLED, 0, HR[h].Label, nullptr, L"pick a crosshair first");
                continue;
            }
            R = &UTSplit_ExtAdd(O, UTS_EXT_CHOICE, CA_Field, HR[h].Label, HR[h].Help);
            R->Choices = HR[h].Choices; R->NumChoices = HR[h].NumChoices; R->ChoiceVal = Profiles_HudField(D, HR[h]);
        }
    }
    UTSplit_ExtAdd(O, UTS_EXT_SUBMENU, CA_Buttons, L"Button bindings", L"Which pad button does what.");
    UTSplit_ExtAdd(O, UTS_EXT_ACTION, CA_ResetCtl, L"Reset player settings to defaults", L"Look, aim, deadzones, crouch, field of view, auto switch.");
}

void BuildButtons(int Slot, bool Guest, FUTSExtPage& O)
{
    if (Guest) _snwprintf_s(O.Title, _countof(O.Title), _TRUNCATE, L"Guest defaults - Buttons");
    else _snwprintf_s(O.Title, _countof(O.Title), _TRUNCATE, L"Player %d - Buttons", Slot);
    int Cap = gCapture[Slot];
    if (Cap >= 0)
    {
        wchar_t T0[64]; _snwprintf_s(T0, _countof(T0), _TRUNCATE, L"Press a button for %s (Start cancels).", kActs[Cap].Label);
        UTSplit_ExtAdd(O, UTS_EXT_TEXT, 0, T0);
    }
    else UTSplit_ExtAdd(O, UTS_EXT_TEXT, 0, L"Pick an action, then press its button.");
    int8_t T[UTS_BIND_ACTIONS];
    ShownTable(Slot, Guest, T);
    for (int a = 0; a < kNumActs; ++a)
    {
        if (gDefOk && !gActPresent[a]) continue;
        const wchar_t* Right = (a == Cap) ? L"press a button..." : BtnLabel(T[a]);
        UTSplit_ExtAdd(O, UTS_EXT_ACTION, CA_Bind | (a << 8), kActs[a].Label, L"A, then press the pad button for it. Start and Guide stay the menu.",
                       nullptr, Right);
    }
    UTSplit_ExtAdd(O, UTS_EXT_ACTION, CA_ResetBtn, L"Reset buttons to defaults", L"UT's pad layout with RB next / LB previous weapon.");
}

void PageBuild(int Slot, int Page, FUTSExtPage& O)
{
    bool Guest = IsGuestPage(Page);
    if (Page == UTS_PAGE_CONTROLS || Page == UTS_PAGE_CONTROLS_GUEST) { gCapture[Slot] = -1; BuildControls(Slot, Guest, O); }
    else BuildButtons(Slot, Guest, O);
}

void PageAction(int Slot, int Page, int RowId)
{
    const int Arg = RowId >> 8;
    bool Guest = IsGuestPage(Page);
    FUTSProfile* D = EditData(Slot, Guest);
    switch (RowId & 0xff)
    {
    case CA_Buttons: UTSplit_OverlayPush(Slot, Guest ? UTS_PAGE_BUTTONS_GUEST : UTS_PAGE_BUTTONS, 1); break;
    case CA_ResetCtl:
        if (Guest || !Profiles_SlotUTOwn(Slot)) { D->CrouchToggle = 0; D->Fov = 100.f; D->AutoSwitch = 1; }
        D->LookSens = 1.f; D->InvertLook = 0; D->DeadZone = 0.15f; Controls_AimDefaults(*D);
        UTSplit_Log(L"controls: %s%d controls reset to defaults", Guest ? L"guest defaults (by P" : L"P", Slot);
        Commit(Slot, Guest);
        UTSplit_Note(Slot, L"Player settings reset to defaults", 3.f);
        break;
    case CA_Bind:
        gCapture[Slot] = Arg; gCaptureGuest[Slot] = Guest;
        UTSplit_Log(L"controls: P%d capture for %s (%s)", Slot, kActs[Arg].Tag, Guest ? L"guest defaults" : L"own");
        break;
    case CA_ResetBtn:
        if (!gDefOk) { UTSplit_Note(Slot, L"UT's defaults are not loaded yet", 3.f); break; }
        memcpy(D->Bind, gDefBind, UTS_BIND_ACTIONS);
        D->HasBinds = 1;
        UTSplit_Log(L"controls: %s%d buttons reset to the default pad layout (RB next, LB previous)", Guest ? L"guest defaults (by P" : L"P", Slot);
        Commit(Slot, Guest);
        UTSplit_Note(Slot, L"Buttons reset to defaults", 3.f);
        if (!Guest) LogTables(L"reset");
        break;
    }
}

void PageChanged(int Slot, int Page, int RowId, int Dir)
{
    (void)Dir;
    if ((RowId & 0xff) != CA_Field) return;
    bool Guest = IsGuestPage(Page);
    FUTSProfile* D = EditData(Slot, Guest);
    D->ZoomSens = gUiZoom[Slot] / 100.f; D->DeadZone = gUiDzIn[Slot] / 100.f; D->DeadZoneOuter = gUiDzOut[Slot] / 100.f;
    if (D->DeadZoneOuter < D->DeadZone + 0.1f) D->DeadZoneOuter = fminf(1.f, D->DeadZone + 0.1f);
    UTSplit_Log(L"controls: %s%d -> invert %d deadzone %.2f/%.2f crouch %s fov %.0f autoswitch %d; aim yaw %.0f pitch %.0f curve %d exp %.1f "
                L"boost %.1fx %.0f ms zoom %.2f smooth %d assist %d", Guest ? L"guest defaults (by P" : L"P",
                Slot, D->InvertLook, D->DeadZone, D->DeadZoneOuter, D->CrouchToggle ? L"toggle" : L"hold", D->Fov, D->AutoSwitch,
                D->YawSpeed, D->PitchSpeed, D->AimCurve, D->AimExponent, D->TurnBoost, D->TurnBoostMs, D->ZoomSens, D->AimSmooth, D->AimAssist);
    Commit(Slot, Guest);
}

void Bind(int Slot, bool Guest, int A, int K)
{
    FUTSProfile* D = EditData(Slot, Guest);
    int8_t T[UTS_BIND_ACTIONS];
    ShownTable(Slot, Guest, T);
    int Old = T[A];
    wchar_t Msg[128];
    if (Old == K) _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"%s: %s (unchanged)", kActs[A].Label, BtnLabel(K));
    else
    {
        int Other = -1;
        for (int b = 0; b < kNumActs; ++b)
            if (b != A && T[b] == K) { T[b] = (int8_t)Old; if (Other < 0) Other = b; }
        T[A] = (int8_t)K;
        if (Other >= 0 && Old >= 0)
            _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"%s: %s (swapped with %s)", kActs[A].Label, BtnLabel(K), BtnLabel(Old));
        else if (Other >= 0)
            _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"%s: %s (%s now unbound)", kActs[A].Label, BtnLabel(K), kActs[Other].Label);
        else _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"%s: %s", kActs[A].Label, BtnLabel(K));
        UTSplit_Log(L"controls: %s%d bind %s %s -> %s%s%s", Guest ? L"guest defaults (by P" : L"P", Slot, kActs[A].Tag, BtnLabel(Old),
                    BtnLabel(K), Other >= 0 ? L"; moved to the old button: " : L"", Other >= 0 ? kActs[Other].Tag : L"");
    }
    memcpy(D->Bind, T, UTS_BIND_ACTIONS);
    D->HasBinds = 1;
    UTSplit_Note(Slot, Msg, 3.5f);
    Commit(Slot, Guest);
    if (!Guest) LogTables(L"bind");
}

bool PageKey(int Slot, int Page, const wchar_t* Key, bool Pressed)
{
    (void)Page;
    if (gCapture[Slot] < 0) return false;
    if (!Pressed) return true;   // releases (the A that started the capture) stay ours
    int K = Input_KeyFromName(Key);
    int A = gCapture[Slot];
    bool Guest = gCaptureGuest[Slot];
    if (K == PK_Start)
    {
        gCapture[Slot] = -1;
        UTSplit_Note(Slot, L"Cancelled", 2.f);
        UTSplit_Log(L"controls: P%d capture cancelled (Start)", Slot);
        return true;
    }
    if (K < 0 || !IsBindable(K)) return true;   // stick directions etc.: keep waiting
    gCapture[Slot] = -1;
    Bind(Slot, Guest, A, K);
    return true;
}

bool PageCapturing(int Slot) { return Slot >= 1 && Slot <= UTS_MAX_SLOTS && gCapture[Slot] >= 0; }
// a Buttons page left the stack (B, Start, menu closed by a leave or a travel): no capture may outlive it
void PageLeft(int Slot, int Page)
{
    if ((Page == UTS_PAGE_BUTTONS || Page == UTS_PAGE_BUTTONS_GUEST) && Slot >= 0 && Slot <= UTS_MAX_SLOTS) gCapture[Slot] = -1;
}



void SetDeadZone(void* PI, float Dz)
{
    for (int i = 0; i < 4; ++i)
    {
        FInputAxisProperties P = {};
        FKeyAbi K = { gAxisName[i], nullptr, nullptr };
        if (!gAxisName[i] || !pGetAxis(PI, &K, &P)) continue;
        P.DeadZone = Dz;
        FKeyAbi K2 = { gAxisName[i], nullptr, nullptr };
        pSetAxis(PI, &K2, &P);
    }
}
} // namespace

// ---------------------------------------------------------------------------
void Controls_AimDefaults(FUTSProfile& P)
{
    P.YawSpeed = 320.f; P.PitchSpeed = 200.f; P.AimCurve = 1; P.AimExponent = 2.f; P.TurnBoost = 1.5f; P.TurnBoostMs = 250.f;
    P.ZoomSens = 1.f; P.AimSmooth = 0; P.DeadZoneOuter = 0.95f; P.AimAssist = 0;
}

void Controls_Defaults(FUTSProfile& P)
{
    P.DeadZone = 0.15f; P.CrouchToggle = 0; P.HasBinds = 0;   // M3: 0.15 (reference) for new profiles; saved 0.25 values stay valid
    for (int a = 0; a < UTS_BIND_ACTIONS; ++a) P.Bind[a] = -1;
    Controls_AimDefaults(P);
    P.ParseSeen = 0;
}

namespace
{
const wchar_t* const kCurveKw[] = { L"linear", L"standard", L"dynamic", L"custom" };
const wchar_t* const kAssistKw[] = { L"off", L"low", L"standard" };
const wchar_t* const kOffOnKw[] = { L"off", L"on" };
bool Num(const wchar_t* Val, double Lo, double Hi, float* Out)
{
    wchar_t* E = nullptr; double D = wcstod(Val, &E);
    if (E == Val || D < Lo || D > Hi) return false;
    *Out = (float)D; return true;
}
int Pick(const wchar_t* Val, const wchar_t* const* Kw, int N)
{
    for (int i = 0; i < N; ++i) if (!_wcsicmp(Val, Kw[i])) return i;
    wchar_t* E = nullptr; long V = wcstol(Val, &E, 10);
    return (E != Val && !*E && V >= 0 && V < N) ? (int)V : -1;
}
} // namespace

bool Controls_ParseKV(FUTSProfile& P, const wchar_t* Kw, const wchar_t* Val, const wchar_t* Rest, bool* Bad)
{
    // M3 aim feel (out-of-range values are rejected: the current value stays)
    float F; int I;
    if (!_wcsicmp(Kw, L"yaw_speed")) { if (Num(Val, 10, 1000, &F)) { P.YawSpeed = F; P.ParseSeen |= 1; } else *Bad = true; return true; }
    if (!_wcsicmp(Kw, L"pitch_speed")) { if (Num(Val, 10, 1000, &F)) { P.PitchSpeed = F; P.ParseSeen |= 1; } else *Bad = true; return true; }
    if (!_wcsicmp(Kw, L"aim_curve")) { if ((I = Pick(Val, kCurveKw, 4)) >= 0) P.AimCurve = I; else *Bad = true; return true; }
    if (!_wcsicmp(Kw, L"aim_exponent")) { if (Num(Val, 0.5, 4, &F)) P.AimExponent = F; else *Bad = true; return true; }
    if (!_wcsicmp(Kw, L"turn_boost")) { if (Num(Val, 1, 3, &F)) P.TurnBoost = F; else *Bad = true; return true; }
    if (!_wcsicmp(Kw, L"turn_boost_ms")) { if (Num(Val, 0, 2000, &F)) P.TurnBoostMs = F; else *Bad = true; return true; }
    if (!_wcsicmp(Kw, L"zoom_sens")) { if (Num(Val, 0.25, 2, &F)) P.ZoomSens = F; else *Bad = true; return true; }
    if (!_wcsicmp(Kw, L"aim_smooth")) { if ((I = Pick(Val, kOffOnKw, 2)) >= 0) P.AimSmooth = I; else *Bad = true; return true; }
    if (!_wcsicmp(Kw, L"deadzone_outer")) { if (Num(Val, 0.1, 1, &F)) P.DeadZoneOuter = F; else *Bad = true; return true; }
    if (!_wcsicmp(Kw, L"aim_assist")) { if ((I = Pick(Val, kAssistKw, 3)) >= 0) P.AimAssist = I; else *Bad = true; return true; }
    if (!_wcsicmp(Kw, L"deadzone"))
    {
        wchar_t* E = nullptr; double D = wcstod(Val, &E);
        if (E != Val && D >= 0 && D <= 0.5) P.DeadZone = (float)D; else *Bad = true;
        return true;
    }
    if (!_wcsicmp(Kw, L"crouch"))
    {
        if (!_wcsicmp(Val, L"toggle")) P.CrouchToggle = 1; else if (!_wcsicmp(Val, L"hold")) P.CrouchToggle = 0; else *Bad = true;
        return true;
    }
    if (!_wcsicmp(Kw, L"bind") || !_wcsicmp(Kw, L"unbind"))
    {
        // bind <Gamepad_Key> "<Tag>"  |  unbind "<Tag>". The first such line of a file starts a fresh table.
        if (P.HasBinds != 2) { for (int a = 0; a < UTS_BIND_ACTIONS; ++a) P.Bind[a] = -1; P.HasBinds = 2; }
        bool Un = !_wcsicmp(Kw, L"unbind");
        wchar_t Tag[64] = L"";
        const wchar_t* S = Un ? Val : Rest;
        if (!Un)
        {
            while (S && (*S == L' ' || *S == L'\t')) ++S;
            int n = 0;
            if (S && *S == L'"') { ++S; while (*S && *S != L'"' && n < 63) Tag[n++] = *S++; }
            else while (S && *S && *S != L' ' && n < 63) Tag[n++] = *S++;
            Tag[n] = 0;
        }
        else wcsncpy_s(Tag, S, _TRUNCATE);
        int A = -1;
        for (int a = 0; a < kNumActs; ++a) if (!_wcsicmp(kActs[a].Tag, Tag)) A = a;
        int K = Un ? -1 : Input_KeyFromName(Val);
        if (A < 0 || (!Un && (K < 0 || !IsBindable(K)))) { *Bad = true; return true; }
        P.Bind[A] = (int8_t)K;
        return true;
    }
    return false;
}

void Controls_ParseDone(FUTSProfile& P)
{
    if (P.HasBinds == 2) P.HasBinds = 1;
    // M3 migration: an old file has look_sens (a multiplier on UT's stock stick speed) and no yaw/pitch speeds.
    if ((P.ParseSeen & 2) && !(P.ParseSeen & 1))
    {
        float L = P.LookSens;
        P.YawSpeed = fminf(1000.f, fmaxf(10.f, 320.f * L));
        P.PitchSpeed = fminf(1000.f, fmaxf(10.f, 200.f * L));
        UTSplit_Log(L"controls: migrated look_sens %.2f -> yaw %.0f / pitch %.0f deg/s", L, P.YawSpeed, P.PitchSpeed);
    }
    if (P.DeadZoneOuter < P.DeadZone + 0.1f) P.DeadZoneOuter = fminf(1.f, P.DeadZone + 0.1f);
    P.LookSens = 1.f;   // UT's own right-stick sensitivity is no longer used for pads (the aim code owns the stick)
    P.ParseSeen = 0;
}

void Controls_SaveText(const FUTSProfile& P, wchar_t* Out, size_t Count)
{
    size_t L = 0;
    auto Put = [&](const wchar_t* Fmt, ...) {
        if (L + 1 >= Count) return;
        va_list A; va_start(A, Fmt);
        int N = _vsnwprintf_s(Out + L, Count - L, _TRUNCATE, Fmt, A);
        va_end(A);
        if (N > 0) L += (size_t)N;
    };
    Out[0] = 0;
    Put(L"deadzone \"%.2f\"\r\ncrouch \"%s\"\r\n", P.DeadZone, P.CrouchToggle ? L"toggle" : L"hold");
    Put(L"yaw_speed \"%.0f\"\r\npitch_speed \"%.0f\"\r\naim_curve \"%s\"\r\naim_exponent \"%.1f\"\r\nturn_boost \"%.1f\"\r\n"
        L"turn_boost_ms \"%.0f\"\r\nzoom_sens \"%.2f\"\r\naim_smooth \"%s\"\r\ndeadzone_outer \"%.2f\"\r\naim_assist \"%s\"\r\n",
        P.YawSpeed, P.PitchSpeed, kCurveKw[(P.AimCurve >= 0 && P.AimCurve < 4) ? P.AimCurve : 1], P.AimExponent, P.TurnBoost,
        P.TurnBoostMs, P.ZoomSens, kOffOnKw[P.AimSmooth ? 1 : 0], P.DeadZoneOuter, kAssistKw[(P.AimAssist >= 0 && P.AimAssist < 3) ? P.AimAssist : 0]);
    if (P.HasBinds)
    {
        Put(L"// pad buttons: bind <Gamepad_Key> \"<UT action>\" (the whole table; unlisted actions are unbound)\r\n");
        for (int a = 0; a < kNumActs; ++a)
        {
            if (P.Bind[a] >= PK_NUM_AXES && P.Bind[a] < PK_COUNT) Put(L"bind %s \"%s\"\r\n", Input_KeyName(P.Bind[a]), kActs[a].Tag);
            else Put(L"unbind \"%s\"\r\n", kActs[a].Tag);
        }
    }
}

namespace
{
// Signature of the pad mappings of our actions in a PlayerInput (name + key, in order): lets the 1 Hz check see that UT
// rebuilt P1's mappings from its own GameActions (ApplyAllSettings, its settings menu) without re-applying every second.
uint32_t LiveSig(void* PI)
{
    FArray* AM = (FArray*)((uint8_t*)PI + OFF_UPlayerInput_ActionMappings);
    if (!AM->Data || AM->Num <= 0 || AM->Num > 4096 || AM->Max < AM->Num) return 0;
    uint32_t H = 2166136261u;
    auto Mix = [&](uint32_t V) { H = (H ^ V) * 16777619u; };
    for (int i = 0; i < AM->Num; ++i)
    {
        uint8_t* E = AM->Data + (size_t)i * gAkmStride;
        int K = PadKeyOf(*(uint64_t*)(E + oActKey));
        if (K < 0) continue;
        uint64_t Nm = *(uint64_t*)(E + oActName);
        Mix((uint32_t)Nm); Mix((uint32_t)(Nm >> 32)); Mix((uint32_t)K);
    }
    Mix((uint32_t)AM->Num);
    return H;
}

void P1BaseDz(void* PI)
{
    if (PI == gP1BaseDzPI) return;
    gP1BaseDzPI = PI;
    for (int i = 0; i < 4; ++i)
    {
        FInputAxisProperties P = {};
        FKeyAbi K = { gAxisName[i], nullptr, nullptr };
        gP1BaseDzHave[i] = gAxisName[i] && pGetAxis(PI, &K, &P);
        gP1BaseDz[i] = P.DeadZone;
    }
}

// 0.0.0.19: Player 1 on a Guest / named profile. Obj is UT's REAL profile (UT saves it), so the pad table goes into its
// GameActions only for the one ApplyInputSettings call that rebuilds P1's PlayerInput, and the original FKey bytes (name +
// details pointer) are put back right after (looked up again by action tag, in case the call reallocated the array).
// Crouch toggle and the deadzone are PlayerInput state only. Re-applied when the PI / object / table changes or when UT
// rebuilt the mappings itself (LiveSig).
void ApplyP1(void* LP, void* Obj, void* PC, void* PI, const wchar_t* Why)
{
    if (!Obj || !ResolveLayout()) return;
    LoadDefaults(Obj);
    FUTSProfile* D = Profiles_SlotData(1);
    FApplied& A = gApplied[1];
    int8_t Want[UTS_BIND_ACTIONS];
    bool Swapped = false;
    if (D->HasBinds) memcpy(Want, D->Bind, UTS_BIND_ACTIONS);
    else { ReadTable(Obj, Want); Swapped = SwapShoulders(Want); }
    uint32_t H = TableHash(D);
    for (int a = 0; a < kNumActs; ++a) H = (H ^ (uint32_t)(uint8_t)Want[a]) * 16777619u;
    if (A.PI != PI || A.Obj != Obj || A.Hash != H || LiveSig(PI) != A.Live)
    {
        P1BaseDz(PI);
        FKeyAbi Saved[UTS_BIND_ACTIONS]; bool Have[UTS_BIND_ACTIONS];
        for (int a = 0; a < kNumActs; ++a)
        {
            uint8_t* E = FindAction(Obj, a);
            Have[a] = E != nullptr;
            if (E) memcpy(&Saved[a], E + oPadKey, sizeof(FKeyAbi));
        }
        WriteTable(Obj, Want);
        int Back = RenameCrouch(PI, gNameToggleCrouch, gNameCrouch);
        pApplyInput(Obj, LP);   // rebuilds P1's PlayerInput from the table above
        int Restored = 0;
        for (int a = 0; a < kNumActs; ++a)
            if (uint8_t* E = Have[a] ? FindAction(Obj, a) : nullptr) { memcpy(E + oPadKey, &Saved[a], sizeof(FKeyAbi)); ++Restored; }
        int Tog = 0;
        if (D->CrouchToggle) { Tog = RenameCrouch(PI, gNameCrouch, gNameToggleCrouch); pRebuild(PI, false); }
        A.PI = PI; A.Obj = Obj; A.Hash = H; A.Live = LiveSig(PI);
        A.DzPI = nullptr;   // ApplyInputSettings may have rewritten the axis config: deadzone again below
        wchar_t Txt[1024], W[256]; TableText(Want, Txt, _countof(Txt)); LiveWeapons(LP, W, _countof(W));
        UTSplit_Log(L"controls: P1 applied (%s): live mappings only (ApplyInputSettings with the table, then UT's %d GameActions keys put "
                    L"back) -> PC %p PlayerInput %p; %s table; crouch %s (%d -> ToggleCrouch, %d restored); table: %s; live:%s", Why, Restored,
                    PC, PI, D->HasBinds ? L"profile" : Swapped ? L"default (UT's, shoulders swapped: RB next)" : L"UT's (kept)",
                    D->CrouchToggle ? L"toggle" : L"hold", Tog, Back, Txt, W);
    }
    if (A.DzPI != PI || fabsf(A.Dz - D->DeadZone) > 1e-4f)
    {
        P1BaseDz(PI);
        SetDeadZone(PI, D->DeadZone);
        A.DzPI = PI; A.Dz = D->DeadZone;
        UTSplit_Log(L"controls: P1 deadzone %.2f on both sticks (PlayerInput %p; UT's own was %.2f)", D->DeadZone, PI, gP1BaseDz[0]);
    }
}
} // namespace

// 0.0.0.19: Player 1 back on "UT's own": UT's GameActions (never changed) rebuild P1's PlayerInput, UT's deadzones back.
void Controls_P1Restore(void* LP, void* Obj, void* PC, void* PI)
{
    gApplied[1] = FApplied{};
    gP1SwapPI = nullptr; gP1SwapLogged = -1; gP1CheckMs = 0;   // the shoulder check runs again at once
    if (!gReady || !LP || !PI || !ResolveLayout()) return;
    int Back = RenameCrouch(PI, gNameToggleCrouch, gNameCrouch);
    if (Obj) pApplyInput(Obj, LP);
    if (PI == gP1BaseDzPI)
        for (int i = 0; i < 4; ++i)
        {
            if (!gP1BaseDzHave[i]) continue;
            FInputAxisProperties P = {};
            FKeyAbi K = { gAxisName[i], nullptr, nullptr };
            if (!pGetAxis(PI, &K, &P)) continue;
            P.DeadZone = gP1BaseDz[i];
            FKeyAbi K2 = { gAxisName[i], nullptr, nullptr };
            pSetAxis(PI, &K2, &P);
        }
    UTSplit_Log(L"controls: P1 back to UT's own binds (ApplyInputSettings with UT's GameActions, %d ToggleCrouch restored) and deadzone "
                L"%.2f; PC %p PlayerInput %p", Back, gP1BaseDz[0], PC, PI);
    gP1BaseDzPI = nullptr;
}

void Controls_Apply(int Slot, void* LP, void* Obj, void* PC, void* PI, const wchar_t* Why)
{
    if (!gReady || Slot < 1 || Slot > UTS_MAX_SLOTS || !LP || !PC || !PI) return;
    if (Slot == 1) { if (!Profiles_SlotUTOwn(1)) ApplyP1(LP, Obj, PC, PI, Why); return; }
    if (Obj) LoadDefaults(Obj);
    FUTSProfile* D = Profiles_SlotData(Slot);
    FApplied& A = gApplied[Slot];
    if (Why && !wcscmp(Why, L"join")) A = FApplied{};   // a new player in this slot: apply everything again
    uint32_t H = TableHash(D);
    if (Obj && ResolveLayout() && (A.PI != PI || A.Obj != Obj || A.Hash != H))
    {
        bool Swapped = false;
        if (D->HasBinds) WriteTable(Obj, D->Bind);
        else
        {
            // no own table: UT's (copied from P1's UT profile) with the stock shoulders swapped (RB next, LB previous)
            int8_t Cur[UTS_BIND_ACTIONS]; ReadTable(Obj, Cur);
            Swapped = SwapShoulders(Cur);
            if (Swapped) WriteTable(Obj, Cur);
        }
        int Back = RenameCrouch(PI, gNameToggleCrouch, gNameCrouch);   // so ApplyInputSettings removes them with the rest
        pApplyInput(Obj, LP);   // rebuilds THIS PC's PlayerInput from THIS player's GameActions
        int Tog = 0;
        if (D->CrouchToggle) { Tog = RenameCrouch(PI, gNameCrouch, gNameToggleCrouch); pRebuild(PI, false); }
        A.PI = PI; A.Obj = Obj; A.Hash = H;
        int8_t T[UTS_BIND_ACTIONS]; ReadTable(Obj, T);
        wchar_t Txt[1024]; TableText(T, Txt, _countof(Txt));
        UTSplit_Log(L"controls: P%d applied (%s): ApplyInputSettings(obj %p, LP %p) -> PC %p PlayerInput %p; %s table; crouch %s "
                    L"(%d pad mapping(s) -> ToggleCrouch, %d restored); GameActions: %s", Slot, Why, Obj, LP, PC, PI,
                    D->HasBinds ? L"profile" : Swapped ? L"default (UT's, shoulders swapped: RB next)" : L"UT's (kept)", D->CrouchToggle ? L"toggle" : L"hold", Tog, Back, Txt);
    }
    if (A.DzPI != PI || fabsf(A.Dz - D->DeadZone) > 1e-4f)
    {
        SetDeadZone(PI, D->DeadZone);
        A.DzPI = PI; A.Dz = D->DeadZone;
        FInputAxisProperties P = {};
        FKeyAbi K = { gAxisName[0], nullptr, nullptr };
        bool Have = gAxisName[0] && pGetAxis(PI, &K, &P);
        UTSplit_Log(L"controls: P%d deadzone %.2f on both sticks (PlayerInput %p; Gamepad_LeftX now %.2f%s)", Slot, D->DeadZone, PI,
                    P.DeadZone, Have ? L"" : L", no axis config");
    }
}

// 0.0.0.10: P1 on a pad keeps UT's own GameActions (never written: they are saved into P1's UT profile), but its live
// PlayerInput gets the same RB-next / LB-previous swap: the pad shoulder mappings of NextWeapon / PrevWeapon swap names in
// UPlayerInput::ActionMappings, then ForceRebuildingKeyMaps(false). Re-checked every second (UT re-applies its settings on
// some menu changes). Only the stock pair (NextWeapon on LB and PrevWeapon on RB) is swapped.
void Controls_P1Tick()
{
    if (!gReady || !ResolveLayout() || oPCInput <= 0 || !gNameNextWeapon || !gNamePrevWeapon) return;
    // 0.0.0.19: Player 1's profile (Guest / named / UT's own): applied and re-checked by profiles.cpp (every frame, cheap)
    if (void* LP1 = P1LP()) Profiles_Watch(1, LP1, LP1, false);
    if (!Profiles_SlotUTOwn(1)) return;   // Guest / named: the whole pad table (with its shoulders) is ApplyP1's
    ULONGLONG Now = GetTickCount64();
    if (Now - gP1CheckMs < 1000) return;
    gP1CheckMs = Now;
    if (Players_SlotPad(1) < 0) return;   // P1 on keyboard+mouse: UT's binds untouched
    void* LP = P1LP();
    void* PC = LP ? *(void**)((uint8_t*)LP + 0x30 /*UPlayer::PlayerController*/) : nullptr;
    void* PI = PC ? *(void**)((uint8_t*)PC + oPCInput) : nullptr;
    if (!PI) return;
    FArray* AM = (FArray*)((uint8_t*)PI + OFF_UPlayerInput_ActionMappings);
    if (!AM->Data || AM->Num <= 0 || AM->Num > 4096 || AM->Max < AM->Num) return;
    uint8_t* NextLB = nullptr; uint8_t* PrevRB = nullptr; bool NextRB = false, PrevLB = false;
    for (int i = 0; i < AM->Num; ++i)
    {
        uint8_t* E = AM->Data + (size_t)i * gAkmStride;
        uint64_t Nm = *(uint64_t*)(E + oActName);
        int K = PadKeyOf(*(uint64_t*)(E + oActKey));
        if (Nm == gNameNextWeapon && K == PK_LB) NextLB = E;
        if (Nm == gNamePrevWeapon && K == PK_RB) PrevRB = E;
        if (Nm == gNameNextWeapon && K == PK_RB) NextRB = true;
        if (Nm == gNamePrevWeapon && K == PK_LB) PrevLB = true;
    }
    int State = (NextLB && PrevRB) ? 1 : (NextRB && PrevLB) ? 2 : 0;
    if (State == 1)
    {
        *(uint64_t*)(NextLB + oActName) = gNamePrevWeapon;
        *(uint64_t*)(PrevRB + oActName) = gNameNextWeapon;
        pRebuild(PI, false);
        UTSplit_Log(L"controls: P1 (pad) PlayerInput %p: NextWeapon LB -> RB, PrevWeapon RB -> LB (live mappings only; UT's GameActions "
                    L"and P1's UT profile untouched)", PI);
        State = 2;
    }
    if (State != gP1SwapLogged || PI != gP1SwapPI)
    {
        gP1SwapLogged = State; gP1SwapPI = PI;
        UTSplit_Log(L"controls: P1 (pad) shoulders: %s", State == 2 ? L"RB = NextWeapon, LB = PrevWeapon"
                                                         : L"custom UT binds (not the stock LB/RB pair): left as they are");
    }
}

void Controls_Init()
{
    for (int s = 0; s <= UTS_MAX_SLOTS; ++s) gCapture[s] = -1;
    const wchar_t* Core = L"UE4-Core-Win64-Shipping.dll";
    const wchar_t* CUO = L"UE4-CoreUObject-Win64-Shipping.dll";
    const wchar_t* Eng = L"UE4-Engine-Win64-Shipping.dll";
    const wchar_t* UT = L"UE4-UnrealTournament-Win64-Shipping.dll";
    PPO_t PPOCur = nullptr;
    bool Ok = true;
    Ok &= Res(pFNameCtor, Core, "??0FName@@QEAA@PEB_WW4EFindName@@@Z");
    Ok &= Res(pFindProp, CUO, "?FindPropertyByName@UStruct@@QEBAPEAVUProperty@@VFName@@@Z");
    Ok &= Res(pPropOffset, CUO, "?GetOffset_ForInternal@UProperty@@QEBAHXZ");
    Ok &= Res(pClsProfile, UT, "?StaticClass@UUTProfileSettings@@SAPEAVUClass@@XZ");
    Ok &= Res(pStructKCI, UT, "?StaticStruct@FKeyConfigurationInfo@@SAPEAVUScriptStruct@@XZ");
    Ok &= Res(pStructAKM, Eng, "?StaticStruct@FInputActionKeyMapping@@SAPEAVUScriptStruct@@XZ");
    Ok &= Res(pApplyInput, UT, "?ApplyInputSettings@UUTProfileSettings@@QEAAXPEAVUUTLocalPlayer@@@Z");
    Ok &= Res(pGetDefaults, UT, "?GetDefaultGameActions@UUTProfileSettings@@QEAAXAEAV?$TArray@UFKeyConfigurationInfo@@VFDefaultAllocator@@@@@Z");
    Ok &= Res(pRebuild, Eng, "?ForceRebuildingKeyMaps@UPlayerInput@@QEAAX_N@Z");
    Ok &= Res(pGetAxis, Eng, "?GetAxisProperties@UPlayerInput@@QEAA_NUFKey@@AEAUFInputAxisProperties@@@Z");
    Ok &= Res(pSetAxis, Eng, "?SetAxisProperties@UPlayerInput@@QEAAXUFKey@@AEBUFInputAxisProperties@@@Z");
    Ok &= Res(PPOCur, UT, "?__PPO__CurrentProfileSettings@UUTLocalPlayer@@SAIXZ");
    Ok &= Res(pVPGetGI, Eng, "?GetGameInstance@UGameViewportClient@@QEBAPEAVUGameInstance@@XZ");
    Ok &= Res(pFirstLP, Eng, "?GetFirstGamePlayer@UGameInstance@@QEBAPEAVULocalPlayer@@XZ");
    Res(pClsPC, Eng, "?StaticClass@APlayerController@@SAPEAVUClass@@XZ");   // 0.0.0.10: P1 shoulder swap (optional)
    if (Ok) gOffCurProfile = PPOCur();
    gReady = Ok && gOffCurProfile > 0x28 && gOffCurProfile < 0x4000;
    bool Pages = gReady;
    if (Pages)
    {
        FUTSExtProvider P = {};
        P.FirstPage = UTS_PAGE_CONTROLS; P.LastPage = UTS_PAGE_BUTTONS_GUEST;
        P.Build = &PageBuild; P.Change = &PageChanged; P.Accept = &PageAction; P.Key = &PageKey; P.Capturing = &PageCapturing; P.Left = &PageLeft;
        UTSplit_OverlayAddProvider(P);
    }
    UTSplit_Log(L"controls: %s (pages %s)", gReady ? L"ready" : L"OFF (missing exports)", Pages ? L"registered" : L"not registered");
}

bool Controls_Exec(const wchar_t* Rest)
{
    if (_wcsnicmp(Rest, L"binds", 5) != 0) return false;
    if (!gReady || !ResolveLayout()) { UTSplit_Log(L"controls: not ready"); return true; }
    LogTables(L"utsplit.binds");
    return true;
}
