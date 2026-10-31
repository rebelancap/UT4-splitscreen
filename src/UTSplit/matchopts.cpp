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

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include <share.h>

#include "overlay.h"
#include "players.h"
#include "matchopts.h"
#include "net.h"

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

FNameCtor_t pFNameCtor; FNameToString_t pFNameToString; Free_t pFree;
FindProp_t pFindProp; PropOffset_t pPropOffset; IsChildOf_t pIsChildOf; GetCDO_t pGetCDO;
GetAssets_t pGetAllAssetData, pGetAllBlueprintAssetData;
StaticClass_t pClsWorld, pClsUTGM, pClsTeamGM, pClsMutator, pClsArena, pClsSpeed, pClsWeapon, pClsUTGS;
WorldGet_t pGetAuthGM, pGetGS; WorldMapName_t pGetMapName; WorldNetMode_t pGetNetMode;
GSSetInt_t pSetTimeLimit, pSetGoalScore, pSetRemainingTime; GSBool_t pIsInProgress; GMSetBots_t pSetBotCount;
GIFindLP_t pFindLP;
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

const wchar_t* const kSkill[8] = { L"Novice", L"Average", L"Experienced", L"Skilled", L"Adept", L"Masterful", L"Inhuman", L"Godlike" };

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
    int Skill;         // 0..7
    int ForceRespawn;
    int RespawnWait;   // seconds
    int StartArmor;
    int Balance;
    int TeamDmg;       // percent: 0, 50, 100
    int Instagib;
    int Arena;         // 0 = off, 1 + kWeapons index
    int Speed;         // percent, 100 = off
    int BigHead;
};
bool Same(const FOpts& A, const FOpts& B)
{
    return !_wcsicmp(A.Map, B.Map) && A.Mode == B.Mode && A.Time == B.Time && A.Goal == B.Goal && A.Bots == B.Bots &&
           A.Skill == B.Skill && A.ForceRespawn == B.ForceRespawn && A.RespawnWait == B.RespawnWait &&
           A.StartArmor == B.StartArmor && A.Balance == B.Balance && A.TeamDmg == B.TeamDmg && A.Instagib == B.Instagib &&
           A.Arena == B.Arena && A.Speed == B.Speed && A.BigHead == B.BigHead;
}
void BaseDefaults(FOpts& O)
{
    memset(&O, 0, sizeof(O));
    wcscpy_s(O.Map, L"DM-Chill");
    O.Time = 10; O.Goal = 25; O.Bots = -1; O.Skill = 3; O.RespawnWait = 2; O.Balance = 1; O.Speed = 100;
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
wchar_t gDir[MAX_PATH * 2];   // ...\Saved\UTSplit

// Reflected offsets (resolved once from the UT base classes; FindPropertyByName walks the super chain)
struct FOffs
{
    bool Tried, Ok;
    int TimeLimit, GoalScore, BotFill, NumPlayers, Difficulty, ForceRespawn, RespawnWait, StartArmor, ForceNoBots, BaseMutator;
    int Balance, TeamDmg;          // AUTTeamGameMode
    int NextMutator, ArenaPath, GameSpeed;
    int GSTimeLimit, GSElapsed;
} O_;

void ResolveOffsets()
{
    if (O_.Tried) return;
    O_.Tried = true;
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

void* LiveGM() { return (gReady && gWorld) ? pGetAuthGM(gWorld) : nullptr; }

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
    }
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
    if (Get(GM, O_.ForceRespawn, B)) O.ForceRespawn = B ? 1 : 0;
    if (Get(GM, O_.RespawnWait, F)) O.RespawnWait = (int)(F + 0.5f);
    if (Get(GM, O_.StartArmor, B)) O.StartArmor = B ? 1 : 0;
    if (pIsChildOf(ClassOf(GM), pClsTeamGM()))
    {
        if (Get(GM, O_.Balance, B)) O.Balance = B ? 1 : 0;
        if (Get(GM, O_.TeamDmg, F)) O.TeamDmg = F >= 0.75f ? 100 : (F > 0.f ? 50 : 0);
    }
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
    static wchar_t LastNames[256];
    if (wcscmp(LastNames, Names)) { wcscpy_s(LastNames, Names); UTSplit_Log(L"matchopts: live mutators: %s", Names[0] ? Names : L"(none)"); }
    return true;
}

// ---------------------------------------------------------------------------
// Asset scans (once per process; the arrays are leaked on purpose: one scan, no FAssetData destructor header-free)
// ---------------------------------------------------------------------------
struct FMap { wchar_t Name[64]; };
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
            wcscpy_s(gMaps[gNumMaps++].Name, Nm);
        }
        qsort(gMaps, gNumMaps, sizeof(FMap), [](const void* a, const void* b) { return _wcsicmp(((const FMap*)a)->Name, ((const FMap*)b)->Name); });
        wchar_t All[2048] = L"";
        for (int k = 0; k < gNumMaps; ++k) { wcsncat_s(All, gMaps[k].Name, _TRUNCATE); wcsncat_s(All, L" ", _TRUNCATE); }
        UTSplit_Log(L"matchopts: %d maps: %s", gNumMaps, All);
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
// Maps for a mode; the current map is always in (even when the scan missed it).
int ModeMaps(int Mode, const wchar_t** Out, int Max)
{
    int N = 0;
    bool HaveLive = false;
    for (int i = 0; i < gNumMaps && N < Max; ++i)
        if (MapFits(gMaps[i].Name, Mode)) { Out[N++] = gMaps[i].Name; if (!_wcsicmp(gMaps[i].Name, gLive.Map)) HaveLive = true; }
    if (!HaveLive && gLiveOk && MapFits(gLive.Map, Mode) && N < Max) Out[N++] = gLive.Map;
    return N;
}

// ---------------------------------------------------------------------------
// Files (keyword "value" lines; unknown lines skipped)
// ---------------------------------------------------------------------------
bool EnsureDir()
{
    if (gDir[0]) return true;
    PWSTR Docs = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &Docs))) return false;
    _snwprintf_s(gDir, _countof(gDir), _TRUNCATE, L"%s\\UnrealTournament\\Saved\\UTSplit", Docs);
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
    fwprintf(F, L"// UTSplit match options (keyword \"value\"); see docs/DESIGN.md section 6\n");
    if (Name && Name[0]) fwprintf(F, L"name \"%s\"\n", Name);
    fwprintf(F, L"map \"%s\"\ngame \"%s\"\ntimelimit \"%d\"\ngoalscore \"%d\"\nbots \"%d\"\nskill \"%d\"\nforcerespawn \"%d\"\n"
                L"respawnwait \"%d\"\nstartarmor \"%d\"\nbalanceteams \"%d\"\nteamdamage \"%d\"\ninstagib \"%d\"\narena \"%s\"\n"
                L"gamespeed \"%d\"\nbighead \"%d\"\n",
             O.Map, kModes[O.Mode].Class, O.Time, O.Goal, O.Bots, O.Skill, O.ForceRespawn, O.RespawnWait, O.StartArmor, O.Balance,
             O.TeamDmg, O.Instagib, O.Arena > 0 ? kWeapons[O.Arena - 1].Key : L"", O.Speed, O.BigHead);
    fclose(F);
    return true;
}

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
        int I = _wtoi(V);
        if (!_wcsicmp(K, L"name") && Name) wcsncpy_s(Name, NameN, V, _TRUNCATE);
        else if (!_wcsicmp(K, L"map")) wcsncpy_s(O.Map, V, _TRUNCATE);
        else if (!_wcsicmp(K, L"game")) { int M = ModeByClassName(V); if (M >= 0) O.Mode = M; }
        else if (!_wcsicmp(K, L"timelimit")) O.Time = I < 0 ? 0 : I;
        else if (!_wcsicmp(K, L"goalscore")) O.Goal = I < 0 ? 0 : I;
        else if (!_wcsicmp(K, L"bots")) O.Bots = I < -1 ? -1 : (I > 15 ? 15 : I);
        else if (!_wcsicmp(K, L"skill")) O.Skill = I < 0 ? 0 : (I > 7 ? 7 : I);
        else if (!_wcsicmp(K, L"forcerespawn")) O.ForceRespawn = I ? 1 : 0;
        else if (!_wcsicmp(K, L"respawnwait")) O.RespawnWait = I < 0 ? 0 : (I > 10 ? 10 : I);
        else if (!_wcsicmp(K, L"startarmor")) O.StartArmor = I ? 1 : 0;
        else if (!_wcsicmp(K, L"balanceteams")) O.Balance = I ? 1 : 0;
        else if (!_wcsicmp(K, L"teamdamage")) O.TeamDmg = I >= 75 ? 100 : (I > 0 ? 50 : 0);
        else if (!_wcsicmp(K, L"instagib")) O.Instagib = I ? 1 : 0;
        else if (!_wcsicmp(K, L"arena")) { int W = WeaponByKey(V); O.Arena = W >= 0 ? W + 1 : 0; }
        else if (!_wcsicmp(K, L"gamespeed")) O.Speed = I < 50 ? 50 : (I > 200 ? 200 : I);
        else if (!_wcsicmp(K, L"bighead")) O.BigHead = I ? 1 : 0;
    }
    fclose(F);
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
    if (M.Team) _snwprintf_s(Team, _countof(Team), _TRUNCATE, L"?BalanceTeams=%d", O.Balance);
    wchar_t Mut[128] = L"", Extra[200] = L"";
    auto AddMut = [&](const wchar_t* Name) { wcsncat_s(Mut, Mut[0] ? L"," : L"?Mutator=", _TRUNCATE); wcsncat_s(Mut, Name, _TRUNCATE); };
    if (O.Instagib) AddMut(L"Instagib");
    else if (O.Arena > 0)
    {
        AddMut(L"WeaponArena");
        _snwprintf_s(Extra, _countof(Extra), _TRUNCATE, L"?ArenaWeaponPath=%s", kWeapons[O.Arena - 1].Path);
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
                 O.Map, M.Class, O.Time, O.Goal, Bots, O.Skill, O.ForceRespawn, O.RespawnWait, O.StartArmor, Team, Mut, Extra);
}

void SaveLast(const FOpts& O)
{
    if (!EnsureDir()) return;
    wchar_t P[MAX_PATH * 2]; LastPath(P, _countof(P));
    if (SaveOpts(P, O, nullptr)) UTSplit_Log(L"matchopts: last used options saved (%s)", P);
}

void QueueTravel(const wchar_t* Why)
{
    wchar_t Url[640];
    BuildUrl(gPend, NumLocalPlayers(), Url, _countof(Url));
    _snwprintf_s(gTravelUrl, _countof(gTravelUrl), _TRUNCATE, L"open %s", Url);
    gTravelNow = true;
    gPostTravel = true;
    gPostTeamDmg = kModes[gPend.Mode].Team ? gPend.TeamDmg : 0;
    SaveLast(gPend);
    UTSplit_Log(L"matchopts: %s -> one travel queued: %s", Why, gTravelUrl);
}

// "Now" rows: only for the running game type (pending game type = live one).
bool NowTime() { return gLiveOk && LiveGM() && gPend.Mode == gLive.Mode && kModes[gLive.Mode].NowTimeGoal && pSetTimeLimit; }
bool NowBots() { return gLiveOk && LiveGM() && gPend.Mode == gLive.Mode && gPend.Bots >= 0 && pSetBotCount; }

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
    if (Msg[0] && Slot) UTSplit_Note(Slot, Msg, 2.5f);
}

// ---------------------------------------------------------------------------
// Page
// ---------------------------------------------------------------------------
enum { PG_MATCH = UTS_PAGE_MATCH, PG_MAPS, PG_SELECT, PG_DELETE, PG_DELCONFIRM, PG_LAST = UTS_PAGE_MATCH + 19 };
enum ERow { R_Leave, R_Restart, R_Map, R_Mode, R_Time, R_Goal, R_Bots, R_Skill, R_ForceRespawn, R_RespawnWait, R_StartArmor,
            R_Balance, R_TeamDmg, R_Instagib, R_Arena, R_Speed, R_BigHead, R_Reset, R_Select, R_Save, R_Delete,
            R_Back, R_Cancel, R_DelYes, R_ListBase = 1000 };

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
    case R_Skill: _snwprintf_s(V, N, _TRUNCATE, L"%s", kSkill[O.Skill]); break;
    case R_ForceRespawn: wcsncpy_s(V, N, OffOn(O.ForceRespawn), _TRUNCATE); break;
    case R_RespawnWait: _snwprintf_s(V, N, _TRUNCATE, L"%d s", O.RespawnWait); break;
    case R_StartArmor: wcsncpy_s(V, N, OffOn(O.StartArmor), _TRUNCATE); break;
    case R_Balance: wcsncpy_s(V, N, OffOn(O.Balance), _TRUNCATE); break;
    case R_TeamDmg: if (O.TeamDmg) _snwprintf_s(V, N, _TRUNCATE, L"%d%%", O.TeamDmg); else wcsncpy_s(V, N, L"Off", _TRUNCATE); break;
    case R_Instagib: wcsncpy_s(V, N, OffOn(O.Instagib), _TRUNCATE); break;
    case R_Arena: wcsncpy_s(V, N, O.Arena > 0 ? kWeapons[O.Arena - 1].Label : L"Off", _TRUNCATE); break;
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
    case R_Arena: return L"Weapon arena"; case R_Speed: return L"Game speed"; case R_BigHead: return L"Big head";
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

void EnterPage()
{
    Scan();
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
    LeaveLine(L.Label, _countof(L.Label));
    AddRow(P, UTS_EXT_ACTION, R_Restart, L"Restart match", L"Starts the match again now with the settings shown (scores reset).");
    AddValueRow(P, R_Map, L"<> cycles maps for the game type, A shows the list.", nullptr, false, UTS_EXT_CHOICEMENU);
    AddValueRow(P, R_Mode, L"Time limit and goal go to its defaults.", nullptr, false);
    bool NowTG = gLiveOk && gPend.Mode == gLive.Mode && M.NowTimeGoal;
    AddValueRow(P, R_Time, M.CtfHalves ? L"Whole match (two halves)." : (M.NowTimeGoal ? L"Minutes." : L"Minutes per round."), nullptr, NowTG);
    AddValueRow(P, R_Goal, L"0 = none.", nullptr, NowTG);
    AddValueRow(P, R_Bots, L"Bots besides the players (Auto = UT fills the map).", nullptr, gLiveOk && gPend.Mode == gLive.Mode && gPend.Bots >= 0);
    AddValueRow(P, R_Skill, L"Bot difficulty.", nullptr, false);
    AddValueRow(P, R_ForceRespawn, L"Respawn without pressing fire.", nullptr, false);
    AddValueRow(P, R_RespawnWait, L"Seconds before you can respawn.", nullptr, false);
    AddValueRow(P, R_StartArmor, L"Spawn with armor.", nullptr, false);
    AddValueRow(P, R_Balance, L"Keep the teams even.", M.Team ? nullptr : L"team games only", false);
    AddValueRow(P, R_TeamDmg, L"Friendly fire.", M.Team ? nullptr : L"team games only", false);
    AddValueRow(P, R_Instagib, L"One-hit instagib rifles only.", gHaveInstagib ? nullptr : L"not installed", false);
    AddValueRow(P, R_Arena, L"Everyone gets this weapon only.", gPend.Instagib ? L"(instagib)" : nullptr, false);
    AddValueRow(P, R_Speed, L"Game speed mutator.", nullptr, false);
    AddValueRow(P, R_BigHead, L"Big head mutator.", gHaveBigHead ? nullptr : L"not installed", false);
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
        const wchar_t* Maps[UTS_EXT_MAX_ROWS];
        int N = ModeMaps(gPend.Mode, Maps, UTS_EXT_MAX_ROWS - 1);
        for (int i = 0; i < N; ++i)
        {
            FUTSExtRow& R = AddRow(P, UTS_EXT_ACTION, R_ListBase + i, Maps[i]);
            if (!_wcsicmp(Maps[i], gLive.Map)) wcsncat_s(R.Label, L" (now)", _TRUNCATE);
            else if (!_wcsicmp(Maps[i], gPend.Map)) wcsncat_s(R.Label, L" (next)", _TRUNCATE);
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
    case R_Skill: O.Skill = (O.Skill + Dir + 8) % 8; break;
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
    default: return;
    }
    wchar_t V[64]; ValueOf(Row, O, V, 64);
    UTSplit_Log(L"matchopts: P%d %s = %s", Slot, RowLabel(Row), V);
    ApplyNow(Slot);
}

void Accept(int Slot, int Page, int Row)
{
    wchar_t Msg[96];
    switch (Page)
    {
    case PG_MATCH:
        switch (Row)
        {
        case R_Restart:
            gEditing = false;
            QueueTravel(L"Restart match");
            UTSplit_Note(Slot, L"Restarting the match", 3.f);
            break;
        case R_Map:
        {
            const wchar_t* Maps[UTS_EXT_MAX_ROWS]; int N = ModeMaps(gPend.Mode, Maps, UTS_EXT_MAX_ROWS - 1), Sel = 0;
            for (int i = 0; i < N; ++i) if (!_wcsicmp(Maps[i], gPend.Map)) Sel = i;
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
            const wchar_t* Maps[UTS_EXT_MAX_ROWS]; int N = ModeMaps(gPend.Mode, Maps, UTS_EXT_MAX_ROWS - 1);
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
    if (Res(PPORemain, UT, "?__PPO__RemainingTime@AUTGameState@@SAIXZ")) gOffRemaining = PPORemain();
    if (!pSetRemainingTime || !pSetGoalScore) pSetTimeLimit = nullptr;
    gReady = Ok;
    EnsureDir();
    RefreshSets();
    UTSplit_Log(L"matchopts: %s (%d modes, %d saved sets, dir %s; now setters: time %p goal %p bots %p)", Ok ? L"ready" : L"OFF (missing exports)",
                NUM_MODES, gNumSets, gDir, pSetTimeLimit, pSetGoalScore, pSetBotCount);
    if (!Ok) return;
    FUTSExtProvider P = {};
    P.FirstPage = UTS_PAGE_MATCH; P.LastPage = PG_LAST;
    P.Build = Build; P.Change = Change; P.Accept = Accept; P.Left = Left; P.KbDone = KbDone; P.EntryReason = EntryReason;
    UTSplit_OverlayAddProvider(P);
}

void MatchOpts_Tick(void* GameInstance, void* World)
{
    gGI = GameInstance;
    if (World != gWorld)
    {
        gWorld = World;
        if (gEditing) { gEditing = false; UTSplit_Log(L"matchopts: world changed while editing: edits dropped"); }
    }
    if (!gReady || !World) return;
    if (gTravelNow)
    {
        gTravelNow = false;
        UTSplit_OverlayClose(1);   // P1's menu (the pause page we came back to) closes before the travel
        gPostWorld = World;
        if (Net_IsListen()) Net_ServerTravel(gTravelUrl + 5);   // M3: "open " dropped; clients travel with the host
        else UTSplit_EngineExec(gTravelUrl);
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
}

bool MatchOpts_Exec(const wchar_t* Rest)
{
    if (_wcsnicmp(Rest, L"mo", 2) || (Rest[2] && Rest[2] != L' ')) return false;
    const wchar_t* A = Rest + 2;
    while (*A == L' ') ++A;
    if (!gReady) { UTSplit_Log(L"matchopts: off"); return true; }
    if (!_wcsnicmp(A, L"maps", 4)) { gScanned = false; gNumMaps = 0; Scan(); return true; }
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
    BuildUrl(O, 1, Out, Count);
    UTSplit_Log(L"matchopts: -utsplit_map=last -> %s", Out);
    return true;
}
