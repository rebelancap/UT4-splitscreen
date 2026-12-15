// UTSplit M2 T1 — match options page. See matchopts.h, docs/DESIGN.md §6 and docs/REFERENCE-Q3E-UX.md §4.
//
// Header-free like the rest: UE/UT functions by decorated export, object fields by UE reflection
// (UStruct::FindPropertyByName + UProperty::GetOffset_ForInternal) on the live game mode's class, so the page shows
// the values the running match really uses. Raw layouts used: UObjectBase::ClassPrivate +0x10, NamePrivate +0x18,
// FName = 8 bytes (shipping), FAssetData (AssetRegistry/Public/AssetData.h, 4.15) = 6 FNames + TSharedMapView (16) +
// TArray<int32> ChunkIDs + uint32 PackageFlags = 0x58 bytes.
//
// Apply: "on exit" rows -> one `open <Map>?Game=...` through UUTGameEngine::Exec on the tick after the page is left.
// "Now" rows (exported setters): Time limit, Goal score (DM / TDM / Duel: AUTGameState::SetTimeLimit,
// SetRemainingTime, SetGoalScore + the game mode's reflected TimeLimit/GoalScore) and Bots (AUTGameMode::SetBotCount).
// Team damage has no URL option: after our travel the plugin writes AUTTeamGameMode::TeamDamagePct (reflected).
// 0.0.0.20: Bot skill (GameDifficulty + AUTBot::InitializeSkill on every bot; "Mixed" = a random level per bot), Force
// respawn, Respawn wait (+ AUTGameState::SetRespawnWaitTime), Start with armor, Balance teams and Team damage are written
// on the running authority game mode too ("Applies now."); the URL still carries them for a travel.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include <share.h>
#include <math.h>

#include "overlay.h"
#include "players.h"
#include "matchopts.h"
#include "net.h"
#include "funchook.h"

namespace
{
// ---------------------------------------------------------------------------
// ABI
// ---------------------------------------------------------------------------
struct FStr { wchar_t* Data; int32_t Num, Max; };
struct FArr { void* Data; int32_t Num, Max; };
struct alignas(8) FNameOut { uint8_t B[16]; };
struct FAssetDataAbi
{
    uint64_t ObjectPath, PackageName, PackagePath, GroupNames, AssetName, AssetClass;
    void* TagsObj; void* TagsRef;   // TSharedMapView<FName, FString> = TSharedRef<const TMap>
    FArr ChunkIDs;
    uint32_t PackageFlags;
};
static_assert(sizeof(FAssetDataAbi) == 0x58, "FAssetData 4.15 shipping layout");

typedef void  (*FNameCtor_t)(FNameOut* This, const wchar_t* Name, int FindType);
typedef void  (*FNameToString_t)(const void* Name, FStr* Out);
typedef void  (*Free_t)(void*);
typedef void* (*StaticClass_t)();
typedef void* (*FindProp_t)(const void* Struct, uint64_t Name);
typedef int   (*PropOffset_t)(const void* Prop);
typedef bool  (*IsChildOf_t)(const void* Struct, const void* Other);
typedef void* (*GetCDO_t)(void* Class, bool bCreate);
typedef void  (*GetAssets_t)(void* Class, FArr* Out, bool bRequireEntitlements);
typedef void* (*WorldGet_t)(const void* World);
typedef FStr* (*WorldMapName_t)(const void* World, FStr* Ret);
typedef int   (*WorldNetMode_t)(const void* World);
typedef void  (*GSSetInt_t)(void* GS, int Value);
typedef bool  (*GSBool_t)(const void* GS);
typedef void  (*GMSetBots_t)(void* GM, uint8_t Count);
typedef uint32_t (*PPO_t)();
typedef void* (*GIFindLP_t)(void* GI, int ControllerId);
typedef void  (*BotInitSkill_t)(void* Bot, float NewBaseSkill);   // AUTBot::InitializeSkill (Skill = clamp(x, 0, 8) + aim timings)
typedef void  (*GSSetFloat_t)(void* GS, float Value);

FNameCtor_t pFNameCtor; FNameToString_t pFNameToString; Free_t pFree;
FindProp_t pFindProp; PropOffset_t pPropOffset; IsChildOf_t pIsChildOf; GetCDO_t pGetCDO;
GetAssets_t pGetAllAssetData, pGetAllBlueprintAssetData;
StaticClass_t pClsWorld, pClsUTGM, pClsTeamGM, pClsMutator, pClsArena, pClsSpeed, pClsWeapon, pClsUTGS;
WorldGet_t pGetAuthGM, pGetGS; WorldMapName_t pGetMapName; WorldNetMode_t pGetNetMode;
GSSetInt_t pSetTimeLimit, pSetGoalScore, pSetRemainingTime; GSBool_t pIsInProgress; GMSetBots_t pSetBotCount;
GIFindLP_t pFindLP;
BotInitSkill_t pInitSkill; GSSetFloat_t pGSSetRespawnWait; StaticClass_t pClsBot, pClsUTPS;   // 0.0.0.20
// 0.0.0.10 match options (parity rows): exported helpers and hook targets
typedef void* (*LoadClass_t)(void* Base, void* Outer, const wchar_t* Name, const wchar_t* File, uint32_t Flags, void* Sandbox);
typedef void* (*Realloc_t)(void* P, size_t Size, uint32_t Align);
typedef void* (*GetPawn_t)(const void* Controller);
typedef void* (*GetWS_t)(const void* World, bool bCheckStreaming, bool bChecked);
typedef float (*GetGravZ_t)(const void* WS);
typedef void  (*SetGrav_t)(void* GM, float G);
typedef bool  (*ModDmg_t)(void* GM, int* Damage, void* Momentum, void* Injured, void* InstigatedBy, const void* Hit, void* Causer, void* DmgType);
typedef bool  (*Relevance_t)(void* GM, void* Other);
LoadClass_t pLoadClass; Realloc_t pRealloc; GetPawn_t pGetPawn; GetWS_t pGetWS; GetGravZ_t pGetGravZ; SetGrav_t pSetGrav;
StaticClass_t pClsChar, pClsPickupInv, pClsTimedPU, pClsJumpBoots, pClsFell;
ModDmg_t pModDmgTarget, pOrigModDmg; Relevance_t pRelTarget, pOrigRel;
bool gHookDmg = false, gHookRel = false;   // prepared (installed with the rest by UTSplit.cpp)
uint32_t gOffRemaining = 0;
bool gReady = false;

const size_t OFF_UObject_Class = 0x10;
const size_t OFF_UObject_Name = 0x18;

template <typename T>
bool Res(T& Out, const wchar_t* Mod, const char* Name)
{
    HMODULE M = GetModuleHandleW(Mod);
    Out = M ? (T)GetProcAddress(M, Name) : nullptr;
    if (!Out) UTSplit_Log(L"matchopts: MISSING export %S", Name);
    return Out != nullptr;
}

void NameStr(const void* Name, wchar_t* Out, size_t N)
{
    Out[0] = 0;
    if (!Name || !pFNameToString) return;
    FStr S = {};
    pFNameToString(Name, &S);
    if (S.Data && S.Num) wcsncpy_s(Out, N, S.Data, _TRUNCATE);
    if (S.Data) pFree(S.Data);
}
void* ClassOf(const void* Obj) { return Obj ? *(void**)((const uint8_t*)Obj + OFF_UObject_Class) : nullptr; }
void ObjName(const void* Obj, wchar_t* Out, size_t N) { if (Obj) NameStr((const uint8_t*)Obj + OFF_UObject_Name, Out, N); else Out[0] = 0; }
bool IsA(const void* Obj, StaticClass_t C) { void* K = ClassOf(Obj); return K && C && pIsChildOf(K, C()); }

uint64_t NameOf(const wchar_t* S)
{
    FNameOut N = {};
    pFNameCtor(&N, S, 0 /*FNAME_Find*/);
    uint64_t V; memcpy(&V, &N, 8);
    return V;
}
int Off(void* Cls, const wchar_t* Name)
{
    uint64_t N = NameOf(Name);
    void* P = (N && Cls) ? pFindProp(Cls, N) : nullptr;
    int O = P ? pPropOffset(P) : -1;
    return (O > 0 && O < 0x8000) ? O : -1;
}
template <typename T> bool Get(const void* Obj, int O, T& V) { if (!Obj || O <= 0) return false; memcpy(&V, (const uint8_t*)Obj + O, sizeof(T)); return true; }
template <typename T> bool Set(void* Obj, int O, T V) { if (!Obj || O <= 0) return false; memcpy((uint8_t*)Obj + O, &V, sizeof(T)); return true; }

// ---------------------------------------------------------------------------
// Tables (class paths verified in work/ut4-src: DisplayName / MapPrefix in the game mode constructors,
// GameModeClassAliases in DefaultEngine.ini; weapon paths from UTEpicDefaultRulesets.h / UT source)
// ---------------------------------------------------------------------------
struct FMode
{
    const wchar_t* Label; const wchar_t* Class; const char* Static; const wchar_t* Prefix;
    bool Team; bool NowTimeGoal; bool CtfHalves; const wchar_t* GoalLabel;
    StaticClass_t Cls;
};
FMode kModes[] = {
    { L"Deathmatch",       L"UTDMGameMode",       "?StaticClass@AUTDMGameMode@@SAPEAVUClass@@XZ",       L"DM",  false, true,  false, L"Frag limit" },
    { L"Team Deathmatch",  L"UTTeamDMGameMode",   "?StaticClass@AUTTeamDMGameMode@@SAPEAVUClass@@XZ",   L"DM",  true,  true,  false, L"Goal score" },
    { L"Capture the Flag", L"UTCTFGameMode",      "?StaticClass@AUTCTFGameMode@@SAPEAVUClass@@XZ",      L"CTF", true,  false, true,  L"Capture limit" },
    { L"Duel",             L"UTDuelGame",         "?StaticClass@AUTDuelGame@@SAPEAVUClass@@XZ",         L"DM",  false, true,  false, L"Frag limit" },
    { L"Duel Showdown",    L"UTShowdownGame",     "?StaticClass@AUTShowdownGame@@SAPEAVUClass@@XZ",     L"DM",  false, false, false, L"Rounds to win" },
    { L"Showdown",         L"UTTeamShowdownGame", "?StaticClass@AUTTeamShowdownGame@@SAPEAVUClass@@XZ", L"DM",  true,  false, false, L"Rounds to win" },
    { L"Blitz",            L"UTFlagRunGame",      "?StaticClass@AUTFlagRunGame@@SAPEAVUClass@@XZ",      L"FR",  true,  false, false, L"Goal score" },
};
const int NUM_MODES = (int)(sizeof(kModes) / sizeof(kModes[0]));
const int kModeCheckOrder[] = { 5, 4, 3, 6, 2, 1, 0 };   // most derived first (IsChildOf)

const wchar_t* const kSkill[9] = { L"Novice", L"Average", L"Experienced", L"Skilled", L"Adept", L"Masterful", L"Inhuman", L"Godlike", L"Mixed" };
const int SKILL_MIXED = 8;     // 0.0.0.20: each bot a random level 0..7; the URL sends the average (3)
const int SKILL_MIXED_URL = 3;

struct FWeapon { const wchar_t* Key; const wchar_t* Label; const wchar_t* Path; bool Have; };
FWeapon kWeapons[] = {
    { L"sniper",    L"Sniper rifle",     L"/Game/RestrictedAssets/Weapons/Sniper/BP_Sniper.BP_Sniper_C", true },
    { L"shock",     L"Shock rifle",      L"/Game/RestrictedAssets/Weapons/ShockRifle/ShockRifle.ShockRifle_C", true },
    { L"rocket",    L"Rocket launcher",  L"/Game/RestrictedAssets/Weapons/RocketLauncher/BP_RocketLauncher.BP_RocketLauncher_C", true },
    { L"flak",      L"Flak cannon",      L"/Game/RestrictedAssets/Weapons/Flak/BP_FlakCannon.BP_FlakCannon_C", true },
    { L"link",      L"Link gun",         L"/Game/RestrictedAssets/Weapons/LinkGun/BP_LinkGun.BP_LinkGun_C", true },
    { L"minigun",   L"Minigun",          L"/Game/RestrictedAssets/Weapons/Minigun/BP_Minigun.BP_Minigun_C", true },
    { L"bio",       L"Bio rifle",        L"/Game/RestrictedAssets/Weapons/BioRifle/BP_BioRifle.BP_BioRifle_C", true },
    { L"lightning", L"Lightning rifle",  L"/Game/RestrictedAssets/Weapons/LightningRifle/BP_LightningRifle.BP_LightningRifle_C", true },
    { L"grenade",   L"Grenade launcher", L"/Game/RestrictedAssets/Weapons/GrenadeLauncher/BP_GrenadeLauncher.BP_GrenadeLauncher_C", true },
    { L"enforcer",  L"Enforcer",         L"/Game/RestrictedAssets/Weapons/Enforcer/Enforcer.Enforcer_C", true },
    { L"hammer",    L"Impact hammer",    L"/Game/RestrictedAssets/Weapons/ImpactHammer/BP_ImpactHammer.BP_ImpactHammer_C", true },
    { L"redeemer",  L"Redeemer",         L"/Game/RestrictedAssets/Weapons/Redeemer/BP_Redeemer.BP_Redeemer_C", true },
};
const int NUM_WEAPONS = (int)(sizeof(kWeapons) / sizeof(kWeapons[0]));

const int kTimes[] = { 0, 1, 2, 3, 4, 5, 10, 15, 20, 25, 30, 40, 50, 60 };
const int kGoals[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 15, 20, 25, 30, 40, 50, 60, 75, 100 };
const int kBots[] = { -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
const int kWaits[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
const int kSpeeds[] = { 50, 60, 70, 80, 90, 100, 110, 120, 130, 140, 150, 160, 170, 180, 190, 200 };
const int kTeamDmg[] = { 0, 50, 100 };
const int kHealth[] = { 0, 10, 25, 50, 75, 125, 150, 199 };      // 0 = Default (the pawn's own, 100)
const int kPSpeed[] = { 50, 60, 70, 80, 90, 100, 110, 120, 130, 140, 150, 160, 170, 180, 190, 200 };
const int kSpawnProt[] = { -1, 0, 1, 2, 3, 4, 5, 10 };            // -1 = Default (game's: 2 s, Duel 0, arena 0.5)
const int kTri[] = { -1, 0, 1 };                                   // Default / Off / On
const int kMercy[] = { -1, 0, 3, 5, 8, 10, 15, 20, 25, 50 };
const wchar_t* const kGravLabel[4] = { L"Off", L"Low", L"Medium", L"High" };
const float kGravFactor[4] = { 1.f, 0.75f, 0.5f, 0.25f };          // of the map's own gravity (Q3: 800 -> 600/400/200)
const wchar_t* const kGodLabel[6] = { L"Off", L"All players", L"Player 1", L"Player 2", L"Player 3", L"Player 4" };
const int ARENA_RANDOM = 100;
#define LIST(a) a, (int)(sizeof(a) / sizeof(a[0]))

int Step(const int* L, int N, int V, int Dir)   // next/previous list value around V (wraps)
{
    if (Dir > 0) { for (int i = 0; i < N; ++i) if (L[i] > V) return L[i]; return L[0]; }
    for (int i = N - 1; i >= 0; --i) if (L[i] < V) return L[i];
    return L[N - 1];
}

// ---------------------------------------------------------------------------
// Options
// ---------------------------------------------------------------------------
struct FOpts
{
    wchar_t Map[64];
    int Mode;
    int Time;          // minutes, 0 = none
    int Goal;          // 0 = none
    int Bots;          // -1 = auto (UT fills a standalone match), 0 = off, 1..15
    int Skill;         // 0..7, SKILL_MIXED (8) = a random level 0..7 per bot (0.0.0.20)
    int ForceRespawn;
    int RespawnWait;   // seconds
    int StartArmor;
    int Balance;
    int TeamDmg;       // percent: 0, 50, 100
    int Instagib;
    int Arena;         // Weapons: 0 = Default, 1 + kWeapons index = "<X> only" (WeaponArena), ARENA_RANDOM = random X per match
    int Speed;         // percent, 100 = off
    int BigHead;
    int Mercy;         // team games: AUTTeamGameMode::MercyScore (0 = off, -1 = Default: no URL option, UT keeps its own); read live like the rows above
    // 0.0.0.10 "extras": no URL option; held by the plugin (gForce) and applied to every match world (DESIGN §6.6)
    int SpawnWeap;     // Player weapons at spawn: 0 = Default (Enforcer + hammer), 1 = All weapons (GM DefaultInventory)
    int InfAmmo;       // AUTGameMode::bAmmoIsLimited = false
    int SelfDmg;       // 1 = On (default); 0 = own damage zeroed in ModifyDamage (momentum kept: rocket jumps stay)
    int FallDmg;       // 1 = On (default); 0 = UTDmgType_Fell zeroed
    int God;           // 0 off, 1 all local players, 2..5 = player 1..4 (AUTCharacter::bDamageHurtsHealth = false)
    int Health;        // 0 = Default, else Health = HealthMax = N at each spawn (all players and bots)
    int Grav;          // 0 off, 1..3 = Low / Medium / High (AUTGameMode::SetWorldGravity)
    int Powerups;      // 1 = On; 0 = UDamage / Berserk / Invisibility / Jump boots pickups removed at map load
    int PSpeed;        // percent of run speed (AUTCharacter::MaxSpeedPctModifier), 100 = normal
    int SpawnProt;     // -1 = Default, 0 = Off, N s (AUTGameState::SpawnProtectionTime)
    int WStay;         // -1 = Default, 0 = Off, 1 = On (AUTGameState::bWeaponStay)
    int Overtime;      // -1 = Default, 0 = Off, 1 = On (AUTGameMode::bAllowOvertime)
};
bool Same(const FOpts& A, const FOpts& B)
{
    return !_wcsicmp(A.Map, B.Map) && A.Mode == B.Mode && A.Time == B.Time && A.Goal == B.Goal && A.Bots == B.Bots &&
           A.Skill == B.Skill && A.ForceRespawn == B.ForceRespawn && A.RespawnWait == B.RespawnWait &&
           A.StartArmor == B.StartArmor && A.Balance == B.Balance && A.TeamDmg == B.TeamDmg && A.Instagib == B.Instagib &&
           A.Arena == B.Arena && A.Speed == B.Speed && A.BigHead == B.BigHead && A.Mercy == B.Mercy &&
           A.SpawnWeap == B.SpawnWeap && A.InfAmmo == B.InfAmmo && A.SelfDmg == B.SelfDmg && A.FallDmg == B.FallDmg &&
           A.God == B.God && A.Health == B.Health && A.Grav == B.Grav && A.Powerups == B.Powerups && A.PSpeed == B.PSpeed &&
           A.SpawnProt == B.SpawnProt && A.WStay == B.WStay && A.Overtime == B.Overtime;
}
void ExtrasDefaults(FOpts& O)
{
    O.SpawnWeap = 0; O.InfAmmo = 0; O.SelfDmg = 1; O.FallDmg = 1; O.God = 0; O.Health = 0; O.Grav = 0; O.Powerups = 1;
    O.PSpeed = 100; O.SpawnProt = -1; O.WStay = -1; O.Overtime = -1;
}
void CopyExtras(FOpts& To, const FOpts& From)
{
    To.SpawnWeap = From.SpawnWeap; To.InfAmmo = From.InfAmmo; To.SelfDmg = From.SelfDmg; To.FallDmg = From.FallDmg;
    To.God = From.God; To.Health = From.Health; To.Grav = From.Grav; To.Powerups = From.Powerups; To.PSpeed = From.PSpeed;
    To.SpawnProt = From.SpawnProt; To.WStay = From.WStay; To.Overtime = From.Overtime;
}
void BaseDefaults(FOpts& O)
{
    memset(&O, 0, sizeof(O));
    wcscpy_s(O.Map, L"DM-Chill");
    O.Time = 10; O.Goal = 25; O.Bots = -1; O.Skill = 3; O.RespawnWait = 2; O.Balance = 1; O.Speed = 100;
    O.Mercy = -1;   // 0.0.0.11: Default (was 0 = Off, which forced ?MercyScore=0 over UT's own rule when nothing was read)
    ExtrasDefaults(O);
}

FOpts gLive;          // what the running match uses (read at page entry, updated by "now" rows)
FOpts gEntry;         // gLive when the page was entered
FOpts gPend;          // what the page shows / will apply
bool  gLiveOk = false;
bool  gEditing = false;
wchar_t gSetName[24];   // active saved set ("" = none)
wchar_t gTravelUrl[700];
bool  gTravelNow = false;
bool  gPostTravel = false;   // write the non-URL fields (team damage) on the next match world
int   gPostTeamDmg = 0;
void* gGI = nullptr;
void* gWorld = nullptr;
void* gPostWorld = nullptr;
wchar_t gDir[MAX_PATH * 2];   // ...\Saved\UT4-splitscreen
FOpts gForce;                 // extras in force (applied to every match world once gForceOn; set by our travel / now rows)
bool  gForceOn = false;       // a fresh process plays vanilla until the page, a quick match or -utsplit_map=last applies
bool  gForceKeepMenu = false; // 0.0.0.11: -utsplit_map=last set gForceOn before the first menu world: keep it through that one
void* gMenuSeenWorld = nullptr;
int   gArenaPick = -1;        // Weapons Random: the weapon index picked for the current/next travel
int   gQuickArmed = 0;        // -utsplit_quick=1: quick match from the main menu once
int   gQuickTicks = 0;
bool  gQuickMenu = false;     // quick match started from the menu / console without a match (prefers small maps)
bool  gMixedOn = false;       // 0.0.0.20: Bot skill "Mixed" in force (our travel / now edit / -utsplit_map=last); off in the main menu

// Reflected offsets (resolved once from the UT base classes; FindPropertyByName walks the super chain)
struct FOffs
{
    bool Tried, Ok;
    int TimeLimit, GoalScore, BotFill, NumPlayers, Difficulty, ForceRespawn, RespawnWait, StartArmor, ForceNoBots, BaseMutator;
    int Balance, TeamDmg;          // AUTTeamGameMode
    int NextMutator, ArenaPath, GameSpeed;
    int GSTimeLimit, GSElapsed;
    // 0.0.0.10
    int Mercy, AmmoLimited, DefInv, SpawnProt, PlayerArray, Owner, PawnCtrl, Health, HealthMax, HurtsHealth, SpeedPct, InvType;
    int BoolBase;                  // UBoolProperty FieldSize/ByteOffset/ByteMask/FieldMask offset (0x78 expected; checked)
    int OvertimeOff, WStayOff;     // byte offsets of the bitfield bools
    uint8_t OvertimeMask, WStayMask;
    int BotSkill, PSName, GSRespawnWait;   // 0.0.0.20: AUTBot::Skill, APlayerState::PlayerName, AUTGameState::RespawnWaitTime
} O_;

// UBoolProperty header-free: Offset_Internal at +0x4C (checked against GetOffset_ForInternal), then the four uint8 after
// UProperty (sizeof 0x78 in 4.15: ... Offset_Internal, BlueprintReplicationCondition, 4 link pointers). Verified at
// runtime on a native bool (mask 0xFF) and the bitfields; a failed check leaves the row greyed. DESIGN §1.5.
bool BoolProp(void* Cls, const wchar_t* Name, int& OutOff, uint8_t& OutMask)
{
    OutOff = -1; OutMask = 0;
    uint64_t N = NameOf(Name);
    const uint8_t* P = (N && Cls) ? (const uint8_t*)pFindProp(Cls, N) : nullptr;
    if (!P) return false;
    int Off = pPropOffset(P);
    int ES = 0; memcpy(&ES, P + 0x34, 4);
    // where Offset_Internal really is (the 4.15 header says +0x4C; the shipping build differs): first int == Off
    int OffPos = -1;
    for (int i = 0x38; i < 0x80 && OffPos < 0; i += 4) { int V; memcpy(&V, P + i, 4); if (V == Off) OffPos = i; }
    static bool Dumped = false;
    if (!Dumped)
    {
        Dumped = true;
        wchar_t Hex[600] = L"";
        for (int i = 0x30; i < 0xA0; ++i) { wchar_t B[4]; _snwprintf_s(B, _countof(B), _TRUNCATE, L"%02x%s", P[i], (i & 7) == 7 ? L" " : L""); wcsncat_s(Hex, B, _TRUNCATE); }
        UTSplit_Log(L"matchopts: UBoolProperty %s (offset 0x%x, ElementSize %d) bytes +0x30..+0x9f: %s", Name, Off, ES, Hex);
    }
    if (OffPos < 0 || Off <= 0) { UTSplit_Log(L"matchopts: bool %s: Offset_Internal not found (offset %d)", Name, Off); return false; }
    int Bases[8], NB = 0;
    for (int b = ((OffPos + 4 + 7) & ~7); b <= OffPos + 0x40 && NB < 8; b += 8) Bases[NB++] = b;
    for (int bi = 0; bi < NB; ++bi)
    {
        int Base = Bases[bi];
        uint8_t FS = P[Base], BO = P[Base + 1], BM = P[Base + 2], FM = P[Base + 3];
        // native bool: FieldSize 1, ByteMask 1, FieldMask 0xFF; bitfield: ByteMask == FieldMask = one bit (run1 dump)
        bool Ok = FS >= 1 && FS <= 8 && FS == ES && BO < FS && FM && (FM == 0xFF ? (FS == 1 && BM == 1) : (BM == FM && !(FM & (FM - 1))));
        if (!Ok) continue;
        if (O_.BoolBase && O_.BoolBase != Base) continue;
        O_.BoolBase = Base;
        OutOff = Off + BO; OutMask = FM;
        UTSplit_Log(L"matchopts: bool %s: offset 0x%x + byte %d mask 0x%02x (size %d, UBoolProperty fields at +0x%x)", Name, Off, BO, FM, FS, Base);
        return true;
    }
    UTSplit_Log(L"matchopts: bool %s: UBoolProperty layout not recognised", Name);
    return false;
}
bool GetBit(const void* Obj, int Off, uint8_t Mask) { return Obj && Off > 0 && (((const uint8_t*)Obj)[Off] & Mask) != 0; }
void SetBit(void* Obj, int Off, uint8_t Mask, bool V) { if (!Obj || Off <= 0 || !Mask) return; uint8_t& B = ((uint8_t*)Obj)[Off]; B = V ? (uint8_t)(B | Mask) : (uint8_t)(B & ~Mask); }

void ResolveOffsets()
{
    if (O_.Tried) return;
    O_.Tried = true;
    {
        void* GM0 = pClsUTGM(); void* GS0 = pClsUTGS(); void* CH = pClsChar ? pClsChar() : nullptr;
        int NB = -1; uint8_t NM = 0;
        BoolProp(GM0, L"bAmmoIsLimited", NB, NM);   // native bool: calibrates the layout (mask 0xFF)
        O_.AmmoLimited = (NM == 0xFF) ? NB : -1;
        BoolProp(GM0, L"bAllowOvertime", O_.OvertimeOff, O_.OvertimeMask);
        BoolProp(GS0, L"bWeaponStay", O_.WStayOff, O_.WStayMask);
        O_.Mercy = Off(pClsTeamGM(), L"MercyScore");
        O_.DefInv = Off(GM0, L"DefaultInventory");
        O_.SpawnProt = Off(GS0, L"SpawnProtectionTime");
        O_.PlayerArray = Off(GS0, L"PlayerArray");
        O_.Owner = Off(CH, L"Owner");
        O_.PawnCtrl = Off(CH, L"Controller");
        O_.Health = Off(CH, L"Health"); O_.HealthMax = Off(CH, L"HealthMax");
        int HO = -1; uint8_t HM = 0;
        BoolProp(CH, L"bDamageHurtsHealth", HO, HM);
        O_.HurtsHealth = (HM == 0xFF) ? HO : -1;
        O_.SpeedPct = Off(CH, L"MaxSpeedPctModifier");
        O_.InvType = Off(pClsPickupInv ? pClsPickupInv() : nullptr, L"InventoryType");
        O_.BotSkill = Off(pClsBot ? pClsBot() : nullptr, L"Skill");
        O_.PSName = Off(pClsUTPS ? pClsUTPS() : nullptr, L"PlayerName");
        O_.GSRespawnWait = Off(GS0, L"RespawnWaitTime");
        UTSplit_Log(L"matchopts: reflected (0.0.0.20) AUTBot Skill 0x%x (InitializeSkill %p), APlayerState PlayerName 0x%x, "
                    L"AUTGameState RespawnWaitTime 0x%x (SetRespawnWaitTime %p)", O_.BotSkill, pInitSkill, O_.PSName, O_.GSRespawnWait, pGSSetRespawnWait);
        UTSplit_Log(L"matchopts: reflected (0.0.0.10) MercyScore 0x%x bAmmoIsLimited 0x%x DefaultInventory 0x%x bAllowOvertime 0x%x/%02x; "
                    L"AUTGameState SpawnProtectionTime 0x%x bWeaponStay 0x%x/%02x PlayerArray 0x%x; AUTCharacter Owner 0x%x Controller 0x%x "
                    L"Health 0x%x HealthMax 0x%x bDamageHurtsHealth 0x%x MaxSpeedPctModifier 0x%x; AUTPickupInventory InventoryType 0x%x",
                    O_.Mercy, O_.AmmoLimited, O_.DefInv, O_.OvertimeOff, O_.OvertimeMask, O_.SpawnProt, O_.WStayOff, O_.WStayMask,
                    O_.PlayerArray, O_.Owner, O_.PawnCtrl, O_.Health, O_.HealthMax, O_.HurtsHealth, O_.SpeedPct, O_.InvType);
    }
    void* GM = pClsUTGM(); void* TG = pClsTeamGM(); void* MU = pClsMutator(); void* GS = pClsUTGS();
    O_.TimeLimit = Off(GM, L"TimeLimit"); O_.GoalScore = Off(GM, L"GoalScore"); O_.BotFill = Off(GM, L"BotFillCount");
    O_.NumPlayers = Off(GM, L"NumPlayers"); O_.Difficulty = Off(GM, L"GameDifficulty"); O_.ForceRespawn = Off(GM, L"bForceRespawn");
    O_.RespawnWait = Off(GM, L"RespawnWaitTime"); O_.StartArmor = Off(GM, L"bPlayersStartWithArmor");
    O_.ForceNoBots = Off(GM, L"bForceNoBots"); O_.BaseMutator = Off(GM, L"BaseMutator");
    O_.Balance = Off(TG, L"bBalanceTeams"); O_.TeamDmg = Off(TG, L"TeamDamagePct");
    O_.NextMutator = Off(MU, L"NextMutator"); O_.ArenaPath = Off(pClsArena(), L"ArenaWeaponPath"); O_.GameSpeed = Off(pClsSpeed(), L"GameSpeed");
    O_.GSTimeLimit = Off(GS, L"TimeLimit"); O_.GSElapsed = Off(GS, L"ElapsedTime");
    UTSplit_Log(L"matchopts: reflected AUTGameMode TimeLimit 0x%x GoalScore 0x%x BotFillCount 0x%x NumPlayers 0x%x GameDifficulty 0x%x "
                L"bForceRespawn 0x%x RespawnWaitTime 0x%x bPlayersStartWithArmor 0x%x bForceNoBots 0x%x BaseMutator 0x%x; "
                L"AUTTeamGameMode bBalanceTeams 0x%x TeamDamagePct 0x%x; AUTMutator NextMutator 0x%x; WeaponArena ArenaWeaponPath 0x%x; "
                L"GameSpeed 0x%x; AUTGameState TimeLimit 0x%x ElapsedTime 0x%x RemainingTime(PPO) 0x%x",
                O_.TimeLimit, O_.GoalScore, O_.BotFill, O_.NumPlayers, O_.Difficulty, O_.ForceRespawn, O_.RespawnWait, O_.StartArmor,
                O_.ForceNoBots, O_.BaseMutator, O_.Balance, O_.TeamDmg, O_.NextMutator, O_.ArenaPath, O_.GameSpeed, O_.GSTimeLimit,
                O_.GSElapsed, gOffRemaining);
    O_.Ok = O_.TimeLimit > 0 && O_.GoalScore > 0 && O_.BotFill > 0 && O_.Difficulty > 0 && O_.ForceRespawn > 0 && O_.RespawnWait > 0;
}

int ModeOfClass(void* Cls)
{
    if (!Cls) return -1;
    for (int i = 0; i < NUM_MODES; ++i) if (kModes[i].Cls && kModes[i].Cls() == Cls) return i;
    for (int k : kModeCheckOrder) if (kModes[k].Cls && pIsChildOf(Cls, kModes[k].Cls())) return k;
    return -1;
}
int ModeByClassName(const wchar_t* N) { for (int i = 0; i < NUM_MODES; ++i) if (!_wcsicmp(kModes[i].Class, N)) return i; return -1; }
int WeaponByKey(const wchar_t* K) { for (int i = 0; i < NUM_WEAPONS; ++i) if (!_wcsicmp(kWeapons[i].Key, K)) return i; return -1; }

int NumLocalPlayers()
{
    int N = 0;
    for (int Id = 0; gGI && pFindLP && Id < 8; ++Id) if (pFindLP(gGI, Id)) ++N;
    return N ? N : 1;
}

// Only a UT match game mode (the main menu runs AUTMenuGameMode : AUTBaseGameMode, which has none of these fields).
void* LiveGM()
{
    void* GM = (gReady && gWorld) ? pGetAuthGM(gWorld) : nullptr;
    return (GM && pIsChildOf(ClassOf(GM), pClsUTGM())) ? GM : nullptr;
}

// Defaults of a mode = its class default object (UT's constructor + config values; TimeLimit in minutes there).
void ModeDefaults(int Mode, FOpts& O)
{
    void* Cls = (Mode >= 0 && kModes[Mode].Cls) ? kModes[Mode].Cls() : nullptr;
    void* CDO = (Cls && pGetCDO) ? pGetCDO(Cls, true) : nullptr;
    if (!CDO || !O_.Ok) return;
    int I = 0; float F = 0; uint8_t B = 0;
    if (Get(CDO, O_.TimeLimit, I)) O.Time = I < 0 ? 0 : I;
    if (Get(CDO, O_.GoalScore, I)) O.Goal = I < 0 ? 0 : I;
    if (Get(CDO, O_.Difficulty, F)) O.Skill = (int)F < 0 ? 0 : ((int)F > 7 ? 7 : (int)F);
    if (Get(CDO, O_.ForceRespawn, B)) O.ForceRespawn = B ? 1 : 0;
    if (Get(CDO, O_.RespawnWait, F)) O.RespawnWait = (int)(F + 0.5f);
    if (Get(CDO, O_.StartArmor, B)) O.StartArmor = B ? 1 : 0;
    if (kModes[Mode].Team)
    {
        if (Get(CDO, O_.Balance, B)) O.Balance = B ? 1 : 0;
        if (Get(CDO, O_.TeamDmg, F)) O.TeamDmg = F >= 0.75f ? 100 : (F > 0.f ? 50 : 0);
        O.Mercy = -1;   // 0.0.0.11: Default = UT's own MercyScore (the row shows it via CdoMercy); not sent in the URL
    }
}

// 0.0.0.11: UT's own MercyScore for a team mode (its class default object), -1 when unknown. Shown as the row's "Default".
int CdoMercy(int Mode)
{
    if (Mode < 0 || !kModes[Mode].Team || !kModes[Mode].Cls || !pGetCDO || !O_.Ok || O_.Mercy <= 0) return -1;
    void* Cls = kModes[Mode].Cls();
    void* CDO = Cls ? pGetCDO(Cls, true) : nullptr;
    int I = -1;
    return (CDO && Get(CDO, O_.Mercy, I)) ? (I < 0 ? 0 : I) : -1;
}

bool ReadLive(FOpts& O)
{
    ResolveOffsets();
    void* GM = LiveGM();
    if (!GM || !O_.Ok) return false;
    BaseDefaults(O);
    FStr S = {};
    pGetMapName(gWorld, &S);
    if (S.Data && S.Num) wcsncpy_s(O.Map, S.Data, _TRUNCATE);
    if (S.Data) pFree(S.Data);
    int M = ModeOfClass(ClassOf(GM));
    O.Mode = M < 0 ? 0 : M;
    int I = 0; float F = 0; uint8_t B = 0;
    if (Get(GM, O_.TimeLimit, I)) { int Min = (I + 30) / 60; if (M >= 0 && kModes[M].CtfHalves) Min = (2 * I + 30) / 60; O.Time = Min; }
    if (Get(GM, O_.GoalScore, I)) O.Goal = I;
    int Fill = 0, Np = NumLocalPlayers();
    Get(GM, O_.BotFill, Fill);
    if (Get(GM, O_.NumPlayers, I) && I > 0) Np = I;
    uint8_t NoBots = 0; Get(GM, O_.ForceNoBots, NoBots);
    O.Bots = NoBots ? 0 : (Fill - Np > 0 ? Fill - Np : 0);
    if (O.Bots > 15) O.Bots = 15;
    if (Get(GM, O_.Difficulty, F)) O.Skill = (int)F < 0 ? 0 : ((int)F > 7 ? 7 : (int)F);
    if (gMixedOn) O.Skill = SKILL_MIXED;   // 0.0.0.20: GameDifficulty holds the average; the bots have their own levels
    if (Get(GM, O_.ForceRespawn, B)) O.ForceRespawn = B ? 1 : 0;
    if (Get(GM, O_.RespawnWait, F)) O.RespawnWait = (int)(F + 0.5f);
    if (Get(GM, O_.StartArmor, B)) O.StartArmor = B ? 1 : 0;
    if (pIsChildOf(ClassOf(GM), pClsTeamGM()))
    {
        if (Get(GM, O_.Balance, B)) O.Balance = B ? 1 : 0;
        if (Get(GM, O_.TeamDmg, F)) O.TeamDmg = F >= 0.75f ? 100 : (F > 0.f ? 50 : 0);
        if (Get(GM, O_.Mercy, I)) O.Mercy = I < 0 ? 0 : I;
    }
    if (gForceOn) CopyExtras(O, gForce);   // plugin-held rows: what we put in force (no URL option to read back)
    // mutators: the BaseMutator -> NextMutator chain
    void* Mu = nullptr;
    Get(GM, O_.BaseMutator, Mu);
    wchar_t Names[256] = L"";
    for (int n = 0; Mu && n < 16; ++n)
    {
        wchar_t CN[64]; ObjName(ClassOf(Mu), CN, _countof(CN));
        wcsncat_s(Names, CN, _TRUNCATE); wcsncat_s(Names, L" ", _TRUNCATE);
        if (wcsstr(CN, L"Instagib")) O.Instagib = 1;
        else if (wcsstr(CN, L"BigHead")) O.BigHead = 1;
        else if (IsA(Mu, pClsArena))
        {
            FStr* P = O_.ArenaPath > 0 ? (FStr*)((uint8_t*)Mu + O_.ArenaPath) : nullptr;
            O.Arena = 1;   // unknown weapon: first entry
            for (int w = 0; P && P->Data && w < NUM_WEAPONS; ++w) if (!_wcsicmp(P->Data, kWeapons[w].Path)) O.Arena = 1 + w;
        }
        else if (IsA(Mu, pClsSpeed))
        {
            if (Get(Mu, O_.GameSpeed, F)) O.Speed = (int)(F * 100.f + 0.5f);
        }
        void* Next = nullptr;
        if (!Get(Mu, O_.NextMutator, Next) || Next == Mu) break;
        Mu = Next;
    }
    if (gForceOn && gForce.Arena == ARENA_RANDOM && gArenaPick >= 0 && O.Arena == 1 + gArenaPick) O.Arena = ARENA_RANDOM;
    static wchar_t LastNames[256];
    if (wcscmp(LastNames, Names)) { wcscpy_s(LastNames, Names); UTSplit_Log(L"matchopts: live mutators: %s", Names[0] ? Names : L"(none)"); }
    return true;
}

// ---------------------------------------------------------------------------
// Asset scans (once per process; the arrays are leaked on purpose: one scan, no FAssetData destructor header-free)
// ---------------------------------------------------------------------------
struct FMap { wchar_t Name[64]; int Opt, OptTeam; };   // UUTLevelSummary OptimalPlayerCount / OptimalTeamPlayerCount (-1 = no tag)

// FAssetData::TagsAndValues = TSharedMapView<FName, FString> = TSharedRef<const TMap<FName, FString>>; the first pointer
// is the TMap. TMap = TSet { TSparseArray Elements { TArray Data (ptr, num, max), TBitArray AllocationFlags (inline
// uint32[4] +0x10, heap ptr +0x20, NumBits +0x28, MaxBits +0x2C), FirstFreeIndex, NumFreeIndices }, Hash... };
// element (TSetElement<TPair<FName, FString>>) = FName key +0, FString value +8, HashNextId +0x18, HashIndex +0x1C =
// 0x20 bytes. 4.15 SparseArray.h / BitArray.h / Set.h / ContainerAllocationPolicies.h (DESIGN §6.5).
bool AssetTag(const FAssetDataAbi& D, uint64_t Key, wchar_t* Out, size_t N)
{
    Out[0] = 0;
    const uint8_t* M = (const uint8_t*)D.TagsObj;
    if (!M || !Key) return false;
    const uint8_t* Data = *(const uint8_t* const*)M;
    int32_t Num = *(const int32_t*)(M + 0x08), Max = *(const int32_t*)(M + 0x0C);
    int32_t NumBits = *(const int32_t*)(M + 0x28);
    const uint32_t* Bits = *(const uint32_t* const*)(M + 0x20);
    if (!Bits) Bits = (const uint32_t*)(M + 0x10);
    if (!Data || Num <= 0 || Num > 4096 || Max < Num || NumBits < Num) return false;
    for (int i = 0; i < Num; ++i)
    {
        if (!(Bits[i >> 5] & (1u << (i & 31)))) continue;
        const uint8_t* E = Data + (size_t)i * 0x20;
        uint64_t K; memcpy(&K, E, 8);
        if (K != Key) continue;
        const FStr* V = (const FStr*)(E + 8);
        if (V->Data && V->Num > 0 && V->Num <= V->Max && V->Num < 4096) wcsncpy_s(Out, N, V->Data, _TRUNCATE);
        return true;
    }
    return false;
}

// Map size from the two counts (the map's physical size; the same in every mode). UUTLevelSummary's defaults are 6 / 10,
// and most of Austin's 129 maps carry exactly that pair (never set by the author: no information), so 6 / 10 = "Other"
// except Epic's own Duel playlist maps (DefaultGame.ini Playlist "Duel": DM-ASDF, DM-Solo, DM-Lea, DM-DeckTest).
// Rated maps: Small = FFA <= 4, or FFA <= 6 with team <= 8; Large = FFA >= 12, or FFA >= 10 with team >= 16; else
// Medium. No tag = Other. (DESIGN §6.5 has the logged table.)
enum { CAT_SMALL, CAT_MEDIUM, CAT_LARGE, CAT_OTHER, NUM_CATS };
const wchar_t* const kCatLabel[NUM_CATS] = { L"Small maps", L"Medium maps", L"Large maps", L"Other maps (no size set)" };
const wchar_t* const kEpicDuelMaps[] = { L"DM-ASDF", L"DM-Solo", L"DM-Lea", L"DM-DeckTest" };
int MapCat(const FMap& M, int Mode)
{
    (void)Mode;
    for (const wchar_t* D : kEpicDuelMaps) if (!_wcsicmp(M.Name, D)) return CAT_SMALL;
    if (M.Opt <= 0 || M.OptTeam < 0 || (M.Opt == 6 && M.OptTeam == 10)) return CAT_OTHER;
    if (M.Opt <= 4 || (M.Opt <= 6 && M.OptTeam <= 8)) return CAT_SMALL;
    if (M.Opt >= 12 || (M.Opt >= 10 && M.OptTeam >= 16)) return CAT_LARGE;
    return CAT_MEDIUM;
}
FMap gMaps[256];
int  gNumMaps = 0;
bool gScanned = false;
bool gHaveInstagib = true, gHaveBigHead = false;

bool ScanAssets(StaticClass_t Cls, GetAssets_t Fn, FArr& Out, const wchar_t* What)
{
    Out = {};
    if (!Cls || !Fn) return false;
    Fn(Cls(), &Out, false);
    bool Ok = Out.Data && Out.Num > 0 && Out.Num < 100000;
    if (Ok)
    {
        wchar_t P[160]; NameStr(&((FAssetDataAbi*)Out.Data)[0].PackageName, P, _countof(P));
        if (P[0] != L'/') { UTSplit_Log(L"matchopts: %s scan: first PackageName \"%s\" does not look right; FAssetData layout?", What, P); Ok = false; }
    }
    UTSplit_Log(L"matchopts: %s scan: %d assets%s", What, Out.Num, Ok ? L"" : L" (unused)");
    return Ok;
}

void Scan()
{
    if (gScanned || !gReady) return;
    gScanned = true;
    FArr A;
    if (ScanAssets(pClsWorld, pGetAllAssetData, A, L"map"))
    {
        FAssetDataAbi* D = (FAssetDataAbi*)A.Data;
        for (int i = 0; i < A.Num && gNumMaps < 256; ++i)
        {
            wchar_t Pkg[160], Nm[64];
            NameStr(&D[i].PackageName, Pkg, _countof(Pkg));
            NameStr(&D[i].AssetName, Nm, _countof(Nm));
            if (!_wcsnicmp(Pkg, L"/Engine/", 8) || !wcschr(Nm, L'-') || !_wcsnicmp(Nm, L"UT-Entry", 8)) continue;
            bool Dup = false;
            for (int k = 0; k < gNumMaps; ++k) if (!_wcsicmp(gMaps[k].Name, Nm)) Dup = true;
            if (Dup) continue;
            FMap& Mp = gMaps[gNumMaps++];
            wcscpy_s(Mp.Name, Nm);
            wchar_t V[32];
            Mp.Opt = AssetTag(D[i], NameOf(L"OptimalPlayerCount"), V, _countof(V)) && V[0] ? _wtoi(V) : -1;
            Mp.OptTeam = AssetTag(D[i], NameOf(L"OptimalTeamPlayerCount"), V, _countof(V)) && V[0] ? _wtoi(V) : -1;
        }
        qsort(gMaps, gNumMaps, sizeof(FMap), [](const void* a, const void* b) { return _wcsicmp(((const FMap*)a)->Name, ((const FMap*)b)->Name); });
        wchar_t All[2048] = L"";
        for (int k = 0; k < gNumMaps; ++k) { wcsncat_s(All, gMaps[k].Name, _TRUNCATE); wcsncat_s(All, L" ", _TRUNCATE); }
        UTSplit_Log(L"matchopts: %d maps: %s", gNumMaps, All);
        // the category table (Opt = OptimalPlayerCount, Team = OptimalTeamPlayerCount; S/M/L/O for FFA and team modes)
        int Cnt[2][NUM_CATS] = {};
        wchar_t Line[1200] = L"";
        for (int k = 0; k < gNumMaps; ++k)
        {
            int Cf = MapCat(gMaps[k], 0), Ct = MapCat(gMaps[k], 1);
            ++Cnt[0][Cf]; ++Cnt[1][Ct];
            wchar_t E[128]; _snwprintf_s(E, _countof(E), _TRUNCATE, L"%s(%d/%d %c) ", gMaps[k].Name, gMaps[k].Opt, gMaps[k].OptTeam, L"SMLO"[Cf]);
            (void)Ct;
            wcsncat_s(Line, E, _TRUNCATE);
            if ((k % 8) == 7 || k == gNumMaps - 1) { UTSplit_Log(L"matchopts: map sizes: %s", Line); Line[0] = 0; }
        }
        UTSplit_Log(L"matchopts: map categories: small %d medium %d large %d other %d", Cnt[0][0], Cnt[0][1], Cnt[0][2], Cnt[0][3]);
        (void)Cnt[1][0];
    }
    if (ScanAssets(pClsMutator, pGetAllBlueprintAssetData, A, L"mutator"))
    {
        FAssetDataAbi* D = (FAssetDataAbi*)A.Data;
        gHaveInstagib = false;
        wchar_t All[1024] = L"";
        for (int i = 0; i < A.Num; ++i)
        {
            wchar_t Nm[64]; NameStr(&D[i].AssetName, Nm, _countof(Nm));
            wcsncat_s(All, Nm, _TRUNCATE); wcsncat_s(All, L" ", _TRUNCATE);
            if (!_wcsicmp(Nm, L"Mutator_Instagib") || !_wcsicmp(Nm, L"Instagib")) gHaveInstagib = true;
            if (!_wcsicmp(Nm, L"Mutator_BigHead") || !_wcsicmp(Nm, L"BigHead")) gHaveBigHead = true;
        }
        UTSplit_Log(L"matchopts: blueprint mutators: %s(+ native UTMutator_WeaponArena, UTMutator_GameSpeed); instagib %d bighead %d",
                    All, gHaveInstagib ? 1 : 0, gHaveBigHead ? 1 : 0);
    }
    if (ScanAssets(pClsWeapon, pGetAllBlueprintAssetData, A, L"weapon"))
    {
        FAssetDataAbi* D = (FAssetDataAbi*)A.Data;
        for (int w = 0; w < NUM_WEAPONS; ++w) kWeapons[w].Have = false;
        for (int i = 0; i < A.Num; ++i)
        {
            wchar_t Op[200]; NameStr(&D[i].ObjectPath, Op, _countof(Op));
            for (int w = 0; w < NUM_WEAPONS; ++w)
            {
                size_t L = wcslen(kWeapons[w].Path) - 2;   // class path = object path + "_C"
                if (wcslen(Op) == L && !_wcsnicmp(Op, kWeapons[w].Path, L)) kWeapons[w].Have = true;
            }
        }
        wchar_t Miss[512] = L"";
        for (int w = 0; w < NUM_WEAPONS; ++w) if (!kWeapons[w].Have) { wcsncat_s(Miss, kWeapons[w].Key, _TRUNCATE); wcsncat_s(Miss, L" ", _TRUNCATE); }
        UTSplit_Log(L"matchopts: arena weapons not found: %s", Miss[0] ? Miss : L"(none)");
    }
}

bool MapFits(const wchar_t* Map, int Mode)
{
    wchar_t P[16]; _snwprintf_s(P, _countof(P), _TRUNCATE, L"%s-", kModes[Mode].Prefix);
    return !_wcsnicmp(Map, P, wcslen(P));
}
// Maps for a mode, grouped Small / Medium / Large / Other (alphabetical inside); the current map is always in (even when
// the scan missed it: then under Other). Cats (optional) gets each entry's category.
int ModeMaps(int Mode, const wchar_t** Out, int Max, int* Cats = nullptr)
{
    int N = 0;
    bool HaveLive = false;
    for (int c = 0; c < NUM_CATS; ++c)
        for (int i = 0; i < gNumMaps && N < Max; ++i)
            if (MapFits(gMaps[i].Name, Mode) && MapCat(gMaps[i], Mode) == c)
            {
                if (Cats) Cats[N] = c;
                Out[N++] = gMaps[i].Name;
                if (!_wcsicmp(gMaps[i].Name, gLive.Map)) HaveLive = true;
            }
    if (!HaveLive && gLiveOk && MapFits(gLive.Map, Mode) && N < Max) { if (Cats) Cats[N] = CAT_OTHER; Out[N++] = gLive.Map; }
    return N;
}

// Quick match: a random map of the mode; Small maps first choice when PreferSmall and there are any; never the current map
// when there is another choice.
bool PickRandomMap(int Mode, bool PreferSmall, const wchar_t* Current, wchar_t* Out, size_t OutN, int* OutCat)
{
    const wchar_t* Maps[256]; int Cats[256];
    int N = ModeMaps(Mode, Maps, 256, Cats);
    const wchar_t* Pool[256]; int PC[256]; int P = 0;
    for (int Pass = PreferSmall ? 0 : 1; Pass < 2 && P == 0; ++Pass)
        for (int i = 0; i < N; ++i)
            if ((Pass == 1 || Cats[i] == CAT_SMALL)) { PC[P] = Cats[i]; Pool[P++] = Maps[i]; }
    if (P > 1 && Current)
    {
        int W = 0;
        for (int i = 0; i < P; ++i) if (_wcsicmp(Pool[i], Current)) { PC[W] = PC[i]; Pool[W++] = Pool[i]; }
        if (W) P = W;
    }
    if (!P) return false;
    static bool Seeded = false;
    if (!Seeded) { srand((unsigned)GetTickCount() ^ (unsigned)GetCurrentProcessId()); Seeded = true; }
    int K = rand() % P;
    wcsncpy_s(Out, OutN, Pool[K], _TRUNCATE);
    if (OutCat) *OutCat = PC[K];
    UTSplit_Log(L"matchopts: quick match: %s picked from %d %s maps of %s (prefer small %d)", Pool[K], P,
                (PreferSmall && PC[K] == CAT_SMALL) ? L"small" : L"(any size)", kModes[Mode].Label, PreferSmall ? 1 : 0);
    return true;
}

// ---------------------------------------------------------------------------
// Files (keyword "value" lines; unknown lines skipped)
// ---------------------------------------------------------------------------
bool EnsureDir()
{
    if (gDir[0]) return true;
    PWSTR Docs = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &Docs))) return false;
    _snwprintf_s(gDir, _countof(gDir), _TRUNCATE, L"%s\\UnrealTournament\\Saved\\UT4-splitscreen", Docs);
    CoTaskMemFree(Docs);
    CreateDirectoryW(gDir, nullptr);
    wchar_t Sets[MAX_PATH * 2]; _snwprintf_s(Sets, _countof(Sets), _TRUNCATE, L"%s\\matchsets", gDir);
    CreateDirectoryW(Sets, nullptr);
    return true;
}

bool SaveOpts(const wchar_t* Path, const FOpts& O, const wchar_t* Name)
{
    FILE* F = _wfsopen(Path, L"w, ccs=UTF-8", _SH_DENYWR);
    if (!F) { UTSplit_Log(L"matchopts: cannot write %s", Path); return false; }
    fwprintf(F, L"// UT4-splitscreen match options (keyword \"value\"); see docs/DESIGN.md section 6\n");
    if (Name && Name[0]) fwprintf(F, L"name \"%s\"\n", Name);
    wchar_t SkillKey[16];
    if (O.Skill == SKILL_MIXED) wcscpy_s(SkillKey, L"mixed"); else _snwprintf_s(SkillKey, _countof(SkillKey), _TRUNCATE, L"%d", O.Skill);
    fwprintf(F, L"map \"%s\"\ngame \"%s\"\ntimelimit \"%d\"\ngoalscore \"%d\"\nbots \"%d\"\nskill \"%s\"\nforcerespawn \"%d\"\n"
                L"respawnwait \"%d\"\nstartarmor \"%d\"\nbalanceteams \"%d\"\nteamdamage \"%d\"\ninstagib \"%d\"\narena \"%s\"\n"
                L"gamespeed \"%d\"\nbighead \"%d\"\n",
             O.Map, kModes[O.Mode].Class, O.Time, O.Goal, O.Bots, SkillKey, O.ForceRespawn, O.RespawnWait, O.StartArmor, O.Balance,
             O.TeamDmg, O.Instagib, O.Arena == ARENA_RANDOM ? L"random" : (O.Arena > 0 ? kWeapons[O.Arena - 1].Key : L""), O.Speed, O.BigHead);
    fwprintf(F, L"mercy \"%d\"\nspawnweapons \"%d\"\ninfiniteammo \"%d\"\nselfdamage \"%d\"\nfalldamage \"%d\"\ngodmode \"%d\"\n"
                L"health \"%d\"\ngravity \"%d\"\npowerups \"%d\"\nplayerspeed \"%d\"\nspawnprotection \"%d\"\nweaponstay \"%d\"\n"
                L"overtime \"%d\"\n",
             O.Mercy, O.SpawnWeap, O.InfAmmo, O.SelfDmg, O.FallDmg, O.God, O.Health, O.Grav, O.Powerups, O.PSpeed, O.SpawnProt,
             O.WStay, O.Overtime);
    fclose(F);
    return true;
}

bool ParseKV(FOpts& O, const wchar_t* K, const wchar_t* V);
bool LoadOpts(const wchar_t* Path, FOpts& O, wchar_t* Name, size_t NameN)
{
    FILE* F = _wfsopen(Path, L"r, ccs=UTF-8", _SH_DENYNO);
    if (!F) return false;
    BaseDefaults(O);
    if (Name) Name[0] = 0;
    wchar_t Line[512];
    while (fgetws(Line, _countof(Line), F))
    {
        wchar_t K[32], V[256] = L"";
        const wchar_t* P = Line;
        while (iswspace(*P)) ++P;
        if (*P == L'/' || !*P) continue;
        int n = 0;
        while (*P && !iswspace(*P) && n < 31) K[n++] = *P++;
        K[n] = 0;
        const wchar_t* Q = wcschr(P, L'"');
        if (!Q) continue;
        const wchar_t* E = wcschr(Q + 1, L'"');
        if (!E) continue;
        wcsncpy_s(V, Q + 1, (size_t)(E - Q - 1) < 255 ? (size_t)(E - Q - 1) : 255);
        if (!_wcsicmp(K, L"name") && Name) wcsncpy_s(Name, NameN, V, _TRUNCATE);
        else ParseKV(O, K, V);
    }
    fclose(F);
    return true;
}

bool ParseKV(FOpts& O, const wchar_t* K, const wchar_t* V)
{
    int I = _wtoi(V);
    auto Clamp = [](int X, int Lo, int Hi) { return X < Lo ? Lo : (X > Hi ? Hi : X); };
    {
        if (false) {}
        else if (!_wcsicmp(K, L"map")) wcsncpy_s(O.Map, V, _TRUNCATE);
        else if (!_wcsicmp(K, L"game")) { int M = ModeByClassName(V); if (M >= 0) O.Mode = M; }
        else if (!_wcsicmp(K, L"timelimit")) O.Time = I < 0 ? 0 : I;
        else if (!_wcsicmp(K, L"goalscore")) O.Goal = I < 0 ? 0 : I;
        else if (!_wcsicmp(K, L"bots")) O.Bots = I < -1 ? -1 : (I > 15 ? 15 : I);
        else if (!_wcsicmp(K, L"skill")) O.Skill = (!_wcsicmp(V, L"mixed") || I == -1) ? SKILL_MIXED : (I < 0 ? 0 : (I > 7 ? 7 : I));
        else if (!_wcsicmp(K, L"forcerespawn")) O.ForceRespawn = I ? 1 : 0;
        else if (!_wcsicmp(K, L"respawnwait")) O.RespawnWait = I < 0 ? 0 : (I > 10 ? 10 : I);
        else if (!_wcsicmp(K, L"startarmor")) O.StartArmor = I ? 1 : 0;
        else if (!_wcsicmp(K, L"balanceteams")) O.Balance = I ? 1 : 0;
        else if (!_wcsicmp(K, L"teamdamage")) O.TeamDmg = I >= 75 ? 100 : (I > 0 ? 50 : 0);
        else if (!_wcsicmp(K, L"instagib")) O.Instagib = I ? 1 : 0;
        else if (!_wcsicmp(K, L"arena")) { int W = WeaponByKey(V); O.Arena = !_wcsicmp(V, L"random") ? ARENA_RANDOM : (W >= 0 ? W + 1 : 0); }
        else if (!_wcsicmp(K, L"gamespeed")) O.Speed = I < 50 ? 50 : (I > 200 ? 200 : I);
        else if (!_wcsicmp(K, L"bighead")) O.BigHead = I ? 1 : 0;
        else if (!_wcsicmp(K, L"mercy")) O.Mercy = Clamp(I, -1, 100);
        else if (!_wcsicmp(K, L"spawnweapons")) O.SpawnWeap = I ? 1 : 0;
        else if (!_wcsicmp(K, L"infiniteammo")) O.InfAmmo = I ? 1 : 0;
        else if (!_wcsicmp(K, L"selfdamage")) O.SelfDmg = I ? 1 : 0;
        else if (!_wcsicmp(K, L"falldamage")) O.FallDmg = I ? 1 : 0;
        else if (!_wcsicmp(K, L"godmode")) O.God = Clamp(I, 0, 5);
        else if (!_wcsicmp(K, L"health")) O.Health = I <= 0 ? 0 : Clamp(I, 1, 199);
        else if (!_wcsicmp(K, L"gravity")) O.Grav = Clamp(I, 0, 3);
        else if (!_wcsicmp(K, L"powerups")) O.Powerups = I ? 1 : 0;
        else if (!_wcsicmp(K, L"playerspeed")) O.PSpeed = Clamp(I, 50, 200);
        else if (!_wcsicmp(K, L"spawnprotection")) O.SpawnProt = Clamp(I, -1, 10);
        else if (!_wcsicmp(K, L"weaponstay")) O.WStay = Clamp(I, -1, 1);
        else if (!_wcsicmp(K, L"overtime")) O.Overtime = Clamp(I, -1, 1);
        else return false;
    }
    return true;
}

void LastPath(wchar_t* Out, size_t N) { _snwprintf_s(Out, N, _TRUNCATE, L"%s\\matchopts.txt", gDir); }
void SetPath(const wchar_t* Key, wchar_t* Out, size_t N) { _snwprintf_s(Out, N, _TRUNCATE, L"%s\\matchsets\\%s.txt", gDir, Key); }

struct FSet { wchar_t Key[24]; wchar_t Name[24]; };
FSet gSets[48];
int  gNumSets = 0;
wchar_t gDelKey[24];

void RefreshSets()
{
    gNumSets = 0;
    if (!EnsureDir()) return;
    wchar_t Pat[MAX_PATH * 2]; _snwprintf_s(Pat, _countof(Pat), _TRUNCATE, L"%s\\matchsets\\*.txt", gDir);
    WIN32_FIND_DATAW D;
    HANDLE H = FindFirstFileW(Pat, &D);
    if (H == INVALID_HANDLE_VALUE) return;
    do
    {
        if (D.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || gNumSets >= 48) continue;
        FSet& S = gSets[gNumSets];
        wchar_t* Dot = wcsrchr(D.cFileName, L'.');
        if (Dot) *Dot = 0;
        if (wcslen(D.cFileName) > 20) continue;
        wcscpy_s(S.Key, D.cFileName);
        wchar_t P[MAX_PATH * 2]; SetPath(S.Key, P, _countof(P));
        FOpts Tmp; wchar_t Nm[64] = L"";
        LoadOpts(P, Tmp, Nm, _countof(Nm));
        wcsncpy_s(S.Name, Nm[0] ? Nm : S.Key, _TRUNCATE);
        ++gNumSets;
    } while (FindNextFileW(H, &D));
    FindClose(H);
    qsort(gSets, gNumSets, sizeof(FSet), [](const void* a, const void* b) { return _wcsicmp(((const FSet*)a)->Name, ((const FSet*)b)->Name); });
}

// Name -> clean name + file key (letters, digits, space, - _; at most 20). False = nothing usable.
bool CleanName(const wchar_t* In, wchar_t* Name, wchar_t* Key)
{
    int n = 0;
    while (*In == L' ') ++In;
    for (; *In && n < 20; ++In)
        if (iswalnum(*In) || *In == L' ' || *In == L'-' || *In == L'_') Name[n++] = *In;
    while (n > 0 && Name[n - 1] == L' ') --n;
    Name[n] = 0;
    for (int i = 0; i <= n; ++i) Key[i] = Name[i] == L' ' ? L'_' : (wchar_t)towlower(Name[i]);
    return n > 0 && _wcsicmp(Key, L"matchopts");
}

// ---------------------------------------------------------------------------
// URL / apply
// ---------------------------------------------------------------------------
void BuildUrl(const FOpts& O, int Humans, wchar_t* Out, size_t N)
{
    const FMode& M = kModes[O.Mode];
    wchar_t Bots[48];
    if (O.Bots < 0) Bots[0] = 0;                                         // auto: UT fills a standalone match itself
    else if (O.Bots == 0) wcscpy_s(Bots, L"?ForceNoBots=1");
    else _snwprintf_s(Bots, _countof(Bots), _TRUNCATE, L"?BotFill=%d", Humans + O.Bots);   // BotFill counts the humans
    wchar_t Team[48] = L"";
    if (M.Team && O.Mercy >= 0) _snwprintf_s(Team, _countof(Team), _TRUNCATE, L"?BalanceTeams=%d?MercyScore=%d", O.Balance, O.Mercy);
    else if (M.Team) _snwprintf_s(Team, _countof(Team), _TRUNCATE, L"?BalanceTeams=%d", O.Balance);   // Mercy Default: UT's own
    wchar_t Mut[128] = L"", Extra[200] = L"";
    auto AddMut = [&](const wchar_t* Name) { wcsncat_s(Mut, Mut[0] ? L"," : L"?Mutator=", _TRUNCATE); wcsncat_s(Mut, Name, _TRUNCATE); };
    if (O.Instagib) AddMut(L"Instagib");
    else if (O.Arena > 0)
    {
        int W = O.Arena == ARENA_RANDOM ? gArenaPick : O.Arena - 1;
        if (W < 0 || W >= NUM_WEAPONS) W = 2;   // Random before a pick (display only): rocket launcher
        AddMut(L"WeaponArena");
        _snwprintf_s(Extra, _countof(Extra), _TRUNCATE, L"?ArenaWeaponPath=%s", kWeapons[W].Path);
    }
    if (O.Speed != 100)
    {
        AddMut(L"GameSpeed");
        wchar_t S[32]; _snwprintf_s(S, _countof(S), _TRUNCATE, L"?GameSpeed=%.2f", O.Speed / 100.f);
        wcsncat_s(Extra, S, _TRUNCATE);
    }
    if (O.BigHead) AddMut(L"BigHead");
    _snwprintf_s(Out, N, _TRUNCATE, L"%s?Game=/Script/UnrealTournament.%s?TimeLimit=%d?GoalScore=%d%s?Difficulty=%d?ForceRespawn=%d"
                                     L"?RespawnWait=%d?StartArmor=%d%s%s%s",
                 O.Map, M.Class, O.Time, O.Goal, Bots, O.Skill == SKILL_MIXED ? SKILL_MIXED_URL : O.Skill, O.ForceRespawn, O.RespawnWait, O.StartArmor, Team, Mut, Extra);
}

bool gNextValid = false;   // 0.0.0.12: cached matchopts.txt for the main-menu "Start match" row (reloaded after a save)
FOpts gNext;
void SaveLast(const FOpts& O)
{
    gNextValid = false;
    if (!EnsureDir()) return;
    wchar_t P[MAX_PATH * 2]; LastPath(P, _countof(P));
    if (SaveOpts(P, O, nullptr)) UTSplit_Log(L"matchopts: last used options saved (%s)", P);
}

// Weapons Random: a new random weapon (one this build has; not the redeemer or the hammer) for each travel.
void PickArena(const FOpts& O)
{
    if (O.Arena != ARENA_RANDOM) return;
    int C[NUM_WEAPONS], N = 0;
    for (int w = 0; w < NUM_WEAPONS; ++w)
        if (kWeapons[w].Have && wcscmp(kWeapons[w].Key, L"redeemer") && wcscmp(kWeapons[w].Key, L"hammer") && w != gArenaPick) C[N++] = w;
    if (!N) return;
    static bool Seeded = false;
    if (!Seeded) { srand((unsigned)GetTickCount() * 2654435761u); Seeded = true; }
    gArenaPick = C[rand() % N];
    UTSplit_Log(L"matchopts: weapons random -> %s only", kWeapons[gArenaPick].Label);
}

void QueueTravel(const wchar_t* Why)
{
    PickArena(gPend);
    gForce = gPend;            // the extras go with the travel and stay in force on later maps
    gForceOn = true;
    wchar_t Url[640];
    BuildUrl(gPend, NumLocalPlayers(), Url, _countof(Url));
    _snwprintf_s(gTravelUrl, _countof(gTravelUrl), _TRUNCATE, L"open %s", Url);
    gTravelNow = true;
    gPostTravel = true;
    gPostTeamDmg = kModes[gPend.Mode].Team ? gPend.TeamDmg : 0;
    gMixedOn = gPend.Skill == SKILL_MIXED;
    SaveLast(gPend);
    UTSplit_Log(L"matchopts: %s -> one travel queued: %s", Why, gTravelUrl);
}

// ---------------------------------------------------------------------------
// Extras (0.0.0.10): applied to the live world (authority only: standalone or listen host), every match world while
// gForceOn. Originals are remembered per world so Default / Off puts the game's own value back.
// ---------------------------------------------------------------------------
struct FWorldState
{
    void* World;
    bool HaveGrav; float Grav;
    bool HaveSP; float SP;
    bool HaveWS; bool WS;
    bool HaveOT; bool OT;
    bool AmmoSet;
    bool HaveInv; int InvNum;
    int  GodSet[5];        // slot -> we cleared bDamageHurtsHealth on its pawn
    bool SpeedSet;
    struct { void* PS; void* Pawn; } Seen[64]; int NumSeen;
    int  HealthLogs;
} gW;

void* AuthGM(void* World)
{
    void* GM = (gReady && World) ? pGetAuthGM(World) : nullptr;
    return (GM && pIsChildOf(ClassOf(GM), pClsUTGM())) ? GM : nullptr;
}

void LogWorldExtras(const wchar_t* Why)
{
    void* GM = AuthGM(gWorld); void* GS = gWorld ? pGetGS(gWorld) : nullptr;
    if (!GM) { UTSplit_Log(L"matchopts: extras (%s): no game", Why); return; }
    uint8_t Ammo = 0; Get(GM, O_.AmmoLimited, Ammo);
    float SP = 0; Get(GS, O_.SpawnProt, SP);
    void* WS = pGetWS ? pGetWS(gWorld, false, false) : nullptr;
    float G = (WS && pGetGravZ) ? pGetGravZ(WS) : 0.f;
    FArr Inv = {}; if (O_.DefInv > 0) memcpy(&Inv, (uint8_t*)GM + O_.DefInv, sizeof(Inv));
    wchar_t InvN[400] = L"";
    for (int i = 0; i < Inv.Num && i < 24 && Inv.Data; ++i) { wchar_t CN[64]; ObjName(((void**)Inv.Data)[i], CN, _countof(CN)); wcsncat_s(InvN, CN, _TRUNCATE); wcsncat_s(InvN, L" ", _TRUNCATE); }
    int Mercy = -1; if (pIsChildOf(ClassOf(GM), pClsTeamGM())) Get(GM, O_.Mercy, Mercy);
    UTSplit_Log(L"matchopts: extras (%s): bAmmoIsLimited %d, gravity %.1f, SpawnProtectionTime %.2f, bWeaponStay %d, bAllowOvertime %d, "
                L"MercyScore %d, DefaultInventory %d: %s; self damage %d, fall damage %d, power-ups %d, god %d, health %d, speed %d%%",
                Why, Ammo, G, SP, GetBit(GS, O_.WStayOff, O_.WStayMask) ? 1 : 0, GetBit(GM, O_.OvertimeOff, O_.OvertimeMask) ? 1 : 0,
                Mercy, Inv.Num, InvN, gForce.SelfDmg, gForce.FallDmg, gForce.Powerups, gForce.God, gForce.Health, gForce.PSpeed);
}

void ApplyWorldExtras(const wchar_t* Why)
{
    void* GM = AuthGM(gWorld);
    void* GS = gWorld ? pGetGS(gWorld) : nullptr;
    if (!GM || !GS || !gForceOn) return;
    ResolveOffsets();
    if (gW.World != gWorld) { memset(&gW, 0, sizeof(gW)); gW.World = gWorld; }
    const FOpts& F = gForce;
    // Infinite ammo
    if (O_.AmmoLimited > 0)
    {
        if (F.InfAmmo) { Set<uint8_t>(GM, O_.AmmoLimited, 0); gW.AmmoSet = true; }
        else if (gW.AmmoSet) { Set<uint8_t>(GM, O_.AmmoLimited, 1); gW.AmmoSet = false; }
    }
    // Low gravity (of the map's own gravity)
    void* WS = pGetWS ? pGetWS(gWorld, false, false) : nullptr;
    if (WS && pGetGravZ && pSetGrav)
    {
        if (!gW.HaveGrav && F.Grav) { gW.Grav = pGetGravZ(WS); gW.HaveGrav = true; }
        if (gW.HaveGrav)
        {
            float G = gW.Grav * kGravFactor[F.Grav];
            if (pGetGravZ(WS) != G) { pSetGrav(GM, G); UTSplit_Log(L"matchopts: gravity %.1f -> %.1f (%s)", gW.Grav, G, kGravLabel[F.Grav]); }
        }
    }
    // Spawn protection
    if (O_.SpawnProt > 0)
    {
        if (!gW.HaveSP && F.SpawnProt >= 0) { Get(GS, O_.SpawnProt, gW.SP); gW.HaveSP = true; }
        if (gW.HaveSP) Set(GS, O_.SpawnProt, F.SpawnProt >= 0 ? (float)F.SpawnProt : gW.SP);
    }
    // Weapon stay
    if (O_.WStayOff > 0)
    {
        if (!gW.HaveWS && F.WStay >= 0) { gW.WS = GetBit(GS, O_.WStayOff, O_.WStayMask); gW.HaveWS = true; }
        if (gW.HaveWS) SetBit(GS, O_.WStayOff, O_.WStayMask, F.WStay >= 0 ? F.WStay != 0 : gW.WS);
    }
    // Overtime
    if (O_.OvertimeOff > 0)
    {
        if (!gW.HaveOT && F.Overtime >= 0) { gW.OT = GetBit(GM, O_.OvertimeOff, O_.OvertimeMask); gW.HaveOT = true; }
        if (gW.HaveOT) SetBit(GM, O_.OvertimeOff, O_.OvertimeMask, F.Overtime >= 0 ? F.Overtime != 0 : gW.OT);
    }
    // Player weapons at spawn: append the weapons to AUTGameMode::DefaultInventory (TArray<TSubclassOf<AUTInventory>>,
    // FMemory::Realloc like FHeapAllocator); Default = the original count again. Not with Instagib / a weapon arena.
    if (O_.DefInv > 0 && pLoadClass && pRealloc)
    {
        FArr* Inv = (FArr*)((uint8_t*)GM + O_.DefInv);
        bool Want = F.SpawnWeap && !F.Instagib && !F.Arena;
        if (Want && !gW.HaveInv)
        {
            gW.InvNum = Inv->Num; gW.HaveInv = true;
            void* Add[NUM_WEAPONS]; int NA = 0;
            for (int w = 0; w < NUM_WEAPONS; ++w)
            {
                if (!kWeapons[w].Have || !wcscmp(kWeapons[w].Key, L"redeemer") || !wcscmp(kWeapons[w].Key, L"hammer") || !wcscmp(kWeapons[w].Key, L"enforcer")) continue;
                void* C = pLoadClass(pClsWeapon(), nullptr, kWeapons[w].Path, nullptr, 0, nullptr);
                bool Dup = !C;
                for (int i = 0; C && i < Inv->Num; ++i) if (((void**)Inv->Data)[i] == C) Dup = true;
                if (!Dup) Add[NA++] = C;
            }
            int NewNum = Inv->Num + NA;
            if (NA && NewNum > Inv->Max)
            {
                void* D = pRealloc(Inv->Data, (size_t)NewNum * sizeof(void*), 0);
                if (D) { Inv->Data = D; Inv->Max = NewNum; }
            }
            if (NA && NewNum <= Inv->Max)
            {
                for (int i = 0; i < NA; ++i) ((void**)Inv->Data)[Inv->Num + i] = Add[i];
                Inv->Num = NewNum;
            }
            UTSplit_Log(L"matchopts: spawn weapons: All weapons (%d added, DefaultInventory %d -> %d)", NA, gW.InvNum, Inv->Num);
        }
        else if (!Want && gW.HaveInv)
        {
            if (Inv->Num > gW.InvNum) Inv->Num = gW.InvNum;
            gW.HaveInv = false;
            UTSplit_Log(L"matchopts: spawn weapons: Default (DefaultInventory %d)", Inv->Num);
        }
    }
    LogWorldExtras(Why);
}

// Per tick: pawn rows (health at each spawn, player speed, god mode). Pawns come from the game state's PlayerArray
// (players and bots: PlayerState -> Owner = controller -> GetPawn), god mode from our local players' controllers.
void TickPawnExtras()
{
    void* GM = AuthGM(gWorld);
    void* GS = gWorld ? pGetGS(gWorld) : nullptr;
    if (!GM || !GS || !gForceOn || !pGetPawn || O_.PlayerArray <= 0 || O_.Owner <= 0) return;
    if (gW.World != gWorld) return;   // ApplyWorldExtras runs first on a new world
    const FOpts& F = gForce;
    FArr* PA = (FArr*)((uint8_t*)GS + O_.PlayerArray);
    for (int i = 0; PA->Data && i < PA->Num && i < 64; ++i)
    {
        void* PS = ((void**)PA->Data)[i];
        void* Ctrl = nullptr;
        if (!PS || !Get(PS, O_.Owner, Ctrl) || !Ctrl) continue;
        void* Pawn = pGetPawn(Ctrl);
        if (!Pawn || !IsA(Pawn, pClsChar)) continue;
        // new spawn?
        int k = 0;
        while (k < gW.NumSeen && gW.Seen[k].PS != PS) ++k;
        if (k >= 64) continue;
        bool New = k == gW.NumSeen || gW.Seen[k].Pawn != Pawn;
        if (k == gW.NumSeen) { gW.Seen[k].PS = PS; ++gW.NumSeen; }
        gW.Seen[k].Pawn = Pawn;
        if (New && F.Health > 0 && O_.Health > 0 && O_.HealthMax > 0)
        {
            Set(Pawn, O_.Health, F.Health); Set(Pawn, O_.HealthMax, F.Health);
            if (gW.HealthLogs++ < 40) UTSplit_Log(L"matchopts: health: pawn %p (PS %p) spawned: Health = HealthMax = %d", Pawn, PS, F.Health);
        }
        if (O_.SpeedPct > 0 && (F.PSpeed != 100 || gW.SpeedSet))
        {
            float Want = F.PSpeed / 100.f, Cur = 0.f;
            Get(Pawn, O_.SpeedPct, Cur);
            if (Cur != Want) Set(Pawn, O_.SpeedPct, Want);
        }
    }
    gW.SpeedSet = F.PSpeed != 100;   // back at 100: the pass above wrote 1.0 once
    // god mode: local players only
    for (int Slot = 1; Slot <= 4 && O_.HurtsHealth > 0; ++Slot)
    {
        void* LP = Players_SlotLP(Slot);
        void* PC = LP ? *(void**)((uint8_t*)LP + 0x30) : nullptr;   // UPlayer::PlayerController (DESIGN §1.5)
        void* Pawn = PC ? pGetPawn(PC) : nullptr;
        bool Want = F.God == 1 || F.God == Slot + 1;
        if (!Pawn || !IsA(Pawn, pClsChar)) continue;
        uint8_t Hurts = 1; Get(Pawn, O_.HurtsHealth, Hurts);
        if (Want && Hurts)
        {
            Set<uint8_t>(Pawn, O_.HurtsHealth, 0);
            if (!gW.GodSet[Slot]) UTSplit_Log(L"matchopts: god mode ON for P%d (pawn %p bDamageHurtsHealth = 0)", Slot, Pawn);
            gW.GodSet[Slot] = 1;
        }
        else if (!Want && gW.GodSet[Slot])
        {
            Set<uint8_t>(Pawn, O_.HurtsHealth, 1);
            gW.GodSet[Slot] = 0;
            UTSplit_Log(L"matchopts: god mode OFF for P%d (pawn %p bDamageHurtsHealth = 1)", Slot, Pawn);
        }
    }
}

// Hooks (prepared by MatchOpts_PrepareHooks, installed with the rest).
int gDmgLogs = 0, gRelLogs = 0;
bool HookModDmg(void* GM, int* Damage, void* Momentum, void* Injured, void* InstigatedBy, const void* Hit, void* Causer, void* DmgType)
{
    bool R = pOrigModDmg(GM, Damage, Momentum, Injured, InstigatedBy, Hit, Causer, DmgType);
    if (gForceOn && (!gForce.SelfDmg || !gForce.FallDmg) && Damage && *Damage > 0 && Injured && O_.PawnCtrl > 0)
    {
        void* Ctrl = nullptr; Get(Injured, O_.PawnCtrl, Ctrl);
        bool Fall = DmgType && pClsFell && DmgType == pClsFell();
        bool Zero = Fall ? !gForce.FallDmg : (!gForce.SelfDmg && InstigatedBy && InstigatedBy == Ctrl);
        if (Zero)
        {
            if (gDmgLogs++ < 30) UTSplit_Log(L"matchopts: %s damage %d to pawn %p zeroed", Fall ? L"falling" : L"self", *Damage, Injured);
            *Damage = 0;
        }
    }
    return R;
}
bool HookRelevance(void* GM, void* Other)
{
    if (gForceOn && !gForce.Powerups && Other && O_.InvType > 0 && IsA(Other, pClsPickupInv))
    {
        void* T = nullptr; Get(Other, O_.InvType, T);
        if (T && ((pClsTimedPU && pIsChildOf(T, pClsTimedPU())) || (pClsJumpBoots && pIsChildOf(T, pClsJumpBoots()))))
        {
            wchar_t CN[64]; ObjName(T, CN, _countof(CN));
            if (gRelLogs++ < 40) UTSplit_Log(L"matchopts: power-ups off: pickup %p (%s) removed", Other, CN);
            return false;
        }
    }
    return pOrigRel(GM, Other);
}

// ---------------------------------------------------------------------------
// 0.0.0.20 Bot skill now: every bot controller in PlayerArray (PS Owner is an AUTBot) gets AUTBot::InitializeSkill.
// UT gives a bot GameDifficulty + its character's SkillAdjust (UTGameMode.cpp AddBot); the adjust is remembered per bot
// at first sight (Skill - GameDifficulty) and kept on a level change. Mixed: a random level 0..7 per bot, stable per
// controller for the world; new bots get theirs on the next poll.
// ---------------------------------------------------------------------------
const wchar_t* OffOn(int V);
struct FBotRec { void* Ctrl; float Adj; int Mixed; bool Seen; };
FBotRec gBots[64];
int     gNumBots = 0;
void*   gBotsWorld = nullptr;
int     gBotPoll = 0;
int     gBotLogs = 0;

void BotName(void* PS, void* Ctrl, wchar_t* Out, size_t N)
{
    FStr* Nm = (PS && O_.PSName > 0) ? (FStr*)((uint8_t*)PS + O_.PSName) : nullptr;
    if (Nm && Nm->Data && Nm->Num > 1) wcsncpy_s(Out, N, Nm->Data, _TRUNCATE); else ObjName(Ctrl, Out, N);
}
int RandomLevel()
{
    static bool Seeded = false;
    if (!Seeded) { srand((unsigned)GetTickCount() * 2246822519u + 7u); Seeded = true; }
    return rand() % 8;
}
// Records every bot of the world (new ones: adjust from the game mode's current GameDifficulty); drops gone ones.
void ScanBots(void* GM)
{
    void* GS = gWorld ? pGetGS(gWorld) : nullptr;
    if (gBotsWorld != gWorld) { gNumBots = 0; gBotsWorld = gWorld; }
    if (!GM || !GS || !pInitSkill || !pClsBot || O_.BotSkill <= 0 || O_.PlayerArray <= 0 || O_.Owner <= 0) { gNumBots = 0; return; }   // review: no stale controllers
    for (int i = 0; i < gNumBots; ++i) gBots[i].Seen = false;
    float Diff = 0.f; Get(GM, O_.Difficulty, Diff);
    FArr* PA = (FArr*)((uint8_t*)GS + O_.PlayerArray);
    for (int i = 0; i < PA->Num && i < 64 && PA->Data; ++i)
    {
        void* PS = ((void**)PA->Data)[i];
        void* Ctrl = nullptr;
        if (!PS || !Get(PS, O_.Owner, Ctrl) || !Ctrl || !IsA(Ctrl, pClsBot)) continue;
        int k = 0;
        while (k < gNumBots && gBots[k].Ctrl != Ctrl) ++k;
        if (k == gNumBots)
        {
            if (gNumBots >= 64) continue;
            float Sk = 0.f; Get(Ctrl, O_.BotSkill, Sk);
            gBots[gNumBots++] = { Ctrl, Sk - Diff, -1, true };
        }
        else gBots[k].Seen = true;
    }
    int n = 0;
    for (int i = 0; i < gNumBots; ++i) if (gBots[i].Seen) gBots[n++] = gBots[i];   // bots that left are dropped
    gNumBots = n;
}
void* BotPS(void* Ctrl)
{
    void* GS = gWorld ? pGetGS(gWorld) : nullptr;
    if (!GS || O_.PlayerArray <= 0) return nullptr;
    FArr* PA = (FArr*)((uint8_t*)GS + O_.PlayerArray);
    for (int i = 0; i < PA->Num && i < 64 && PA->Data; ++i)
    {
        void* PS = ((void**)PA->Data)[i]; void* C = nullptr;
        if (PS && Get(PS, O_.Owner, C) && C == Ctrl) return PS;
    }
    return nullptr;
}
// Level 0..7: GameDifficulty + the bot's own adjust; SKILL_MIXED: the bot's random level (assigned when it has none).
void SetBotSkill(FBotRec& B, int Level, const wchar_t* Why, bool Log)
{
    float Want;
    if (Level == SKILL_MIXED) { if (B.Mixed < 0) B.Mixed = RandomLevel(); Want = (float)B.Mixed; }
    else { Want = (float)Level + B.Adj; Want = Want < 0.f ? 0.f : (Want > 8.f ? 8.f : Want); }
    float Before = 0.f, After = 0.f;
    Get(B.Ctrl, O_.BotSkill, Before);
    pInitSkill(B.Ctrl, Want);
    Get(B.Ctrl, O_.BotSkill, After);
    if (Log)
    {
        wchar_t N[64]; BotName(BotPS(B.Ctrl), B.Ctrl, N, _countof(N));
        UTSplit_Log(L"matchopts: bot skill (%s): %s Skill %.2f -> %.2f (%s%s, adjust %+.2f)", Why, N, Before, After,
                    Level == SKILL_MIXED ? L"Mixed level " : L"", Level == SKILL_MIXED ? kSkill[B.Mixed] : kSkill[Level], B.Adj);
    }
}
void ApplyBotSkill(void* GM, int Level, const wchar_t* Why)
{
    ScanBots(GM);
    if (Level == SKILL_MIXED) for (int i = 0; i < gNumBots; ++i) gBots[i].Mixed = -1;   // a fresh random level each
    for (int i = 0; i < gNumBots; ++i) SetBotSkill(gBots[i], Level, Why, true);
    UTSplit_Log(L"matchopts: bot skill %s: %d bot(s) re-initialised", kSkill[Level], gNumBots);
}
// Mixed in force: new bots get a random level, and a bot whose Skill UT changed gets its level back (every 30 ticks).
void TickMixedBots()
{
    if (!gMixedOn || ++gBotPoll < 30) return;
    gBotPoll = 0;
    void* GM = LiveGM();
    if (!GM) return;
    ScanBots(GM);
    for (int i = 0; i < gNumBots; ++i)
    {
        FBotRec& B = gBots[i];
        float Sk = 0.f; Get(B.Ctrl, O_.BotSkill, Sk);
        if (B.Mixed >= 0 && fabsf(Sk - (float)B.Mixed) < 0.01f) continue;
        SetBotSkill(B, SKILL_MIXED, B.Mixed < 0 ? L"mixed, new bot" : L"mixed, put back", gBotLogs++ < 64);
    }
}

// "Now" rows: only for the running game type (pending game type = live one).
bool NowTime() { return gLiveOk && LiveGM() && gPend.Mode == gLive.Mode && kModes[gLive.Mode].NowTimeGoal && pSetTimeLimit; }
bool NowBots() { return gLiveOk && LiveGM() && gPend.Mode == gLive.Mode && gPend.Bots >= 0 && pSetBotCount; }
// 0.0.0.20: the game-mode field rows (authority game mode of the same game type; never on a LAN client: no auth GM there)
bool NowField() { return gLiveOk && LiveGM() && gPend.Mode == gLive.Mode; }
bool NowSkill() { return NowField() && pInitSkill && O_.BotSkill > 0 && O_.Difficulty > 0; }
bool NowTeam() { void* GM = LiveGM(); return NowField() && GM && kModes[gLive.Mode].Team && pIsChildOf(ClassOf(GM), pClsTeamGM()); }

void ApplyNow(int Slot)
{
    void* GM = LiveGM();
    void* GS = gWorld ? pGetGS(gWorld) : nullptr;
    bool InProg = GS && pIsInProgress && pIsInProgress(GS);
    wchar_t Msg[96] = L"";
    if (NowTime() && GM && gPend.Time != gLive.Time)
    {
        int NewSec = gPend.Time * 60;
        Set(GM, O_.TimeLimit, NewSec);   // AUTGameMode::TimeLimit (seconds after InitGame); StartMatch copies it
        if (InProg && GS)
        {
            int OldTL = 0, Remain = 0, Elapsed = 0;
            Get(GS, O_.GSTimeLimit, OldTL);
            if (gOffRemaining) Get(GS, (int)gOffRemaining, Remain);
            Get(GS, O_.GSElapsed, Elapsed);
            int Used = OldTL > 0 ? OldTL - Remain : Elapsed;
            pSetTimeLimit(GS, NewSec);
            if (NewSec > 0)
            {
                int Left = NewSec - Used; if (Left < 30) Left = 30;
                pSetRemainingTime(GS, Left);
                UTSplit_Log(L"matchopts: now: time limit %d min (used %d s, %d s left)", gPend.Time, Used, Left);
            }
            else UTSplit_Log(L"matchopts: now: time limit none");
        }
        else UTSplit_Log(L"matchopts: now: time limit %d min (match not started: applies at the start)", gPend.Time);
        gLive.Time = gPend.Time;
        _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, gPend.Time ? L"Time limit %d min: now" : L"No time limit: now", gPend.Time);
    }
    if (NowTime() && GM && gPend.Goal != gLive.Goal)
    {
        Set(GM, O_.GoalScore, gPend.Goal);
        if (GS && pSetGoalScore) pSetGoalScore(GS, gPend.Goal);
        UTSplit_Log(L"matchopts: now: goal score %d", gPend.Goal);
        gLive.Goal = gPend.Goal;
        _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"%s %d: now", kModes[gLive.Mode].GoalLabel, gPend.Goal);
    }
    if (NowBots() && GM && gPend.Bots != gLive.Bots)
    {
        pSetBotCount(GM, (uint8_t)gPend.Bots);   // BotFillCount = NumPlayers + n; UT adds/removes bots over the next seconds
        int Fill = 0; Get(GM, O_.BotFill, Fill);
        UTSplit_Log(L"matchopts: now: SetBotCount(%d) -> BotFillCount %d", gPend.Bots, Fill);
        gLive.Bots = gPend.Bots;
        _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"Bots %d: now", gPend.Bots);
    }
    // 0.0.0.20: field rows
    if (NowSkill() && GM && gPend.Skill != gLive.Skill)
    {
        float Old = 0.f; Get(GM, O_.Difficulty, Old);
        ScanBots(GM);   // record every bot's adjust before GameDifficulty changes
        float D = (float)(gPend.Skill == SKILL_MIXED ? SKILL_MIXED_URL : gPend.Skill);
        Set(GM, O_.Difficulty, D);
        UTSplit_Log(L"matchopts: now: GameDifficulty %.2f -> %.2f (Bot skill %s)", Old, D, kSkill[gPend.Skill]);
        gMixedOn = gPend.Skill == SKILL_MIXED;
        ApplyBotSkill(GM, gPend.Skill, L"now");
        gLive.Skill = gPend.Skill;
        _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"Bot skill %s: now", kSkill[gPend.Skill]);
    }
    if (NowField() && GM && gPend.ForceRespawn != gLive.ForceRespawn && O_.ForceRespawn > 0)
    {
        uint8_t Old = 0; Get(GM, O_.ForceRespawn, Old);
        Set<uint8_t>(GM, O_.ForceRespawn, gPend.ForceRespawn ? 1 : 0);
        uint8_t New = 0; Get(GM, O_.ForceRespawn, New);
        UTSplit_Log(L"matchopts: now: bForceRespawn %d -> %d", Old, New);
        gLive.ForceRespawn = gPend.ForceRespawn;
        _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"Force respawn %s: now", OffOn(gPend.ForceRespawn));
    }
    if (NowField() && GM && gPend.RespawnWait != gLive.RespawnWait && O_.RespawnWait > 0)
    {
        float Old = 0.f, OldGS = -1.f, NewGS = -1.f; Get(GM, O_.RespawnWait, Old); Get(GS, O_.GSRespawnWait, OldGS);
        Set(GM, O_.RespawnWait, (float)gPend.RespawnWait);
        if (GS && pGSSetRespawnWait) pGSSetRespawnWait(GS, (float)gPend.RespawnWait);   // UT copies it to the game state at InitGameState
        else if (GS) Set(GS, O_.GSRespawnWait, (float)gPend.RespawnWait);
        Get(GS, O_.GSRespawnWait, NewGS);
        UTSplit_Log(L"matchopts: now: RespawnWaitTime %.1f -> %d (game state %.1f -> %.1f)", Old, gPend.RespawnWait, OldGS, NewGS);
        gLive.RespawnWait = gPend.RespawnWait;
        _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"Respawn wait %d s: now", gPend.RespawnWait);
    }
    if (NowField() && GM && gPend.StartArmor != gLive.StartArmor && O_.StartArmor > 0)
    {
        uint8_t Old = 0; Get(GM, O_.StartArmor, Old);
        Set<uint8_t>(GM, O_.StartArmor, gPend.StartArmor ? 1 : 0);
        uint8_t New = 0; Get(GM, O_.StartArmor, New);
        UTSplit_Log(L"matchopts: now: bPlayersStartWithArmor %d -> %d (next spawn)", Old, New);
        gLive.StartArmor = gPend.StartArmor;
        _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"Start with armor %s: next spawn", OffOn(gPend.StartArmor));
    }
    if (NowTeam() && GM && gPend.Balance != gLive.Balance && O_.Balance > 0)
    {
        uint8_t Old = 0; Get(GM, O_.Balance, Old);
        Set<uint8_t>(GM, O_.Balance, gPend.Balance ? 1 : 0);
        uint8_t New = 0; Get(GM, O_.Balance, New);
        UTSplit_Log(L"matchopts: now: bBalanceTeams %d -> %d", Old, New);
        gLive.Balance = gPend.Balance;
        _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"Balance teams %s: now", OffOn(gPend.Balance));
    }
    if (NowTeam() && GM && gPend.TeamDmg != gLive.TeamDmg && O_.TeamDmg > 0)
    {
        float Old = 0.f, New = 0.f; Get(GM, O_.TeamDmg, Old);
        Set(GM, O_.TeamDmg, gPend.TeamDmg / 100.f);
        Get(GM, O_.TeamDmg, New);
        UTSplit_Log(L"matchopts: now: TeamDamagePct %.2f -> %.2f", Old, New);
        gLive.TeamDmg = gPend.TeamDmg;
        gPostTeamDmg = gPend.TeamDmg;
        if (gPend.TeamDmg) _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"Team damage %d%%: now", gPend.TeamDmg);
        else wcscpy_s(Msg, L"Team damage Off: now");
    }
    if (Msg[0] && Slot) UTSplit_Note(Slot, Msg, 2.5f);
}

// ---------------------------------------------------------------------------
// Page
// ---------------------------------------------------------------------------
enum { PG_MATCH = UTS_PAGE_MATCH, PG_MAPS, PG_SELECT, PG_DELETE, PG_DELCONFIRM, PG_LAST = UTS_PAGE_MATCH + 19 };
enum ERow { R_Leave, R_Restart, R_Map, R_Mode, R_Time, R_Goal, R_Bots, R_Skill, R_ForceRespawn, R_RespawnWait, R_StartArmor,
            R_Balance, R_TeamDmg, R_Instagib, R_Arena, R_Speed, R_BigHead, R_Reset, R_Select, R_Save, R_Delete,
            R_Back, R_Cancel, R_DelYes,
            R_Quick, R_SpawnWeap, R_InfAmmo, R_SelfDmg, R_FallDmg, R_God, R_Health, R_Grav, R_Powerups, R_PSpeed, R_SpawnProt,
            R_WStay, R_Overtime, R_Mercy,
            R_ListBase = 1000 };
const int kExtraRows[] = { R_SpawnWeap, R_InfAmmo, R_SelfDmg, R_FallDmg, R_God, R_Health, R_Grav, R_PSpeed, R_SpawnProt, R_WStay, R_Overtime };

const wchar_t* OffOn(int V) { return V ? L"On" : L"Off"; }

void ValueOf(int Row, const FOpts& O, wchar_t* V, size_t N)
{
    switch (Row)
    {
    case R_Map: wcsncpy_s(V, N, O.Map, _TRUNCATE); break;
    case R_Mode: wcsncpy_s(V, N, kModes[O.Mode].Label, _TRUNCATE); break;
    case R_Time: if (O.Time) _snwprintf_s(V, N, _TRUNCATE, L"%d min", O.Time); else wcsncpy_s(V, N, L"None", _TRUNCATE); break;
    case R_Goal: if (O.Goal) _snwprintf_s(V, N, _TRUNCATE, L"%d", O.Goal); else wcsncpy_s(V, N, L"None", _TRUNCATE); break;
    case R_Bots: if (O.Bots < 0) wcsncpy_s(V, N, L"Auto", _TRUNCATE); else if (!O.Bots) wcsncpy_s(V, N, L"Off", _TRUNCATE); else _snwprintf_s(V, N, _TRUNCATE, L"%d", O.Bots); break;
    case R_Skill: _snwprintf_s(V, N, _TRUNCATE, L"%s", kSkill[(O.Skill >= 0 && O.Skill <= SKILL_MIXED) ? O.Skill : 3]); break;
    case R_ForceRespawn: wcsncpy_s(V, N, OffOn(O.ForceRespawn), _TRUNCATE); break;
    case R_RespawnWait: _snwprintf_s(V, N, _TRUNCATE, L"%d s", O.RespawnWait); break;
    case R_StartArmor: wcsncpy_s(V, N, OffOn(O.StartArmor), _TRUNCATE); break;
    case R_Balance: wcsncpy_s(V, N, OffOn(O.Balance), _TRUNCATE); break;
    case R_TeamDmg: if (O.TeamDmg) _snwprintf_s(V, N, _TRUNCATE, L"%d%%", O.TeamDmg); else wcsncpy_s(V, N, L"Off", _TRUNCATE); break;
    case R_Instagib: wcsncpy_s(V, N, OffOn(O.Instagib), _TRUNCATE); break;
    case R_Arena:
        if (O.Arena == ARENA_RANDOM) wcsncpy_s(V, N, L"Random", _TRUNCATE);
        else if (O.Arena > 0) _snwprintf_s(V, N, _TRUNCATE, L"%s only", kWeapons[O.Arena - 1].Label);
        else wcsncpy_s(V, N, L"Default", _TRUNCATE);
        break;
    case R_SpawnWeap: wcsncpy_s(V, N, O.SpawnWeap ? L"All weapons" : L"Default", _TRUNCATE); break;
    case R_InfAmmo: wcsncpy_s(V, N, OffOn(O.InfAmmo), _TRUNCATE); break;
    case R_SelfDmg: wcsncpy_s(V, N, OffOn(O.SelfDmg), _TRUNCATE); break;
    case R_FallDmg: wcsncpy_s(V, N, OffOn(O.FallDmg), _TRUNCATE); break;
    case R_God: wcsncpy_s(V, N, kGodLabel[O.God < 0 || O.God > 5 ? 0 : O.God], _TRUNCATE); break;
    case R_Health: if (O.Health) _snwprintf_s(V, N, _TRUNCATE, L"%d", O.Health); else wcsncpy_s(V, N, L"Default (100)", _TRUNCATE); break;
    case R_Grav: wcsncpy_s(V, N, kGravLabel[O.Grav & 3], _TRUNCATE); break;
    case R_Powerups: wcsncpy_s(V, N, OffOn(O.Powerups), _TRUNCATE); break;
    case R_PSpeed: _snwprintf_s(V, N, _TRUNCATE, L"%d%%", O.PSpeed); break;
    case R_SpawnProt: if (O.SpawnProt < 0) wcsncpy_s(V, N, L"Default", _TRUNCATE); else if (!O.SpawnProt) wcsncpy_s(V, N, L"Off", _TRUNCATE); else _snwprintf_s(V, N, _TRUNCATE, L"%d s", O.SpawnProt); break;
    case R_WStay: wcsncpy_s(V, N, O.WStay < 0 ? L"Default" : OffOn(O.WStay), _TRUNCATE); break;
    case R_Overtime: wcsncpy_s(V, N, O.Overtime < 0 ? L"Default" : OffOn(O.Overtime), _TRUNCATE); break;
    case R_Mercy:
        if (O.Mercy < 0)
        {
            int D = CdoMercy(O.Mode);
            if (D > 0) _snwprintf_s(V, N, _TRUNCATE, L"Default (lead of %d)", D);
            else wcsncpy_s(V, N, D == 0 ? L"Default (off)" : L"Default", _TRUNCATE);
        }
        else if (O.Mercy) _snwprintf_s(V, N, _TRUNCATE, L"Lead of %d", O.Mercy); else wcsncpy_s(V, N, L"Off", _TRUNCATE);
        break;
    case R_Speed: if (O.Speed == 100) wcsncpy_s(V, N, L"Normal", _TRUNCATE); else _snwprintf_s(V, N, _TRUNCATE, L"%d%%", O.Speed); break;
    case R_BigHead: wcsncpy_s(V, N, OffOn(O.BigHead), _TRUNCATE); break;
    default: V[0] = 0; break;
    }
}
bool RowDiffers(int Row)
{
    wchar_t A[64], B[64]; ValueOf(Row, gPend, A, 64); ValueOf(Row, gLive, B, 64);
    return _wcsicmp(A, B) != 0;
}
const wchar_t* RowLabel(int Row)
{
    switch (Row)
    {
    case R_Map: return L"Change map"; case R_Mode: return L"Game type"; case R_Time: return L"Time limit";
    case R_Goal: return kModes[gPend.Mode].GoalLabel; case R_Bots: return L"Bots"; case R_Skill: return L"Bot skill";
    case R_ForceRespawn: return L"Force respawn"; case R_RespawnWait: return L"Respawn wait"; case R_StartArmor: return L"Start with armor";
    case R_Balance: return L"Balance teams"; case R_TeamDmg: return L"Team damage"; case R_Instagib: return L"Instagib";
    case R_Arena: return L"Weapons"; case R_Speed: return L"Game speed"; case R_BigHead: return L"Big head";
    case R_SpawnWeap: return L"Player weapons at spawn"; case R_InfAmmo: return L"Infinite ammo"; case R_SelfDmg: return L"Self-damage";
    case R_FallDmg: return L"Falling damage"; case R_God: return L"God mode"; case R_Health: return L"Player health";
    case R_Grav: return L"Low gravity"; case R_Powerups: return L"Power-ups"; case R_PSpeed: return L"Player speed";
    case R_SpawnProt: return L"Spawn protection"; case R_WStay: return L"Weapon stay"; case R_Overtime: return L"Overtime";
    case R_Mercy: return L"Mercy rule";
    }
    return L"";
}

FUTSExtRow& AddRow(FUTSExtPage& P, int Kind, int Id, const wchar_t* Label, const wchar_t* Help = nullptr)
{
    static FUTSExtRow Dummy;
    if (P.NumRows >= UTS_EXT_MAX_ROWS) return Dummy;
    FUTSExtRow& R = P.Rows[P.NumRows++];
    memset(&R, 0, sizeof(R));
    R.Kind = Kind; R.Id = Id;
    wcsncpy_s(R.Label, Label ? Label : L"", _TRUNCATE);
    if (Help) wcsncpy_s(R.Help, Help, _TRUNCATE);
    return R;
}

void AddValueRow(FUTSExtPage& P, int Row, const wchar_t* Help, const wchar_t* GreyReason, bool Now, int Kind = UTS_EXT_CHOICE)
{
    if (GreyReason)
    {
        FUTSExtRow& R = AddRow(P, UTS_EXT_DISABLED, Row, RowLabel(Row), Help);
        wchar_t V[48]; ValueOf(Row, gPend, V, 48);
        _snwprintf_s(R.Label, _countof(R.Label), _TRUNCATE, L"%s: %s", RowLabel(Row), V);
        wcsncpy_s(R.Reason, GreyReason, _TRUNCATE);
        return;
    }
    FUTSExtRow& R = AddRow(P, Kind, Row, RowLabel(Row));
    ValueOf(Row, gPend, R.Value, _countof(R.Value));
    if (Row == R_Map) wcsncat_s(R.Value, !_wcsicmp(gPend.Map, gLive.Map) ? L" (now)" : L" (next)", _TRUNCATE);
    else if (gLiveOk && RowDiffers(Row)) wcsncat_s(R.Value, L" (next)", _TRUNCATE);
    _snwprintf_s(R.Help, _countof(R.Help), _TRUNCATE, L"%s %s", Help ? Help : L"", Now ? L"Applies now." : L"Applies when you leave.");
}

void LeaveLine(wchar_t* Out, size_t N)
{
    if (!gLiveOk || Same(gPend, gLive)) { wcsncpy_s(Out, N, L"On leaving: nothing changes", _TRUNCATE); return; }
    bool Map = _wcsicmp(gPend.Map, gLive.Map) != 0, Mode = gPend.Mode != gLive.Mode;
    FOpts T = gPend; wcscpy_s(T.Map, gLive.Map); T.Mode = gLive.Mode;
    if (Mode) { T.Time = gLive.Time; T.Goal = gLive.Goal; }   // follow the game type: not "new settings" by themselves
    bool Other = !Same(T, gLive);
    if (Map && (Mode || Other)) _snwprintf_s(Out, N, _TRUNCATE, L"On leaving: restart on %s with new settings", gPend.Map);
    else if (Map) _snwprintf_s(Out, N, _TRUNCATE, L"On leaving: restart on %s", gPend.Map);
    else if (Mode) _snwprintf_s(Out, N, _TRUNCATE, L"On leaving: restart as %s", kModes[gPend.Mode].Label);
    else wcsncpy_s(Out, N, L"On leaving: restart with the new settings", _TRUNCATE);
}

// Extras and Mercy apply now (Power-ups only at a map load). Whatever the running game is: the extras stay in force.
void ApplyNowExtras(int Slot)
{
    void* GM = AuthGM(gWorld);
    if (!gLiveOk || !GM) return;
    ResolveOffsets();
    wchar_t Msg[96] = L"";
    if (kModes[gLive.Mode].Team && gPend.Mode == gLive.Mode && gPend.Mercy != gLive.Mercy && gPend.Mercy >= 0 && O_.Mercy > 0 && pIsChildOf(ClassOf(GM), pClsTeamGM()))
    {
        Set(GM, O_.Mercy, gPend.Mercy);
        gLive.Mercy = gPend.Mercy;
        UTSplit_Log(L"matchopts: now: MercyScore %d", gPend.Mercy);
        _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"Mercy rule: now");
    }
    FOpts T = gLive; CopyExtras(T, gPend); T.Powerups = gLive.Powerups;
    if (!Same(T, gLive))
    {
        for (int Row : kExtraRows)
        {
            wchar_t A[64], B[64]; ValueOf(Row, T, A, 64); ValueOf(Row, gLive, B, 64);
            if (_wcsicmp(A, B)) _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"%s %s: now", RowLabel(Row), A);
        }
        int Pu = gLive.Powerups;        // on exit only
        gForce = gLive;                 // the live URL rows (instagib / arena gate the spawn weapons)
        CopyExtras(gForce, T);
        gForce.Powerups = Pu;
        gForceOn = true;
        CopyExtras(gLive, T);
        gLive.Powerups = Pu;
        ApplyWorldExtras(L"now");
    }
    if (Msg[0] && Slot) UTSplit_Note(Slot, Msg, 2.5f);
}

void EnterPage()
{
    Scan();
    ResolveOffsets();
    gLiveOk = ReadLive(gLive);
    if (!gLiveOk)
    {
        wchar_t P[MAX_PATH * 2]; LastPath(P, _countof(P));
        if (!EnsureDir() || !LoadOpts(P, gLive, nullptr, 0)) BaseDefaults(gLive);
    }
    gEntry = gLive;
    gPend = gLive;
    gEditing = true;
    wchar_t U[640]; BuildUrl(gLive, NumLocalPlayers(), U, _countof(U));
    UTSplit_Log(L"matchopts: page entered; live (%s): %s", gLiveOk ? L"read from the game" : L"from matchopts.txt", U);
}

void BuildMatch(FUTSExtPage& P)
{
    if (!gEditing && !gTravelNow) EnterPage();
    const FMode& M = kModes[gPend.Mode];
    if (gSetName[0]) _snwprintf_s(P.Title, _countof(P.Title), _TRUNCATE, L"Match options - %s", gSetName);
    else wcscpy_s(P.Title, L"Match options");
    FUTSExtRow& L = AddRow(P, UTS_EXT_TEXT, R_Leave, L"");
    const bool Menu = !gLiveOk && Players_InMenuWorld();   // 0.0.0.12: edited from the main menu: the next match's options
    if (Menu)
    {
        wcscpy_s(L.Label, L"Not in a game: they apply to the next one.");
        wcscpy_s(P.Foot, L"Not in a game: they apply to the next one.");
    }
    else LeaveLine(L.Label, _countof(L.Label));
    AddRow(P, UTS_EXT_ACTION, R_Quick, L"Quick match (random map)",
           NumLocalPlayers() >= 2 ? L"A random small map of this game type, these settings; restarts now."
                                  : L"A random map of this game type with these settings; restarts now.");
    if (Menu) AddRow(P, UTS_EXT_ACTION, R_Restart, L"Start match", L"Starts a match now with these settings.");
    else AddRow(P, UTS_EXT_ACTION, R_Restart, L"Restart match", L"Starts the match again now with the settings shown (scores reset).");
    AddValueRow(P, R_Map, L"<> cycles maps for the game type, A shows the list.", nullptr, false, UTS_EXT_CHOICEMENU);
    AddValueRow(P, R_Mode, L"Time limit and goal go to its defaults.", nullptr, false);
    bool NowTG = gLiveOk && gPend.Mode == gLive.Mode && M.NowTimeGoal;
    AddValueRow(P, R_Time, M.CtfHalves ? L"Whole match (two halves)." : (M.NowTimeGoal ? L"Minutes." : L"Minutes per round."), nullptr, NowTG);
    AddValueRow(P, R_Goal, L"0 = none.", nullptr, NowTG);
    AddValueRow(P, R_Bots, L"Bots besides the players (Auto = UT fills the map).", nullptr, gLiveOk && gPend.Mode == gLive.Mode && gPend.Bots >= 0);
    AddValueRow(P, R_Skill, L"Bot difficulty; Mixed = a random level per bot.", nullptr, NowSkill());
    bool Live = gLiveOk && AuthGM(gWorld);
    const wchar_t* Gib = gPend.Instagib ? L"(instagib)" : nullptr;
    AddValueRow(P, R_Instagib, L"One-hit instagib rifles only.", gHaveInstagib ? nullptr : L"not installed", false);
    AddValueRow(P, R_Arena, L"Default, Random (a new one each match) or one weapon only.", Gib, false);
    AddValueRow(P, R_SpawnWeap, L"What everyone spawns with.", Gib ? Gib : (gPend.Arena ? L"(weapons row)" : (O_.DefInv > 0 ? nullptr : L"not available")), Live);
    AddValueRow(P, R_InfAmmo, L"Firing does not use ammo.", Gib ? L"On (instagib)" : (O_.AmmoLimited > 0 ? nullptr : L"not available"), Live);
    AddValueRow(P, R_Health, L"Health and max health at each spawn, bots too.", Gib ? L"(instagib)" : nullptr, Live);
    AddValueRow(P, R_SelfDmg, L"Your own weapons hurt you (rocket jumps stay).", gHookDmg ? nullptr : L"not available", Live);
    AddValueRow(P, R_FallDmg, L"Long falls hurt.", gHookDmg ? nullptr : L"not available", Live);
    AddValueRow(P, R_God, L"No damage for these local players.", O_.HurtsHealth > 0 ? nullptr : L"not available", Live);
    AddValueRow(P, R_ForceRespawn, L"Respawn without pressing fire.", nullptr, NowField());
    AddValueRow(P, R_RespawnWait, L"Seconds before you can respawn.", nullptr, NowField());
    AddValueRow(P, R_SpawnProt, L"No damage from others just after spawning.", O_.SpawnProt > 0 ? nullptr : L"not available", Live);
    AddValueRow(P, R_StartArmor, L"Spawn with armor (from the next spawn).", nullptr, NowField());
    AddValueRow(P, R_Powerups, L"UDamage, Berserk, Invisibility, Jump boots.", gHookRel ? nullptr : L"not available", false);
    AddValueRow(P, R_WStay, L"Weapon pickups stay for others.", O_.WStayOff > 0 ? nullptr : L"not available", Live);
    AddValueRow(P, R_Grav, L"Of the map's own gravity.", pSetGrav ? nullptr : L"not available", Live);
    AddValueRow(P, R_PSpeed, L"Run speed of everyone.", O_.SpeedPct > 0 ? nullptr : L"not available", Live);
    AddValueRow(P, R_Speed, L"Game speed mutator (everything).", nullptr, false);
    AddValueRow(P, R_BigHead, L"Big head mutator.", gHaveBigHead ? nullptr : L"not available", false);
    AddValueRow(P, R_Balance, L"Keep the teams even.", M.Team ? nullptr : L"team games only", NowTeam());
    AddValueRow(P, R_TeamDmg, L"Friendly fire.", M.Team ? nullptr : L"team games only", NowTeam());
    AddValueRow(P, R_Mercy, L"The match ends when a team leads by this much.", M.Team ? (O_.Mercy > 0 ? nullptr : L"not available") : L"team games only",
                Live && gPend.Mode == gLive.Mode);
    AddValueRow(P, R_Overtime, L"A tie at the time limit goes to sudden death.", O_.OvertimeOff > 0 ? nullptr : L"not available", Live);
    AddRow(P, UTS_EXT_ACTION, R_Reset, L"Reset to defaults", L"Every row to the game type's defaults; map and game type stay.");
    AddRow(P, UTS_EXT_SUBMENU, R_Select, L"Select match settings", L"Load a saved set; it applies when you leave.");
    AddRow(P, UTS_EXT_ACTION, R_Save, L"Save match settings...", L"Name these settings.");
    if (gNumSets) AddRow(P, UTS_EXT_SUBMENU, R_Delete, L"Delete match settings");
    else wcscpy_s(AddRow(P, UTS_EXT_DISABLED, R_Delete, L"Delete match settings").Reason, L"none saved");
}

void Build(int Slot, int Page, FUTSExtPage& P)
{
    (void)Slot;
    switch (Page)
    {
    case PG_MATCH: BuildMatch(P); break;
    case PG_MAPS:
    {
        _snwprintf_s(P.Title, _countof(P.Title), _TRUNCATE, L"Change map - %s", kModes[gPend.Mode].Label);
        // grouped under "Small maps" / "Medium maps" / "Large maps" / "Other maps" text rows (not selectable)
        const wchar_t* Maps[256]; int Cats[256];
        int N = ModeMaps(gPend.Mode, Maps, 256, Cats);
        int Last = -1, Shown = 0;
        for (int i = 0; i < N; ++i)
        {
            if (P.NumRows >= UTS_EXT_MAX_ROWS - 3) break;   // room for the "more" line and Back
            if (Cats[i] != Last)
            {
                int Cn = 0; for (int k = i; k < N && Cats[k] == Cats[i]; ++k) ++Cn;
                wchar_t H[48]; _snwprintf_s(H, _countof(H), _TRUNCATE, L"- %s (%d) -", kCatLabel[Cats[i]], Cn);
                AddRow(P, UTS_EXT_TEXT, R_Leave, H);
                Last = Cats[i];
            }
            FUTSExtRow& R = AddRow(P, UTS_EXT_ACTION, R_ListBase + i, Maps[i]);
            if (!_wcsicmp(Maps[i], gLive.Map)) wcsncat_s(R.Label, L" (now)", _TRUNCATE);
            else if (!_wcsicmp(Maps[i], gPend.Map)) wcsncat_s(R.Label, L" (next)", _TRUNCATE);
            ++Shown;
        }
        if (Shown < N)
        {
            wchar_t T[48]; _snwprintf_s(T, _countof(T), _TRUNCATE, L"%d more: <> on Change map", N - Shown);
            AddRow(P, UTS_EXT_TEXT, R_Leave, T);
        }
        if (!N) AddRow(P, UTS_EXT_TEXT, R_Leave, L"No maps found for this game type.");
        AddRow(P, UTS_EXT_ACTION, R_Back, L"Back");
        break;
    }
    case PG_SELECT:
    case PG_DELETE:
        wcscpy_s(P.Title, Page == PG_SELECT ? L"Select match settings" : L"Delete match settings");
        for (int i = 0; i < gNumSets; ++i)
        {
            FUTSExtRow& R = AddRow(P, Page == PG_SELECT ? UTS_EXT_ACTION : UTS_EXT_SUBMENU, R_ListBase + i, gSets[i].Name);
            if (!_wcsicmp(gSets[i].Name, gSetName)) wcsncat_s(R.Label, L" (active)", _TRUNCATE);
        }
        if (!gNumSets) AddRow(P, UTS_EXT_TEXT, R_Leave, L"No saved match settings.");
        AddRow(P, UTS_EXT_ACTION, R_Back, L"Back");
        break;
    case PG_DELCONFIRM:
    {
        const wchar_t* Nm = gDelKey;
        for (int i = 0; i < gNumSets; ++i) if (!_wcsicmp(gSets[i].Key, gDelKey)) Nm = gSets[i].Name;
        _snwprintf_s(P.Title, _countof(P.Title), _TRUNCATE, L"Delete %s?", Nm);
        AddRow(P, UTS_EXT_TEXT, R_Leave, L"The saved match settings are gone for good.");
        AddRow(P, UTS_EXT_ACTION, R_Cancel, L"Cancel");
        AddRow(P, UTS_EXT_ACTION, R_DelYes, L"Delete");
        break;
    }
    }
}

void LogPend(const wchar_t* What)
{
    wchar_t U[640]; BuildUrl(gPend, NumLocalPlayers(), U, _countof(U));
    UTSplit_Log(L"matchopts: %s: pending %s", What, U);
}

void SetMode(int Mode)
{
    gPend.Mode = Mode;
    ModeDefaults(Mode, gPend);   // time limit / goal etc. of the new game type
    if (!MapFits(gPend.Map, Mode))
    {
        const wchar_t* Maps[256]; int N = ModeMaps(Mode, Maps, 256);
        if (MapFits(gLive.Map, Mode)) wcscpy_s(gPend.Map, gLive.Map);
        else if (N) wcsncpy_s(gPend.Map, Maps[0], _TRUNCATE);
    }
}

void Change(int Slot, int Page, int Row, int Dir)
{
    if (Page != PG_MATCH) return;
    FOpts& O = gPend;
    switch (Row)
    {
    case R_Map:
    {
        const wchar_t* Maps[256]; int N = ModeMaps(O.Mode, Maps, 256);
        if (!N) break;
        int Cur = -1;
        for (int i = 0; i < N; ++i) if (!_wcsicmp(Maps[i], O.Map)) Cur = i;
        Cur = Cur < 0 ? 0 : (Cur + Dir + N) % N;
        wcsncpy_s(O.Map, Maps[Cur], _TRUNCATE);
        break;
    }
    case R_Mode: SetMode((O.Mode + Dir + NUM_MODES) % NUM_MODES); break;
    case R_Time: O.Time = Step(LIST(kTimes), O.Time, Dir); break;
    case R_Goal: O.Goal = Step(LIST(kGoals), O.Goal, Dir); break;
    case R_Bots: O.Bots = Step(LIST(kBots), O.Bots, Dir); break;
    case R_Skill: O.Skill = (O.Skill + Dir + 9) % 9; break;   // 0.0.0.20: ... Godlike, Mixed
    case R_ForceRespawn: O.ForceRespawn ^= 1; break;
    case R_RespawnWait: O.RespawnWait = Step(LIST(kWaits), O.RespawnWait, Dir); break;
    case R_StartArmor: O.StartArmor ^= 1; break;
    case R_Balance: O.Balance ^= 1; break;
    case R_TeamDmg: O.TeamDmg = Step(LIST(kTeamDmg), O.TeamDmg, Dir); break;
    case R_Instagib: O.Instagib ^= 1; break;
    case R_Arena:
        for (int k = 0; k <= NUM_WEAPONS; ++k)   // Off, then the weapons this build has
        {
            O.Arena = (O.Arena + Dir + NUM_WEAPONS + 1) % (NUM_WEAPONS + 1);
            if (O.Arena == 0 || kWeapons[O.Arena - 1].Have) break;
        }
        break;
    case R_Speed: O.Speed = Step(LIST(kSpeeds), O.Speed, Dir); break;
    case R_BigHead: O.BigHead ^= 1; break;
    case R_SpawnWeap: O.SpawnWeap ^= 1; break;
    case R_InfAmmo: O.InfAmmo ^= 1; break;
    case R_SelfDmg: O.SelfDmg ^= 1; break;
    case R_FallDmg: O.FallDmg ^= 1; break;
    case R_God: O.God = (O.God + Dir + 6) % 6; break;
    case R_Health: O.Health = Step(LIST(kHealth), O.Health, Dir); break;
    case R_Grav: O.Grav = (O.Grav + Dir + 4) % 4; break;
    case R_Powerups: O.Powerups ^= 1; break;
    case R_PSpeed: O.PSpeed = Step(LIST(kPSpeed), O.PSpeed, Dir); break;
    case R_SpawnProt: O.SpawnProt = Step(LIST(kSpawnProt), O.SpawnProt, Dir); break;
    case R_WStay: O.WStay = Step(LIST(kTri), O.WStay, Dir); break;
    case R_Overtime: O.Overtime = Step(LIST(kTri), O.Overtime, Dir); break;
    case R_Mercy: O.Mercy = Step(LIST(kMercy), O.Mercy, Dir); break;
    default: return;
    }
    wchar_t V[64]; ValueOf(Row, O, V, 64);
    UTSplit_Log(L"matchopts: P%d %s = %s", Slot, RowLabel(Row), V);
    ApplyNow(Slot);
    ApplyNowExtras(Slot);
}

void Accept(int Slot, int Page, int Row)
{
    wchar_t Msg[96];
    switch (Page)
    {
    case PG_MATCH:
        switch (Row)
        {
        case R_Quick:
        {
            wchar_t M[64]; int Cat = 0;
            if (!PickRandomMap(gPend.Mode, NumLocalPlayers() >= 2, gLive.Map, M, _countof(M), &Cat))
            {
                UTSplit_Note(Slot, L"No maps found for this game type", 3.f);
                break;
            }
            wcscpy_s(gPend.Map, M);
            gEditing = false;
            QueueTravel(L"Quick match (page)");
            _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"Quick match: %s", M);
            UTSplit_Note(Slot, Msg, 3.f);
            break;
        }
        case R_Restart:
        {
            const bool Menu = !gLiveOk && Players_InMenuWorld();
            gEditing = false;
            QueueTravel(Menu ? L"Start match (main menu, Match options)" : L"Restart match");
            UTSplit_Note(Slot, Menu ? L"Starting the match" : L"Restarting the match", 3.f);
            break;
        }
        case R_Map:
        {
            // preselect the pending map: its row = its index + the headers above it
            const wchar_t* Maps[256]; int Cats[256]; int N = ModeMaps(gPend.Mode, Maps, 256, Cats), Sel = 1, Hdr = 0;
            for (int i = 0; i < N; ++i)
            {
                if (!i || Cats[i] != Cats[i - 1]) ++Hdr;
                if (!_wcsicmp(Maps[i], gPend.Map)) { Sel = i + Hdr; break; }
            }
            if (Sel >= UTS_EXT_MAX_ROWS - 3) Sel = 1;
            UTSplit_OverlayPush(Slot, PG_MAPS, Sel);
            break;
        }
        case R_Reset:
        {
            FOpts D; BaseDefaults(D);
            wcscpy_s(D.Map, gPend.Map); D.Mode = gPend.Mode;
            ModeDefaults(D.Mode, D);
            gPend = D;
            gSetName[0] = 0;
            LogPend(L"reset to defaults");
            ApplyNow(0);
            ApplyNowExtras(0);
            UTSplit_Note(Slot, L"Match options reset to defaults (map and game type stay)", 3.f);
            break;
        }
        case R_Select: RefreshSets(); UTSplit_OverlayPush(Slot, PG_SELECT, 0); break;
        case R_Delete: RefreshSets(); UTSplit_OverlayPush(Slot, PG_DELETE, 0); break;
        case R_Save: UTSplit_OverlayKeyboard(Slot, L"Save match settings: name"); break;
        }
        break;
    case PG_MAPS:
        if (Row >= R_ListBase)
        {
            const wchar_t* Maps[256]; int N = ModeMaps(gPend.Mode, Maps, 256);
            if (Row - R_ListBase < N) wcsncpy_s(gPend.Map, Maps[Row - R_ListBase], _TRUNCATE);
            UTSplit_Log(L"matchopts: P%d map = %s", Slot, gPend.Map);
        }
        UTSplit_OverlayPop(Slot);
        break;
    case PG_SELECT:
        if (Row >= R_ListBase && Row - R_ListBase < gNumSets)
        {
            FSet& S = gSets[Row - R_ListBase];
            wchar_t P[MAX_PATH * 2]; SetPath(S.Key, P, _countof(P));
            FOpts O; wchar_t Nm[64];
            if (LoadOpts(P, O, Nm, _countof(Nm)))
            {
                gPend = O;
                wcsncpy_s(gSetName, S.Name, _TRUNCATE);
                LogPend(L"loaded set");
                ApplyNow(0);
                ApplyNowExtras(0);
                _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"Loaded %s: applies when you leave", S.Name);
                UTSplit_Note(Slot, Msg, 3.f);
            }
            else UTSplit_Note(Slot, L"Could not read that set", 3.f);
        }
        UTSplit_OverlayPop(Slot);
        break;
    case PG_DELETE:
        if (Row >= R_ListBase && Row - R_ListBase < gNumSets)
        {
            wcscpy_s(gDelKey, gSets[Row - R_ListBase].Key);
            UTSplit_OverlayPush(Slot, PG_DELCONFIRM, 1);   // "Cancel" preselected
        }
        else UTSplit_OverlayPop(Slot);
        break;
    case PG_DELCONFIRM:
        if (Row == R_DelYes)
        {
            wchar_t P[MAX_PATH * 2]; SetPath(gDelKey, P, _countof(P));
            const wchar_t* Nm = gDelKey;
            for (int i = 0; i < gNumSets; ++i) if (!_wcsicmp(gSets[i].Key, gDelKey)) Nm = gSets[i].Name;
            bool Ok = DeleteFileW(P) != 0;
            _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, Ok ? L"%s deleted" : L"Could not delete %s", Nm);
            UTSplit_Log(L"matchopts: delete set %s -> %d", P, Ok ? 1 : 0);
            if (Ok && !_wcsicmp(Nm, gSetName)) gSetName[0] = 0;
            UTSplit_Note(Slot, Msg, 3.f);
            RefreshSets();
            UTSplit_OverlayPop(Slot);   // confirm
            UTSplit_OverlayPop(Slot);   // list
        }
        else UTSplit_OverlayPop(Slot);
        break;
    }
}

bool KbDone(int Slot, int Page, const wchar_t* Text)
{
    (void)Page;
    wchar_t Name[24], Key[24], P[MAX_PATH * 2], Msg[96];
    if (!CleanName(Text, Name, Key)) { UTSplit_Note(Slot, L"Type a name (letters, digits, - _)", 3.f); return false; }
    if (!EnsureDir()) { UTSplit_Note(Slot, L"Could not save", 3.f); return true; }
    SetPath(Key, P, _countof(P));
    bool Existed = GetFileAttributesW(P) != INVALID_FILE_ATTRIBUTES;
    if (!SaveOpts(P, gPend, Name)) { UTSplit_Note(Slot, L"Could not save", 3.f); return true; }
    wcscpy_s(gSetName, Name);
    RefreshSets();
    UTSplit_Log(L"matchopts: saved set \"%s\" -> %s%s", Name, P, Existed ? L" (replaced)" : L"");
    _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, Existed ? L"Saved %s (replaced)" : L"Saved %s", Name);
    UTSplit_Note(Slot, Msg, 3.f);
    return true;
}

void Left(int Slot, int Page)
{
    if (Page != PG_MATCH || !gEditing) return;
    gEditing = false;
    if (gLiveOk && !Same(gPend, gLive))
    {
        QueueTravel(L"page left with changes");
        UTSplit_Note(Slot, L"Restarting with the new match options", 3.f);
    }
    else
    {
        if (!Same(gPend, gEntry)) SaveLast(gPend);   // "now" rows changed: remember them
        UTSplit_Log(L"matchopts: page left; nothing to restart");
    }
}

const wchar_t* EntryReason(int Slot)
{
    if (Slot != 1) return L"host only";
    if (!gReady) return L"not available";
    int NM = gWorld ? (pGetNetMode(gWorld) & 0xFF) : -1;
    if (NM == 3 /*NM_Client*/) return L"host only";   // M3: on a LAN client the server owns the match
    if (!gWorld || !pGetAuthGM(gWorld)) return L"not in a match";
    if (NM != 0 /*NM_Standalone*/ && NM != 2 /*NM_ListenServer: the host edits its own server*/) return L"local games only";
    return nullptr;
}
} // namespace

// ---------------------------------------------------------------------------
void MatchOpts_Init()
{
    const wchar_t* Core = L"UE4-Core-Win64-Shipping.dll";
    const wchar_t* CUO = L"UE4-CoreUObject-Win64-Shipping.dll";
    const wchar_t* Eng = L"UE4-Engine-Win64-Shipping.dll";
    const wchar_t* UT = L"UE4-UnrealTournament-Win64-Shipping.dll";
    PPO_t PPORemain = nullptr;
    bool Ok = true;
    Ok &= Res(pFNameCtor, Core, "??0FName@@QEAA@PEB_WW4EFindName@@@Z");
    Ok &= Res(pFNameToString, Core, "?ToString@FName@@QEBAXAEAVFString@@@Z");
    Ok &= Res(pFree, Core, "?Free@FMemory@@SAXPEAX@Z");
    Ok &= Res(pFindProp, CUO, "?FindPropertyByName@UStruct@@QEBAPEAVUProperty@@VFName@@@Z");
    Ok &= Res(pPropOffset, CUO, "?GetOffset_ForInternal@UProperty@@QEBAHXZ");
    Ok &= Res(pIsChildOf, CUO, "?IsChildOf@UStruct@@QEBA_NPEBV1@@Z");
    Ok &= Res(pGetCDO, CUO, "?GetDefaultObject@UClass@@QEAAPEAVUObject@@_N@Z");
    Ok &= Res(pClsWorld, Eng, "?StaticClass@UWorld@@SAPEAVUClass@@XZ");
    Ok &= Res(pGetAuthGM, Eng, "?GetAuthGameMode@UWorld@@QEBAPEAVAGameModeBase@@XZ");
    Ok &= Res(pGetGS, Eng, "?GetGameState@UWorld@@QEBAPEAVAGameStateBase@@XZ");
    Ok &= Res(pGetMapName, Eng, "?GetMapName@UWorld@@QEBA?BVFString@@XZ");
    Ok &= Res(pGetNetMode, Eng, "?GetNetMode@UWorld@@QEBA?AW4ENetMode@@XZ");
    Ok &= Res(pFindLP, Eng, "?FindLocalPlayerFromControllerId@UGameInstance@@QEBAPEAVULocalPlayer@@H@Z");
    Ok &= Res(pGetAllAssetData, UT, "?GetAllAssetData@@YAXPEAVUClass@@AEAV?$TArray@VFAssetData@@VFDefaultAllocator@@@@_N@Z");
    Ok &= Res(pGetAllBlueprintAssetData, UT, "?GetAllBlueprintAssetData@@YAXPEAVUClass@@AEAV?$TArray@VFAssetData@@VFDefaultAllocator@@@@_N@Z");
    Ok &= Res(pClsUTGM, UT, "?StaticClass@AUTGameMode@@SAPEAVUClass@@XZ");
    Ok &= Res(pClsTeamGM, UT, "?StaticClass@AUTTeamGameMode@@SAPEAVUClass@@XZ");
    Ok &= Res(pClsUTGS, UT, "?StaticClass@AUTGameState@@SAPEAVUClass@@XZ");
    Ok &= Res(pClsMutator, UT, "?StaticClass@AUTMutator@@SAPEAVUClass@@XZ");
    Ok &= Res(pClsArena, UT, "?StaticClass@AUTMutator_WeaponArena@@SAPEAVUClass@@XZ");
    Ok &= Res(pClsSpeed, UT, "?StaticClass@AUTMutator_GameSpeed@@SAPEAVUClass@@XZ");
    Ok &= Res(pClsWeapon, UT, "?StaticClass@AUTWeapon@@SAPEAVUClass@@XZ");
    Ok &= Res(pIsInProgress, UT, "?IsMatchInProgress@AUTGameState@@UEBA_NXZ");
    for (int i = 0; i < NUM_MODES; ++i) Ok &= Res(kModes[i].Cls, UT, kModes[i].Static);
    // "now" setters: optional (missing = the row is on exit)
    Res(pSetTimeLimit, UT, "?SetTimeLimit@AUTGameState@@UEAAXH@Z");
    Res(pSetGoalScore, UT, "?SetGoalScore@AUTGameState@@UEAAXH@Z");
    Res(pSetRemainingTime, UT, "?SetRemainingTime@AUTGameState@@UEAAXH@Z");
    Res(pSetBotCount, UT, "?SetBotCount@AUTGameMode@@UEAAXE@Z");
    Res(pInitSkill, UT, "?InitializeSkill@AUTBot@@UEAAXM@Z");                // 0.0.0.20 Bot skill now (only AUTBot implements it)
    Res(pClsBot, UT, "?StaticClass@AUTBot@@SAPEAVUClass@@XZ");
    Res(pClsUTPS, UT, "?StaticClass@AUTPlayerState@@SAPEAVUClass@@XZ");
    Res(pGSSetRespawnWait, UT, "?SetRespawnWaitTime@AUTGameState@@UEAAXM@Z");
    if (!pClsBot) pInitSkill = nullptr;
    if (Res(PPORemain, UT, "?__PPO__RemainingTime@AUTGameState@@SAIXZ")) gOffRemaining = PPORemain();
    if (!pSetRemainingTime || !pSetGoalScore) pSetTimeLimit = nullptr;
    // 0.0.0.10 parity rows: optional (missing = that row greyed "not available")
    Res(pLoadClass, CUO, "?StaticLoadClass@@YAPEAVUClass@@PEAV1@PEAVUObject@@PEB_W2IPEAVUPackageMap@@@Z");
    Res(pRealloc, Core, "?Realloc@FMemory@@SAPEAXPEAX_KI@Z");
    Res(pGetPawn, Eng, "?GetPawn@AController@@QEBAPEAVAPawn@@XZ");
    Res(pGetWS, Eng, "?GetWorldSettings@UWorld@@QEBAPEAVAWorldSettings@@_N0@Z");
    Res(pGetGravZ, Eng, "?GetGravityZ@AWorldSettings@@UEBAMXZ");
    Res(pSetGrav, UT, "?SetWorldGravity@AUTGameMode@@QEAAXM@Z");
    Res(pClsChar, UT, "?StaticClass@AUTCharacter@@SAPEAVUClass@@XZ");
    Res(pClsPickupInv, UT, "?StaticClass@AUTPickupInventory@@SAPEAVUClass@@XZ");
    Res(pClsTimedPU, UT, "?StaticClass@AUTTimedPowerup@@SAPEAVUClass@@XZ");
    Res(pClsJumpBoots, UT, "?StaticClass@AUTJumpBoots@@SAPEAVUClass@@XZ");
    Res(pClsFell, UT, "?StaticClass@UUTDmgType_Fell@@SAPEAVUClass@@XZ");
    Res(pModDmgTarget, UT, "?ModifyDamage_Implementation@AUTGameMode@@UEAA_NAEAHAEAUFVector@@PEAVAPawn@@PEAVAController@@AEBUFHitResult@@PEAVAActor@@V?$TSubclassOf@VUDamageType@@@@@Z");
    Res(pRelTarget, UT, "?CheckRelevance_Implementation@AUTGameMode@@UEAA_NPEAVAActor@@@Z");
    if (!pGetWS || !pGetGravZ) pSetGrav = nullptr;
    if (!pClsChar || !pGetPawn) pClsChar = nullptr;
    gReady = Ok;
    EnsureDir();
    RefreshSets();
    {
        const wchar_t* CL = GetCommandLineW();
        const wchar_t* Q = CL ? wcsstr(CL, L"-utsplit_quick=") : nullptr;
        gQuickArmed = Q ? _wtoi(Q + 15) : 0;
        if (gQuickArmed && wcsstr(CL, L"-utsplit_map=")) { UTSplit_Log(L"matchopts: -utsplit_quick ignored (-utsplit_map given)"); gQuickArmed = 0; }
    }
    UTSplit_Log(L"matchopts: %s (%d modes, %d saved sets, dir %s; now setters: time %p goal %p bots %p; quick %d)", Ok ? L"ready" : L"OFF (missing exports)",
                NUM_MODES, gNumSets, gDir, pSetTimeLimit, pSetGoalScore, pSetBotCount, gQuickArmed);
    if (!Ok) return;
    FUTSExtProvider P = {};
    P.FirstPage = UTS_PAGE_MATCH; P.LastPage = PG_LAST;
    P.Build = Build; P.Change = Change; P.Accept = Accept; P.Left = Left; P.KbDone = KbDone; P.EntryReason = EntryReason;
    UTSplit_OverlayAddProvider(P);
}

int MatchOpts_PrepareHooks(funchook* Hooks)
{
    if (!gReady || !Hooks) return -1;
    int R = 0;
    if (pModDmgTarget)
    {
        pOrigModDmg = pModDmgTarget;
        int E = funchook_prepare(Hooks, (void**)&pOrigModDmg, (void*)&HookModDmg);
        gHookDmg = E == 0; R |= E;
    }
    if (pRelTarget && pClsPickupInv && pClsTimedPU)
    {
        pOrigRel = pRelTarget;
        int E = funchook_prepare(Hooks, (void**)&pOrigRel, (void*)&HookRelevance);
        gHookRel = E == 0; R |= E;
    }
    UTSplit_Log(L"matchopts: hooks prepared: ModifyDamage %d, CheckRelevance %d", gHookDmg ? 1 : 0, gHookRel ? 1 : 0);
    return R;
}

// Quick match: random map of the game type, the current options (the running game's, else matchopts.txt, else
// defaults), restart at once. Slot 0 = console / switch.
bool MatchOpts_Quick(int Slot)
{
    if (!gReady || gTravelNow) return false;
    Scan();
    ResolveOffsets();
    const int AsSlot = (Slot && Slot == Players_HostSlot()) ? 1 : Slot;   // 0.0.0.11: the "(host)" pad player acts for P1
    if (Slot && EntryReason(AsSlot)) { UTSplit_Note(Slot, EntryReason(AsSlot), 2.5f); return false; }
    int NM = gWorld ? (pGetNetMode(gWorld) & 0xFF) : -1;
    if (NM == 3) { UTSplit_Log(L"matchopts: quick match: host only (LAN client)"); return false; }
    FOpts O;
    bool InMatch = ReadLive(O);
    const wchar_t* From = L"the running game";
    if (!InMatch)
    {
        wchar_t P[MAX_PATH * 2]; LastPath(P, _countof(P));
        From = L"matchopts.txt";
        if (!EnsureDir() || !LoadOpts(P, O, nullptr, 0)) { BaseDefaults(O); From = L"defaults"; }
    }
    if (gEditing) { O = gPend; From = L"the page"; }
    bool PreferSmall = NumLocalPlayers() >= 2 || !InMatch;
    wchar_t M[64]; int Cat = 0;
    if (!PickRandomMap(O.Mode, PreferSmall, InMatch ? O.Map : nullptr, M, _countof(M), &Cat))
    {
        UTSplit_Log(L"matchopts: quick match: no %s maps", kModes[O.Mode].Label);
        if (Slot) UTSplit_Note(Slot, L"No maps found for this game type", 3.f);
        return false;
    }
    wcscpy_s(O.Map, M);
    gEditing = false;
    gPend = O;
    if (!gLiveOk) gLive = O;
    wchar_t Why[96]; _snwprintf_s(Why, _countof(Why), _TRUNCATE, L"Quick match (%s, options from %s)", Slot ? L"pause menu" : L"console", From);
    QueueTravel(Why);
    if (Slot) { wchar_t N[96]; _snwprintf_s(N, _countof(N), _TRUNCATE, L"Quick match: %s", M); UTSplit_Note(Slot, N, 3.f); }
    return true;
}
const wchar_t* MatchOpts_QuickReason(int Slot) { return gReady ? EntryReason(Slot) : L"not available"; }

// 0.0.0.12: the options "Start match" uses at the main menu: the page's pending set while it is open, else matchopts.txt
// (last used / last edited), else defaults. The map must fit the game type.
static void PendingForStart(FOpts& O, const wchar_t** From)
{
    if (gEditing) { O = gPend; *From = L"the page"; return; }
    if (!gNextValid)
    {
        wchar_t P[MAX_PATH * 2]; LastPath(P, _countof(P));
        if (!EnsureDir() || !LoadOpts(P, gNext, nullptr, 0)) BaseDefaults(gNext);
        gNextValid = true;
    }
    O = gNext;
    *From = L"matchopts.txt";
}

void MatchOpts_PendingText(wchar_t* Out, size_t Count)
{
    if (!Out || !Count) return;
    Out[0] = 0;
    if (!gReady) return;
    FOpts O; const wchar_t* From;
    PendingForStart(O, &From);
    _snwprintf_s(Out, Count, _TRUNCATE, L"%s, %s", O.Map, kModes[O.Mode].Label);
}

bool MatchOpts_StartPending(int Slot)
{
    if (!gReady || gTravelNow) return false;
    Scan();
    ResolveOffsets();
    if (const wchar_t* Why = EntryReason(1)) { if (Slot) UTSplit_Note(Slot, Why, 2.5f); return false; }
    FOpts O; const wchar_t* From;
    PendingForStart(O, &From);
    if (!MapFits(O.Map, O.Mode))
    {
        const wchar_t* Maps[256]; int N = ModeMaps(O.Mode, Maps, 256);
        UTSplit_Log(L"matchopts: start match: %s is not a %s map; using %s", O.Map, kModes[O.Mode].Label, N ? Maps[0] : L"(none)");
        if (!N) { if (Slot) UTSplit_Note(Slot, L"No maps found for this game type", 3.f); return false; }
        wcsncpy_s(O.Map, Maps[0], _TRUNCATE);
    }
    gEditing = false;
    gPend = O;
    if (!gLiveOk) gLive = O;
    wchar_t Why[96]; _snwprintf_s(Why, _countof(Why), _TRUNCATE, L"Start match (main menu, options from %s)", From);
    QueueTravel(Why);
    if (Slot) { wchar_t N[96]; _snwprintf_s(N, _countof(N), _TRUNCATE, L"Starting %s", O.Map); UTSplit_Note(Slot, N, 3.f); }
    return true;
}

void MatchOpts_Tick(void* GameInstance, void* World)
{
    gGI = GameInstance;
    if (World != gWorld)
    {
        gWorld = World;
        gQuickTicks = 0;
        if (gEditing) { gEditing = false; UTSplit_Log(L"matchopts: world changed while editing: edits dropped"); }
    }
    if (!gReady || !World) return;
    if (!O_.Tried) ResolveOffsets();   // first tick (classes registered); the hooks need the offsets before the first match
    // 0.0.0.11: back in the main menu (not on the way of our own travel) the extras stop: a match started later from UT's
    // own UI (Instant Action, Create game) is vanilla again. They persist across our travels and UT's own map changes.
    if (World != gMenuSeenWorld && Players_InMenuWorld() && !LiveGM())
    {
        gMenuSeenWorld = World;
        gLiveOk = false;   // 0.0.0.12 review: no live match here; the main-menu page uses the next match's options
        if (gForceKeepMenu) gForceKeepMenu = false;
        else if (!gTravelNow && !gPostTravel)
        {
            if (gForceOn) { gForceOn = false; UTSplit_Log(L"matchopts: main menu: extras no longer in force (a match from UT's own menu is vanilla)"); }
            if (gMixedOn) { gMixedOn = false; UTSplit_Log(L"matchopts: main menu: Bot skill Mixed no longer in force"); }
        }
    }
    if (gTravelNow)
    {
        gTravelNow = false;
        UTSplit_OverlayClose(1);   // P1's menu (the pause page we came back to) closes before the travel
        gPostWorld = World;
        if (Net_IsListen()) Net_ServerTravel(gTravelUrl + 5);   // M3: "open " dropped; clients travel with the host
        else UTSplit_EngineExec(gTravelUrl);
        return;
    }
    // -utsplit_quick=1: from the main menu, once, ~2 s after it is up
    if (gQuickArmed && Players_InMenuWorld() && ++gQuickTicks > 120)
    {
        gQuickArmed = 0;
        UTSplit_Log(L"matchopts: -utsplit_quick: quick match from the main menu");
        MatchOpts_Quick(0);
        return;
    }
    // After our travel: fields UT has no URL option for, on the first match world with a game mode.
    if (gPostTravel && World != gPostWorld)
    {
        void* GM = pGetAuthGM(World);
        if (GM && pIsChildOf(ClassOf(GM), pClsUTGM()))
        {
            gPostTravel = false;
            ResolveOffsets();
            if (pIsChildOf(ClassOf(GM), pClsTeamGM()) && O_.TeamDmg > 0)
            {
                float Pct = gPostTeamDmg / 100.f;
                Set(GM, O_.TeamDmg, Pct);
                UTSplit_Log(L"matchopts: after travel: TeamDamagePct = %.2f", Pct);
            }
            wchar_t CN[64]; ObjName(ClassOf(GM), CN, _countof(CN));
            FStr S = {}; pGetMapName(World, &S);
            UTSplit_Log(L"matchopts: after travel: new match %s on %s", CN, (S.Data && S.Num) ? S.Data : L"?");
            if (S.Data) pFree(S.Data);
        }
    }
    // Extras: once per match world (also UT's own map changes), then the pawn rows every tick.
    if (gForceOn && gW.World != World && AuthGM(World) && pGetGS(World)) ApplyWorldExtras(L"new match world");
    TickPawnExtras();
    TickMixedBots();
}

bool MatchOpts_Exec(const wchar_t* Rest)
{
    if (!_wcsnicmp(Rest, L"quick", 5) && (!Rest[5] || Rest[5] == L' '))
    {
        if (!MatchOpts_Quick(0)) UTSplit_Log(L"matchopts: utsplit.quick: not started");
        return true;
    }
    if (_wcsnicmp(Rest, L"mo", 2) || (Rest[2] && Rest[2] != L' ')) return false;
    const wchar_t* A = Rest + 2;
    while (*A == L' ') ++A;
    if (!gReady) { UTSplit_Log(L"matchopts: off"); return true; }
    if (!_wcsnicmp(A, L"maps", 4)) { gScanned = false; gNumMaps = 0; Scan(); return true; }
    if (!_wcsnicmp(A, L"extras", 6)) { ResolveOffsets(); LogWorldExtras(L"console"); return true; }
    if (!_wcsnicmp(A, L"bots", 4))   // 0.0.0.20 test hook: every bot's Skill
    {
        ResolveOffsets();
        void* GM = LiveGM();
        float Diff = -1.f; Get(GM, O_.Difficulty, Diff);
        ScanBots(GM);
        UTSplit_Log(L"matchopts: bots: GameDifficulty %.2f, Mixed %s, %d bot(s)", Diff, gMixedOn ? L"on" : L"off", gNumBots);
        for (int i = 0; i < gNumBots; ++i)
        {
            float Sk = 0.f; Get(gBots[i].Ctrl, O_.BotSkill, Sk);
            wchar_t N[64]; BotName(BotPS(gBots[i].Ctrl), gBots[i].Ctrl, N, _countof(N));
            UTSplit_Log(L"matchopts: bots: %s Skill %.2f (adjust %+.2f, mixed level %d)", N, Sk, gBots[i].Adj, gBots[i].Mixed);
        }
        return true;
    }
    if (!_wcsnicmp(A, L"pawns", 5))   // test hook: the local players' pawn fields
    {
        ResolveOffsets();
        for (int Slot = 1; Slot <= 4; ++Slot)
        {
            void* LP = Players_SlotLP(Slot);
            void* PC = LP ? *(void**)((uint8_t*)LP + 0x30) : nullptr;
            void* Pawn = (PC && pGetPawn) ? pGetPawn(PC) : nullptr;
            if (!Pawn || !IsA(Pawn, pClsChar)) { if (LP) UTSplit_Log(L"matchopts: pawns: P%d no pawn", Slot); continue; }
            int H = 0, HM = 0; uint8_t Hurts = 0; float Sp = 0;
            Get(Pawn, O_.Health, H); Get(Pawn, O_.HealthMax, HM); Get(Pawn, O_.HurtsHealth, Hurts); Get(Pawn, O_.SpeedPct, Sp);
            UTSplit_Log(L"matchopts: pawns: P%d pawn %p Health %d HealthMax %d bDamageHurtsHealth %d MaxSpeedPctModifier %.2f", Slot, Pawn, H, HM, Hurts, Sp);
        }
        return true;
    }
    // test hooks for the page's apply path: "set <key> <value>" (matchopts.txt keys) = a page edit of that row + leave;
    // "saveset <name>" / "loadset <name>" = Save match settings... / Select match settings
    if (!_wcsnicmp(A, L"set ", 4) || !_wcsnicmp(A, L"saveset ", 8) || !_wcsnicmp(A, L"loadset ", 8))
    {
        if (!gEditing) EnterPage();
        if (!_wcsnicmp(A, L"set ", 4))
        {
            wchar_t K[32] = L"", V[64] = L"";
            int GM = -1;
            if (swscanf_s(A + 4, L"%31s %63s", K, (unsigned)_countof(K), V, (unsigned)_countof(V)) == 2 && !_wcsicmp(K, L"game") &&
                (GM = ModeByClassName(V)) >= 0)
            {
                SetMode(GM);   // as the Game type row: defaults of the mode, a map that fits
                UTSplit_Log(L"matchopts: console set game = %s (map %s)", kModes[GM].Label, gPend.Map);
            }
            else if (K[0] && V[0] && ParseKV(gPend, K, V))
            {
                UTSplit_Log(L"matchopts: console set %s = %s", K, V);
                ApplyNow(1); ApplyNowExtras(1);
            }
            else UTSplit_Log(L"matchopts: console set: bad \"%s\"", A + 4);
        }
        else if (!_wcsnicmp(A, L"saveset ", 8)) KbDone(1, PG_MATCH, A + 8);
        else
        {
            RefreshSets();
            int Hit = -1;
            for (int i = 0; i < gNumSets; ++i) if (!_wcsicmp(gSets[i].Name, A + 8) || !_wcsicmp(gSets[i].Key, A + 8)) Hit = i;
            if (Hit < 0) UTSplit_Log(L"matchopts: loadset: no set \"%s\"", A + 8);
            else
            {
                UTSplit_OverlayPush(1, PG_SELECT, 0);   // Accept pops it again
                Accept(1, PG_SELECT, R_ListBase + Hit);
            }
        }
        Left(1, PG_MATCH);   // leaving the page: one travel if an on-exit row changed
        return true;
    }
    if (!_wcsnicmp(A, L"travel", 6))   // M3 test hook: restart the live match through the apply path (open / listen ServerTravel)
    {
        FOpts Live;
        if (gEditing || !ReadLive(Live)) { UTSplit_Log(L"matchopts: travel: %s", gEditing ? L"page open" : L"no game mode"); return true; }
        gPend = Live;
        QueueTravel(L"console utsplit.mo travel");
        return true;
    }
    FOpts L; bool Ok = ReadLive(L);
    wchar_t U[640];
    if (Ok) { BuildUrl(L, NumLocalPlayers(), U, _countof(U)); UTSplit_Log(L"matchopts: live: %s", U); }
    else UTSplit_Log(L"matchopts: live: no game mode");
    BuildUrl(gPend, NumLocalPlayers(), U, _countof(U));
    UTSplit_Log(L"matchopts: pending%s: %s (set \"%s\", %d saved sets)", gEditing ? L" (editing)" : L"", U, gSetName, gNumSets);
    return true;
}

bool MatchOpts_LastUrl(wchar_t* Out, size_t Count)
{
    if (!EnsureDir()) return false;
    wchar_t P[MAX_PATH * 2]; LastPath(P, _countof(P));
    FOpts O;
    if (!LoadOpts(P, O, nullptr, 0)) { UTSplit_Log(L"matchopts: -utsplit_map=last: no %s", P); return false; }
    PickArena(O);
    gForce = O; gForceOn = true;   // the extras of the last used options go with it
    gMixedOn = O.Skill == SKILL_MIXED;
    gForceKeepMenu = true;         // ... through the main menu this launch passes on the way
    BuildUrl(O, 1, Out, Count);
    UTSplit_Log(L"matchopts: -utsplit_map=last -> %s", Out);
    return true;
}
