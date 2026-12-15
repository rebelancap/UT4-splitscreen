// UTSplit M1 T4 — profiles v1 (DESIGN.md §3, reference §2).
//
// Store: text files under Documents\UnrealTournament\Saved\UTSplit\profiles\<key>.txt (`keyword "value"` lines),
// _guest.txt (guest defaults) and _padlast.txt (XInput slot -> last profile key). Guest = in-memory copy of _guest.
// UT side: every extra local player gets a duplicate of P1's UUTProfileSettings (CurrentProfileSettings), our fields
// are written onto it and onto that player's PC; P2..P4 never save UT's user_profile_2.local.
#pragma once
#include <stdint.h>
#include <stddef.h>

struct funchook;

enum { UTS_MAX_PROFILES = 64, UTS_NAME_MAX = 20, UTS_BIND_ACTIONS = 24 };

struct FUTSProfile
{
    wchar_t   Name[UTS_NAME_MAX + 1];   // "" for the guest defaults
    wchar_t   Key[UTS_NAME_MAX + 1];    // file name without .txt
    int       InvertLook;               // 0/1
    float     Fov;                      // 80..120 (UT's FOV_CONFIG_MIN/MAX)
    float     LookSens;                 // 0.25..3.0, multiplier on UT's right-stick sensitivity
    int       AutoSwitch;               // 0/1 (UUTProfileSettings::bAutoWeaponSwitch)
    uint64_t  DirtyMs;                  // first unsaved change (0 = clean); autosave 1000 ms later
    // M2 controls (controls.cpp)
    float     DeadZone;                 // 0..0.5, UE axis DeadZone on both sticks (UT default 0.25)
    int       CrouchToggle;             // 0 hold, 1 toggle (the pad's crouch button maps to UT's ToggleCrouch action)
    int       HasBinds;                 // 0 = keep the layout UT gave this player; 1 = Bind[] is the whole pad table
    int8_t    Bind[UTS_BIND_ACTIONS];   // per Controls action (controls.cpp table): EPadKey, -1 = unbound
    // M3 aim feel (aim.cpp, reference §2.2/§6); applied to the right stick of a pad player in the InputAxis/Tick hooks
    float     YawSpeed;                 // 10..1000 deg/s at full stick (320)
    float     PitchSpeed;               // 10..1000 deg/s (200)
    int       AimCurve;                 // 0 linear, 1 standard (power 2), 2 dynamic (S-curve), 3 custom (AimExponent)
    float     AimExponent;              // 0.5..4 (2)
    float     TurnBoost;                // 1..3 (1.5), yaw only, while deflection > 0.9
    float     TurnBoostMs;              // 0..2000 ms ramp (250)
    float     ZoomSens;                 // 0.25..2 (1 = proportional to the magnification)
    int       AimSmooth;                // 0/1 (0)
    float     DeadZoneOuter;            // 0.1..1 (0.95), right stick (radial)
    int       AimAssist;                // 0 off, 1 low, 2 standard (0)
    // 0.0.0.21 HUD + character (profiles.cpp "HUD and character"): choice indices; 0 = UT's own value (key missing in the file)
    int       WeaponHand;               // 0 UT's, 1 right, 2 left, 3 centre, 4 hidden (UUTProfileSettings::WeaponHand = i - 1)
    int       HudScale;                 // 0 UT's, i -> 40 + 10 i % (50..150) (HUDWidgetScaleOverride)
    int       HudOpacity;               // 0 UT's, i -> 10 i % (10..100) (HUDWidgetOpacity)
    int       Crosshair;                // 0 UT's (per weapon), i -> kCrosshairs[i - 1] (one crosshair for every weapon)
    int       CrossScale;               // i -> 50 + 10 i % (50..200), default 5 (100 %)
    int       CrossColor;               // index into kCrossColors (0 white)
    int       Character;                // 0 UT's, i -> kCharacters[i - 1] (AUTCharacterContent class path)
    int       ParseSeen;                // parse-time only: bit 0 = yaw_speed/pitch_speed seen, bit 1 = old look_sens seen
};

// ---- Bridge: implemented in UTSplit.cpp ----
// Name path: GetNickname (login URL) + the AUTPlayerState::SetPlayerName hook. PlayerState may be null (before the
// player exists: only the name for its login is set).
void UTSplit_SetSlotName(int Slot, const wchar_t* Name, void* PlayerState);
// M3: aim assist marker on the scoreboard name (" +" appended to the shown name only; the profile name never has it).
void UTSplit_SetSlotMark(int Slot, int Level, void* PlayerState);   // 0 none, 1 Low " +", 2 Standard " ++"
// 0.0.0.19: slot 1 = Player 1: a name sets P1's shown name (standalone / listen host only); null = back to UT's own name.
const wchar_t* UTSplit_P1UTName();                 // UT's own login name of Player 1 (original GetNickname), "" = none yet
void           UTSplit_P1Saving(bool Enter);      // around Player 1's UT profile save: GetNickname gives UT's own name
bool           UTSplit_SlotNameOurs(int Slot);     // we set that slot's shown name (P2..P4; P1 on Guest / named, not a LAN client)

// ---- Store ----
void               Profiles_Init();
int                Profiles_Count();
const FUTSProfile* Profiles_At(int Index);
const FUTSProfile* Profiles_GuestDefaults();
FUTSProfile*       Profiles_GuestDefaultsEdit();   // M2: Guest defaults pages edit the template ...
void               Profiles_GuestDefaultsSave();   // ... and save _guest.txt (affects players who join afterwards)
// Cleans In into Out (UTS_NAME_MAX + 1). Returns 0 ok, 1 empty, 2 reserved, 3 exists (Out = the clean name), 4 full.
int                Profiles_CheckName(const wchar_t* In, wchar_t* Out);
int                Profiles_Create(const wchar_t* CleanName, const FUTSProfile* From);   // index or -1; saved at once
bool               Profiles_Delete(int Index);     // a slot that used it goes on as a Guest (keeps its settings)
// 0.0.0.21 Rename (Profile page): Index = the slot's own profile. 0 ok (Out = the new name, maybe "Name 2" on a clash),
// 1 empty, 2 reserved, 5 in use by another player, 6 could not write the file.
int                Profiles_Rename(int Slot, int Index, const wchar_t* NewName, wchar_t* Out);
int                Profiles_PadLast(int Pad);      // index or -1
void               Profiles_SetPadLast(int Pad, int Index);   // -1 = Guest

// ---- Per player (slot 1..4) ----
// 0.0.0.19: Player 1 plays as Guest (default, "Player 1", settings kept in _p1guest.txt), a named profile, or UT's own
// (Profiles_AssignSlot(1, UTS_PROFILE_UT): UT's login name, UT profile and binds; aim rows from _p1.txt). The choice is the
// `p1 "<key>|guest|ut"` line of _padlast.txt.
enum { UTS_PROFILE_UT = -2 };
bool           Profiles_SlotUTOwn(int Slot);       // true only for Player 1 on "UT's own"
void*          Profiles_SlotPS(int Slot);          // that player's PlayerState (P1: the first local player's), null = none
int            Profiles_SlotIndex(int Slot);       // -1 = Guest
FUTSProfile*   Profiles_SlotData(int Slot);        // live settings (the guest copy or the store record)
const wchar_t* Profiles_SlotName(int Slot);        // "Ann" / "Player N"
int            Profiles_SlotUsing(int Index);      // slot that plays as profile Index, 0 = none
void           Profiles_AssignSlot(int Slot, int Index, bool KeepSettings);   // -1 = Guest; saves the old one first
void           Profiles_SlotFreed(int Slot);
void           Profiles_Edited(int Slot);          // a row changed: apply to UT at once + autosave (named)
void           Profiles_Tick();

// 0.0.0.21: the HUD / character rows (Profile page, Guest defaults page). Field = offset of the int in FUTSProfile.
struct FUTSHudRow { const wchar_t* Label; const wchar_t* Help; const wchar_t* const* Choices; int NumChoices; size_t Field; };
int Profiles_HudRows(const FUTSHudRow** Out);      // row count; rows with Field == offsetof(CrossScale/CrossColor) need a crosshair
inline int* Profiles_HudField(FUTSProfile* P, const FUTSHudRow& R) { return (int*)((uint8_t*)P + R.Field); }
bool Profiles_HudRowNeedsCrosshair(const FUTSHudRow& R);

// ---- UT side ----
int  Profiles_PrepareHooks(funchook* Hooks);       // SaveProfileSettings / SaveLocalProfileSettings guards
// Each tick for every used slot 2..4: duplicates P1's UUTProfileSettings for a new LP and applies the profile; re-applies
// the per-PC part when the PC changes (travel). Force = apply now (after a join or profile switch).
// 0.0.0.19: slot 1 = Player 1 (from Controls_P1Tick every frame): applies the Guest / named profile as live state only
// (FOV on the PC + camera, auto switch with a save guard, name, binds, deadzone), re-checked once a second; going back to
// UT's own restores UT's values.
void Profiles_Watch(int Slot, void* LP, void* LP0, bool Force);
void* Profiles_SlotLP(int Slot);                   // M2: the LP last applied to (slots 1..4 since 0.0.0.19), else null
// Test driver (after "utsplit."): p1save = call UT's exported UUTLocalPlayer::SaveProfileSettings on Player 1's
// local player (through our hook, as UT's own settings dialog would): writes UT's user_profile_2.local.
bool Profiles_Exec(const wchar_t* Rest);
