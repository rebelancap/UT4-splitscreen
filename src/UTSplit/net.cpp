// UTSplit M3 (LAN) — net modes, listen-server local players, LAN-client split-join and leave. DESIGN.md §2.4,
// work/rea-m3-lan.md (offsets and engine paths, UE 4.15 CL 3525360).
//
// Host (NM_ListenServer): extra local players are created without a PC, then ULocalPlayer::SpawnPlayActor runs with
//   "?VersionCheck=1" (AUTGameSession::ApproveLogin refuses every non-standalone login without that option; the engine's
//   own CreateLocalPlayer path passes an empty URL).
// Client (NM_Client): CreateLocalPlayer(.., true) sends NMT_JoinSplit (ULocalPlayer::SendSplitJoin: URL from
//   [DefaultPlayer] (VersionCheck=1) + ?Name=GetNickname, plus GetPreferredUniqueNetId). While that message is built we
//   hand out P1's net id (as UT's own casting guide does): AUTGameMode::PreLogin then sees a player "already in game"
//   and lets the split player in on any host (an invalid id is refused "NOTLOGGEDIN" by AUTGameSession::ValidatePlayer
//   on a non-127.0.0.1 host without -Lan, and a failed split-join kicks the whole connection, P1 included).
//   The replicated PC is bound to a local player by NetPlayerIndex; after a leave the server's index no longer matches
//   our player list, so the UChildConnection::HandleClientPlayer hook (vtable slot) re-points it at the player that has
//   no replicated PC yet. The name is pushed with ServerChangeName (the URL loses spaces). StatsID is not sent for extra
//   players (P1's account id would make the host rename them to P1's Epic name).
// Client leave: ServerMutate("utsplit.leave") on the child's PC (a UTSplit host drops that child connection the engine
//   way; a stock host ignores it and keeps an idle player until the next map), our client child connection is dropped,
//   then RemoveLocalPlayer.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include <stdio.h>
#include <stdlib.h>

#include "funchook.h"
#include "net.h"
#include "players.h"
#include "profiles.h"

namespace
{
struct FString { wchar_t* Data; int32_t Num; int32_t Max; };
struct FArr { void** Data; int32_t Num; int32_t Max; };
struct alignas(8) FNameBuf { uint8_t B[16]; };

// ---- Raw offsets (Ghidra, shipped UE4-Engine-Win64-Shipping.dll; cross-checked by reflection at startup) ----
const size_t OFF_UObject_Class = 0x10;
const size_t OFF_UPlayer_PlayerController = 0x30;     // S1
const size_t OFF_Actor_Role = 0x118;                  // UNetConnection::HandleClientPlayer 0x1806d9520 (== 3 Authority, = 2)
const size_t OFF_PC_Player = 0x3f0;                   // APlayerController::OnNetCleanup 0x1808311b0, IsSplitscreenPlayer 0x18082ce10
const size_t OFF_PC_NetPlayerIndex = 0x52c;           // uint8; OnActorChannelOpen 0x180830f30 (InBunch << NetPlayerIndex)
const size_t OFF_PC_NetConnection = 0x570;            // OnNetCleanup, HandleClientPlayer
const size_t OFF_Conn_PlayerController = 0x30;        // HandleClientPlayer: PlayerController = PC
const size_t OFF_Conn_Children = 0x48;                // TArray<UChildConnection*>; IsSplitscreenPlayer, OnActorChannelOpen
const size_t OFF_Conn_Driver = 0x58;                  // OnActorChannelOpen (Connection->Driver)
const size_t OFF_Conn_OwningActor = 0x90;             // HandleClientPlayer: OwningActor = PC
const size_t OFF_Conn_State = 0x124;                  // HandleClientPlayer: State = USOCK_Open (3)
const size_t OFF_Child_Parent = 0x336a8;              // IsSplitscreenPlayer (ChildConnection->Parent)
const size_t OFF_Driver_ServerConnection = 0x70;      // OnActorChannelOpen (Driver->ServerConnection)
const size_t OFF_World_NetDriver = 0x38;              // UWorld::GetNetMode 0x1800a9c20
const size_t VT_HandleClientPlayer = 0x268;           // OnActorChannelOpen: Children[i]->vtbl[0x268](PC, Connection)
const uint8_t ROLE_Autonomous = 2, ROLE_Authority = 3;

typedef int   (*WorldNetMode_t)(const void* World);
typedef FArr* (*GIGetLocalPlayers_t)(const void* GI);
typedef void* (*GIGetFirst_t)(const void* GI);
typedef void* (*GICreateLP_t)(void* GI, int Cid, FString* Err, bool bSpawn);
typedef bool  (*GIRemoveLP_t)(void* GI, void* LP);
typedef bool  (*LPSpawnPlayActor_t)(void* LP, const FString* Url, FString* Err, void* World);
typedef void  (*LPVoid_t)(void* LP);
typedef void* (*LPGetId_t)(const void* LP, void* Ret);       // TSharedPtr<const FUniqueNetId> by hidden pointer
typedef void  (*HCP_t)(void* Conn, void* PC, void* NetConn);
typedef void  (*PCVoid_t)(void* PC);
typedef void  (*PCStr_t)(void* PC, const FString* S);
typedef void  (*PCConn_t)(void* PC, void* Conn);
typedef void  (*GMCtrl_t)(void* GM, void* Controller);
typedef bool  (*ServerTravel_t)(void* World, const FString* Url, bool bAbsolute, bool bSkipNotify);
typedef void* (*StaticClassPkg_t)(const wchar_t* Package);
typedef void* (*GetCDO_t)(void* Cls, bool bCreate);
typedef void  (*FNameCtor_t)(FNameBuf* This, const wchar_t* Name, int FindType);
typedef void* (*FindProp_t)(const void* Struct, uint64_t Name);   // FName by value (8 bytes in shipping)
typedef int   (*PropOffset_t)(const void* Prop);
typedef void  (*FMemFree_t)(void* P);

WorldNetMode_t      pNetMode;
GIGetLocalPlayers_t pGetLocalPlayers;
GIGetFirst_t        pGetFirst;
GICreateLP_t        pCreateLP;
GIRemoveLP_t        pRemoveLP;
LPSpawnPlayActor_t  pSpawnPlayActor;
LPVoid_t            pOrigSendSplitJoin;
LPGetId_t           pOrigGetPreferredId;
HCP_t               pOrigChildHCP;
typedef void  (*EngineTick_t)(void* Engine, float Dt, bool bIdle);
EngineTick_t        pOrigEngineTick;      // UGameEngine::Tick: server-side work without a viewport (dedicated server)
HCP_t               pNetConnHCP;          // UNetConnection::HandleClientPlayer (export; vtable slot check)
PCVoid_t            pOrigSendStatsID;     // AUTBasePlayerController::SendStatsIDToServer
PCStr_t             pOrigServerMutateImpl;
PCStr_t             pServerMutate;        // RPC thunk
PCStr_t             pServerChangeName;    // RPC thunk
PCConn_t            pOnNetCleanup;
GMCtrl_t            pOrigPostLogin, pOrigLogout;
PCVoid_t            pSuicideRpc, pSuicideImpl, pTeamRpc, pTeamImpl, pWarmupRpc, pWarmupImpl, pRestartRpc, pRestartImpl;
ServerTravel_t      pServerTravel;
StaticClassPkg_t    pClsChild, pClsNetConn, pClsPC, pClsPS, pClsActor, pClsDriver;
GetCDO_t            pGetCDO;
FNameCtor_t         pFNameCtor;
FindProp_t          pFindProp;
PropOffset_t        pPropOffset;
FMemFree_t          pFree;
typedef void  (*BoolSet_t)(const void* Prop, void* Container, bool Value, int ArrayIndex);
BoolSet_t           pBoolSet;
StaticClassPkg_t    pClsHUD;
bool  gNullRhi = false;        // -nullrhi: UT's scoreboard minimap render target asserts (Canvas.cpp:260); hide the HUD
int   gOffMyHUD = -1;
void* gPropShowHUD = nullptr;
void* gHudHidden[8];
typedef void* (*WorldGetAuthGM_t)(const void* World);
WorldGetAuthGM_t    pGetAuthGM;
int   gOffSession = -2, gOffMaxPlayers = -2;   // listen: AGameModeBase::GameSession / AGameSession::MaxPlayers (reflection, once)
void* gTickWorld = nullptr;    // Net_Tick: world of the last tick (travel = per-world caches reset)

bool  gReady = false;          // exports for the net paths resolved and offsets cross-checked
bool  gOffsetsOk = false;
bool  gSplitIdP1 = true;       // -utsplit_splitid=p1 (default) | own
int   gMaxSplitJoins = 5;      // per connection (server children never shrink on a stock host; 6 kicks the client)
int   gOffPSName = -1;         // APlayerState::PlayerName (reflection)
int   gOffCtrlPS = -1;         // AController::PlayerState (reflection)

void* gGI = nullptr;
void* gWorld = nullptr;
int   gMode = -1;
const void* gSplitLP = nullptr;    // inside SendSplitJoin
void* gServerConn = nullptr;       // client: NetDriver->ServerConnection (reset the join budget when it changes)
int   gJoinsSent = 0;
void* gNamedPC[UTS_MAX_SLOTS + 1];
wchar_t gNamedAs[UTS_MAX_SLOTS + 1][64];
void* gPendingLeave[8];            // server: child PCs asked to leave (done in Net_Tick, never inside the RPC)
wchar_t gStateSig[512];

template <typename T>
bool Res(T& Out, const wchar_t* Mod, const char* Name)
{
    HMODULE M = GetModuleHandleW(Mod);
    Out = M ? (T)GetProcAddress(M, Name) : nullptr;
    if (!Out) UTSplit_Log(L"net: MISSING export %S", Name);
    return Out != nullptr;
}

template <typename T> T At(const void* Base, size_t Off) { return *(T*)((const uint8_t*)Base + Off); }
template <typename T> void Put(void* Base, size_t Off, T V) { *(T*)((uint8_t*)Base + Off) = V; }

void* ClassOf(const void* Obj) { return Obj ? At<void*>(Obj, OFF_UObject_Class) : nullptr; }
bool IsChild(const void* Conn) { return Conn && pClsChild && ClassOf(Conn) == pClsChild(L"/Script/Engine"); }
uint8_t RoleOf(const void* Actor) { return Actor ? At<uint8_t>(Actor, OFF_Actor_Role) : 0; }
void* PCOf(const void* LP) { return LP ? At<void*>(LP, OFF_UPlayer_PlayerController) : nullptr; }
bool IsRemotePC(const void* PC) { return PC && RoleOf(PC) == ROLE_Autonomous; }   // replicated from a server

int Reflect(void* Cls, const wchar_t* Prop)
{
    if (!Cls || !pFNameCtor || !pFindProp || !pPropOffset) return -1;
    FNameBuf N = {};
    pFNameCtor(&N, Prop, 0 /*FNAME_Find*/);
    uint64_t V; memcpy(&V, &N, 8);
    void* P = V ? pFindProp(Cls, V) : nullptr;
    return P ? pPropOffset(P) : -1;
}

// Ghidra constants vs reflection: a mismatch (another build) turns the raw-offset paths off.
bool CheckOffsets()
{
    struct { StaticClassPkg_t* Cls; const wchar_t* Name; size_t Want; } K[] = {
        { &pClsActor, L"Role", OFF_Actor_Role },
        { &pClsPC, L"Player", OFF_PC_Player },
        { &pClsPC, L"NetConnection", OFF_PC_NetConnection },
        { &pClsNetConn, L"PlayerController", OFF_Conn_PlayerController },
        { &pClsNetConn, L"Children", OFF_Conn_Children },
        { &pClsNetConn, L"Driver", OFF_Conn_Driver },
        { &pClsNetConn, L"OwningActor", OFF_Conn_OwningActor },
        { &pClsChild, L"Parent", OFF_Child_Parent },
        { &pClsDriver, L"ServerConnection", OFF_Driver_ServerConnection },
        { &pClsPC, L"NetPlayerIndex", OFF_PC_NetPlayerIndex },
    };
    bool Ok = true;
    for (auto& E : K)
    {
        int O = (*E.Cls) ? Reflect((*E.Cls)(L"/Script/Engine"), E.Name) : -1;
        bool Bad = O >= 0 && (size_t)O != E.Want;
        if (Bad) Ok = false;
        UTSplit_Log(L"net: offset %-17s 0x%zx (Ghidra)  reflection %s%x%s", E.Name, E.Want, O < 0 ? L"n/a " : L"0x",
                    O < 0 ? 0 : O, Bad ? L"  MISMATCH" : (O < 0 ? L" (not reflected)" : L"  ok"));
    }
    gOffPSName = Reflect(pClsPS ? pClsPS(L"/Script/Engine") : nullptr, L"PlayerName");
    void* Ctrl = nullptr;
    { HMODULE M = GetModuleHandleW(L"UE4-Engine-Win64-Shipping.dll");
      StaticClassPkg_t C = M ? (StaticClassPkg_t)GetProcAddress(M, "?GetPrivateStaticClass@AController@@CAPEAVUClass@@PEB_W@Z") : nullptr;
      Ctrl = C ? C(L"/Script/Engine") : nullptr; }
    gOffCtrlPS = Reflect(Ctrl, L"PlayerState");
    gOffMyHUD = Reflect(pClsPC ? pClsPC(L"/Script/Engine") : nullptr, L"MyHUD");
    if (pClsHUD && pFNameCtor && pFindProp)
    {
        FNameBuf N = {}; pFNameCtor(&N, L"bShowHUD", 0); uint64_t V; memcpy(&V, &N, 8);
        gPropShowHUD = V ? pFindProp(pClsHUD(L"/Script/Engine"), V) : nullptr;
    }
    UTSplit_Log(L"net: APlayerState::PlayerName +0x%x, AController::PlayerState +0x%x (reflection)", gOffPSName, gOffCtrlPS);
    return Ok;
}

const wchar_t* PCName(const void* PC, wchar_t* Buf, size_t N)
{
    Buf[0] = 0;
    void* PS = (PC && gOffCtrlPS > 0) ? At<void*>(PC, gOffCtrlPS) : nullptr;
    if (PS && gOffPSName > 0)
    {
        const FString& S = *(const FString*)((const uint8_t*)PS + gOffPSName);
        if (S.Data && S.Num > 0) wcsncpy_s(Buf, N, S.Data, _TRUNCATE);
    }
    if (!Buf[0]) wcscpy_s(Buf, N, L"?");
    return Buf;
}

void* ServerConnOf(const void* World)
{
    void* Drv = World ? At<void*>(World, OFF_World_NetDriver) : nullptr;
    return Drv ? At<void*>(Drv, OFF_Driver_ServerConnection) : nullptr;
}

FArr* LocalPlayers() { return (gGI && pGetLocalPlayers) ? pGetLocalPlayers(gGI) : nullptr; }

bool ArrRemove(FArr* A, void* Item)
{
    if (!A || !A->Data) return false;
    for (int i = 0; i < A->Num; ++i)
        if (A->Data[i] == Item)
        {
            memmove(&A->Data[i], &A->Data[i + 1], sizeof(void*) * (size_t)(A->Num - i - 1));
            --A->Num;
            return true;
        }
    return false;
}

// ---------------------------------------------------------------------------
// Hooks
// ULocalPlayer::SendSplitJoin (client): mark the LP so GetPreferredUniqueNetId hands out P1's id for this message only.
void HookSendSplitJoin(void* LP)
{
    void* LP0 = gGI ? pGetFirst(gGI) : nullptr;
    void* Conn = ServerConnOf(gWorld);
    UTSplit_Log(L"net: SendSplitJoin LP %p (ControllerId slot %d): server connection %p state %d; net id %s", LP,
                Players_SlotForLocalPlayer(LP), Conn, Conn ? At<int>(Conn, OFF_Conn_State) : -1,
                (gSplitIdP1 && LP != LP0) ? L"= P1's (casting-guide style)" : L"own");
    gSplitLP = LP;
    pOrigSendSplitJoin(LP);
    gSplitLP = nullptr;
}

void* HookGetPreferredId(const void* LP, void* Ret)
{
    if (gSplitIdP1 && gSplitLP && LP == gSplitLP && gGI)
    {
        void* LP0 = pGetFirst(gGI);
        if (LP0 && LP0 != LP) return pOrigGetPreferredId(LP0, Ret);
    }
    return pOrigGetPreferredId(LP, Ret);
}

// UChildConnection::HandleClientPlayer (client): bind the PC to a local player that has no replicated PC yet.
void HookChildHCP(void* Child, void* PC, void* NetConn)
{
    if (PC && gOffsetsOk)
    {
        FArr* L = LocalPlayers();
        uint8_t Npi = At<uint8_t>(PC, OFF_PC_NetPlayerIndex);
        auto Taken = [&](int i) { void* P = PCOf(L->Data[i]); return P && P != PC && IsRemotePC(P); };
        if (L && L->Num > 1 && (Npi >= L->Num || Npi == 0 || Taken(Npi)))
        {
            int Pick = -1;
            for (int i = 1; i < L->Num; ++i) if (!Taken(i)) { Pick = i; break; }
            UTSplit_Log(L"net: child PC %p arrives with NetPlayerIndex %u but local player %u %s; -> %d", PC, Npi, Npi,
                        Npi >= L->Num ? L"does not exist" : L"already has a PC", Pick);
            if (Pick > 0) Put<uint8_t>(PC, OFF_PC_NetPlayerIndex, (uint8_t)Pick);
        }
        else UTSplit_Log(L"net: child PC %p bound by NetPlayerIndex %u (child connection %p)", PC, Npi, Child);
    }
    pOrigChildHCP(Child, PC, NetConn);
}

// AUTBasePlayerController::SendStatsIDToServer (client): extra local players are guests; P1's account id would make
// the host's ValidatePlayerName rename them to P1's Epic name.
void HookSendStatsID(void* PC)
{
    if (gMode == UTS_NM_CLIENT && gGI && PC)
    {
        void* Pl = At<void*>(PC, OFF_PC_Player);
        void* LP0 = pGetFirst(gGI);
        if (Pl && LP0 && Pl != LP0 && Players_SlotForLocalPlayer(Pl) >= 2)
        {
            UTSplit_Log(L"net: StatsID not sent for P%d (guest of this PC)", Players_SlotForLocalPlayer(Pl));
            return;
        }
    }
    pOrigSendStatsID(PC);
}

// AUTPlayerController::ServerMutate_Implementation (server): "utsplit.leave" from a split child -> drop it next tick.
void HookServerMutateImpl(void* PC, const FString* S)
{
    if (S && S->Data && !_wcsicmp(S->Data, L"utsplit.leave"))
    {
        void* Conn = PC ? At<void*>(PC, OFF_PC_NetConnection) : nullptr;
        bool Ok = gOffsetsOk && IsChild(Conn) && At<void*>(Conn, OFF_Conn_PlayerController) == PC;
        wchar_t Nm[64];
        UTSplit_Log(L"net(server): utsplit.leave from PC %p \"%s\" (connection %p, %s)", PC, PCName(PC, Nm, 64), Conn,
                    Ok ? L"split child: removing next tick" : L"NOT a split child: ignored");
        if (Ok)
            for (void*& P : gPendingLeave) if (!P || P == PC) { P = PC; break; }
        return;
    }
    pOrigServerMutateImpl(PC, S);
}

const wchar_t* Via(void* PC, wchar_t* Buf, size_t N)
{
    void* Pl = PC ? At<void*>(PC, OFF_PC_Player) : nullptr;
    if (!Pl) { wcscpy_s(Buf, N, L"no player"); return Buf; }
    if (IsChild(Pl))
    {
        void* Parent = At<void*>(Pl, OFF_Child_Parent);
        FArr* C = Parent ? (FArr*)((uint8_t*)Parent + OFF_Conn_Children) : nullptr;
        _snwprintf_s(Buf, N, _TRUNCATE, L"split CHILD connection %p of %p (children %d, NetPlayerIndex %u)", Pl, Parent,
                     C ? C->Num : -1, At<uint8_t>(PC, OFF_PC_NetPlayerIndex));
    }
    else if (At<void*>(PC, OFF_PC_NetConnection) == Pl) _snwprintf_s(Buf, N, _TRUNCATE, L"remote MAIN connection %p", Pl);
    else if (Players_SlotForLocalPlayer(Pl)) _snwprintf_s(Buf, N, _TRUNCATE, L"local player P%d", Players_SlotForLocalPlayer(Pl));
    else _snwprintf_s(Buf, N, _TRUNCATE, L"player %p", Pl);
    return Buf;
}

void HookPostLogin(void* GM, void* PC)
{
    pOrigPostLogin(GM, PC);
    if (!gOffsetsOk) return;
    wchar_t Nm[64], V[160];
    UTSplit_Log(L"net(server): PostLogin PC %p \"%s\" via %s", PC, PCName(PC, Nm, 64), Via(PC, V, 160));
}

void HookLogout(void* GM, void* C)
{
    for (void*& P : gPendingLeave) if (P == C) P = nullptr;   // a queued leave must never touch a logged-out PC
    if (gOffsetsOk)
    {
        wchar_t Nm[64];
        UTSplit_Log(L"net(server): Logout controller %p \"%s\"", C, PCName(C, Nm, 64));
    }
    pOrigLogout(GM, C);
}

void ServerDoLeave(void* PC)
{
    void* Conn = At<void*>(PC, OFF_PC_NetConnection);
    if (!IsChild(Conn) || At<void*>(Conn, OFF_Conn_PlayerController) != PC)
    {
        UTSplit_Log(L"net(server): leave of PC %p skipped (connection changed)", PC);
        return;
    }
    void* Parent = At<void*>(Conn, OFF_Child_Parent);
    FArr* Kids = Parent ? (FArr*)((uint8_t*)Parent + OFF_Conn_Children) : nullptr;
    wchar_t Nm[64]; PCName(PC, Nm, 64);
    // The engine's own child teardown (UChildConnection::CleanUp): OnNetCleanup destroys the PC (Logout, PlayerState),
    // then the child forgets its actor; it also leaves the parent's list (as the failed-JoinSplit path does) so the
    // split count and NetPlayerIndex of later joins stay right.
    pOnNetCleanup(PC, Conn);
    Put<void*>(Conn, OFF_Conn_PlayerController, nullptr);
    Put<void*>(Conn, OFF_Conn_OwningActor, nullptr);
    bool Rem = ArrRemove(Kids, Conn);
    UTSplit_Log(L"net(server): split player \"%s\" removed: PC %p destroyed, child %p %s parent %p (children now %d)", Nm, PC,
                Conn, Rem ? L"removed from" : L"NOT found in", Parent, Kids ? Kids->Num : -1);
}

void HookEngineTick(void* Engine, float Dt, bool bIdle)
{
    pOrigEngineTick(Engine, Dt, bIdle);
    if (!gOffsetsOk) return;
    for (void*& P : gPendingLeave) if (P) { void* PC = P; P = nullptr; ServerDoLeave(PC); }   // never inside the RPC
}

void LogStates()
{
    FArr* L = LocalPlayers();
    if (!L) return;
    wchar_t Sig[512] = L"";
    for (int i = 0; i < L->Num; ++i)
    {
        void* LP = L->Data[i];
        void* PC = PCOf(LP);
        void* NC = PC ? At<void*>(PC, OFF_PC_NetConnection) : nullptr;
        wchar_t E[128];
        _snwprintf_s(E, _countof(E), _TRUNCATE, L"[%d LP %p P%d PC %p role %u npi %u conn %p%s] ", i, LP,
                     Players_SlotForLocalPlayer(LP), PC, RoleOf(PC), PC ? At<uint8_t>(PC, OFF_PC_NetPlayerIndex) : 0, NC,
                     IsChild(NC) ? L" child" : L"");
        wcsncat_s(Sig, E, _TRUNCATE);
    }
    if (wcscmp(Sig, gStateSig))
    {
        wcscpy_s(gStateSig, Sig);
        void* SC = ServerConnOf(gWorld);
        UTSplit_Log(L"net: mode %d players %s server connection %p children %d", gMode, Sig, SC,
                    SC ? ((FArr*)((uint8_t*)SC + OFF_Conn_Children))->Num : -1);
    }
}
} // namespace

// ---------------------------------------------------------------------------
void Net_Init(const wchar_t* CmdLine)
{
    const wchar_t* P = wcsstr(CmdLine, L"-utsplit_splitid=");
    if (P && !_wcsnicmp(P + 17, L"own", 3)) gSplitIdP1 = false;
    P = wcsstr(CmdLine, L"-utsplit_maxsplitjoins=");
    if (P) { int V = (int)wcstol(P + 23, nullptr, 10); if (V >= 1 && V <= 5) gMaxSplitJoins = V; }
    gNullRhi = wcsstr(CmdLine, L"-nullrhi") != nullptr || wcsstr(CmdLine, L"-NULLRHI") != nullptr;

    const wchar_t* Core = L"UE4-Core-Win64-Shipping.dll";
    const wchar_t* CUO = L"UE4-CoreUObject-Win64-Shipping.dll";
    const wchar_t* Eng = L"UE4-Engine-Win64-Shipping.dll";
    const wchar_t* UT = L"UE4-UnrealTournament-Win64-Shipping.dll";
    bool Ok = true;
    Ok &= Res(pNetMode, Eng, "?GetNetMode@UWorld@@QEBA?AW4ENetMode@@XZ");
    Ok &= Res(pGetLocalPlayers, Eng, "?GetLocalPlayers@UGameInstance@@QEBAAEBV?$TArray@PEAVULocalPlayer@@VFDefaultAllocator@@@@XZ");
    Ok &= Res(pGetFirst, Eng, "?GetFirstGamePlayer@UGameInstance@@QEBAPEAVULocalPlayer@@XZ");
    Ok &= Res(pCreateLP, Eng, "?CreateLocalPlayer@UGameInstance@@QEAAPEAVULocalPlayer@@HAEAVFString@@_N@Z");
    Ok &= Res(pRemoveLP, Eng, "?RemoveLocalPlayer@UGameInstance@@QEAA_NPEAVULocalPlayer@@@Z");
    Ok &= Res(pSpawnPlayActor, Eng, "?SpawnPlayActor@ULocalPlayer@@UEAA_NAEBVFString@@AEAV2@PEAVUWorld@@@Z");
    Ok &= Res(pServerChangeName, Eng, "?ServerChangeName@APlayerController@@QEAAXAEBVFString@@@Z");
    Ok &= Res(pOnNetCleanup, Eng, "?OnNetCleanup@APlayerController@@UEAAXPEAVUNetConnection@@@Z");
    Ok &= Res(pServerTravel, Eng, "?ServerTravel@UWorld@@UEAA_NAEBVFString@@_N1@Z");
    Ok &= Res(pRestartRpc, Eng, "?ServerRestartPlayer@APlayerController@@QEAAXXZ");
    Ok &= Res(pClsChild, Eng, "?GetPrivateStaticClass@UChildConnection@@CAPEAVUClass@@PEB_W@Z");
    Ok &= Res(pClsNetConn, Eng, "?GetPrivateStaticClass@UNetConnection@@CAPEAVUClass@@PEB_W@Z");
    Ok &= Res(pClsPC, Eng, "?GetPrivateStaticClass@APlayerController@@CAPEAVUClass@@PEB_W@Z");
    Ok &= Res(pClsPS, Eng, "?GetPrivateStaticClass@APlayerState@@CAPEAVUClass@@PEB_W@Z");
    Ok &= Res(pClsActor, Eng, "?GetPrivateStaticClass@AActor@@CAPEAVUClass@@PEB_W@Z");
    Ok &= Res(pClsDriver, Eng, "?GetPrivateStaticClass@UNetDriver@@CAPEAVUClass@@PEB_W@Z");
    Ok &= Res(pNetConnHCP, Eng, "?HandleClientPlayer@UNetConnection@@UEAAXPEAVAPlayerController@@PEAV1@@Z");
    Ok &= Res(pGetCDO, CUO, "?GetDefaultObject@UClass@@QEAAPEAVUObject@@_N@Z");
    Ok &= Res(pFindProp, CUO, "?FindPropertyByName@UStruct@@QEBAPEAVUProperty@@VFName@@@Z");
    Ok &= Res(pPropOffset, CUO, "?GetOffset_ForInternal@UProperty@@QEBAHXZ");
    Ok &= Res(pFNameCtor, Core, "??0FName@@QEAA@PEB_WW4EFindName@@@Z");
    Ok &= Res(pFree, Core, "?Free@FMemory@@SAXPEAX@Z");
    Res(pBoolSet, CUO, "?SetPropertyValue_InContainer@UBoolProperty@@QEBAXPEAX_NH@Z");
    Res(pClsHUD, Eng, "?GetPrivateStaticClass@AHUD@@CAPEAVUClass@@PEB_W@Z");
    Res(pGetAuthGM, Eng, "?GetAuthGameMode@UWorld@@QEBAPEAVAGameModeBase@@XZ");
    Ok &= Res(pServerMutate, UT, "?ServerMutate@AUTPlayerController@@UEAAXAEBVFString@@@Z");
    Ok &= Res(pSuicideRpc, UT, "?ServerSuicide@AUTPlayerController@@IEAAXXZ");
    Ok &= Res(pSuicideImpl, UT, "?ServerSuicide_Implementation@AUTPlayerController@@UEAAXXZ");
    Ok &= Res(pTeamRpc, UT, "?ServerSwitchTeam@AUTPlayerController@@UEAAXXZ");
    Ok &= Res(pTeamImpl, UT, "?ServerSwitchTeam_Implementation@AUTPlayerController@@UEAAXXZ");
    Ok &= Res(pWarmupRpc, UT, "?ServerToggleWarmup@AUTPlayerController@@QEAAXXZ");
    Ok &= Res(pWarmupImpl, UT, "?ServerToggleWarmup_Implementation@AUTPlayerController@@UEAAXXZ");
    Ok &= Res(pRestartImpl, UT, "?ServerRestartPlayer_Implementation@AUTPlayerController@@UEAAXXZ");
    gReady = Ok;
    gOffsetsOk = Ok && CheckOffsets();
    UTSplit_Log(L"net: %s; offsets %s; split-join net id %s; max %d split joins per connection", Ok ? L"ready" : L"OFF (missing exports)",
                gOffsetsOk ? L"ok" : L"NOT verified (LAN client/leave paths off)", gSplitIdP1 ? L"P1's" : L"own", gMaxSplitJoins);
}

int Net_PrepareHooks(funchook* Hooks)
{
    if (!gReady) return -1;
    const wchar_t* Eng = L"UE4-Engine-Win64-Shipping.dll";
    const wchar_t* UT = L"UE4-UnrealTournament-Win64-Shipping.dll";
    int R = 0;
    if (Res(pOrigSendSplitJoin, Eng, "?SendSplitJoin@ULocalPlayer@@UEAAXXZ") &&
        Res(pOrigGetPreferredId, Eng, "?GetPreferredUniqueNetId@ULocalPlayer@@QEBA?AV?$TSharedPtr@$$CBVFUniqueNetId@@$0A@@@XZ"))
    {
        R |= funchook_prepare(Hooks, (void**)&pOrigSendSplitJoin, (void*)&HookSendSplitJoin);
        R |= funchook_prepare(Hooks, (void**)&pOrigGetPreferredId, (void*)&HookGetPreferredId);
    }
    else R |= 1;
    if (Res(pOrigSendStatsID, UT, "?SendStatsIDToServer@AUTBasePlayerController@@QEAAXXZ"))
        R |= funchook_prepare(Hooks, (void**)&pOrigSendStatsID, (void*)&HookSendStatsID);
    if (Res(pOrigServerMutateImpl, UT, "?ServerMutate_Implementation@AUTPlayerController@@UEAAXAEBVFString@@@Z"))
        R |= funchook_prepare(Hooks, (void**)&pOrigServerMutateImpl, (void*)&HookServerMutateImpl);
    if (Res(pOrigEngineTick, Eng, "?Tick@UGameEngine@@UEAAXM_N@Z"))
        R |= funchook_prepare(Hooks, (void**)&pOrigEngineTick, (void*)&HookEngineTick);
    if (Res(pOrigPostLogin, Eng, "?PostLogin@AGameModeBase@@UEAAXPEAVAPlayerController@@@Z"))
        R |= funchook_prepare(Hooks, (void**)&pOrigPostLogin, (void*)&HookPostLogin);
    if (Res(pOrigLogout, Eng, "?Logout@AGameModeBase@@UEAAXPEAVAController@@@Z"))
        R |= funchook_prepare(Hooks, (void**)&pOrigLogout, (void*)&HookLogout);

    // UChildConnection::HandleClientPlayer is not exported: take it from the class default object's vtable, after
    // checking that the same slot of UNetConnection's vtable is the exported UNetConnection::HandleClientPlayer.
    void* NC = pGetCDO(pClsNetConn(L"/Script/Engine"), true);
    void* CC = pGetCDO(pClsChild(L"/Script/Engine"), true);
    void* SlotNC = NC ? (*(void***)NC)[VT_HandleClientPlayer / 8] : nullptr;
    void* SlotCC = CC ? (*(void***)CC)[VT_HandleClientPlayer / 8] : nullptr;
    bool SlotOk = gOffsetsOk && SlotNC == (void*)pNetConnHCP && SlotCC && SlotCC != SlotNC;
    UTSplit_Log(L"net: vtable +0x%zx: UNetConnection %p (export %p) %s; UChildConnection %p", VT_HandleClientPlayer, SlotNC,
                pNetConnHCP, SlotNC == (void*)pNetConnHCP ? L"match" : L"MISMATCH", SlotCC);
    if (SlotOk)
    {
        pOrigChildHCP = (HCP_t)SlotCC;
        R |= funchook_prepare(Hooks, (void**)&pOrigChildHCP, (void*)&HookChildHCP);
    }
    else UTSplit_Log(L"net: UChildConnection::HandleClientPlayer hook OFF (rejoin after a leave on a LAN client may not bind)");
    UTSplit_Log(L"net: hooks prepared (%d)", R);
    return R;
}

int  Net_Mode() { return gMode; }
bool Net_IsClient() { return gMode == UTS_NM_CLIENT; }
bool Net_IsListen() { return gMode == UTS_NM_LISTEN; }

void Net_Tick(void* GI, void* World)
{
    gGI = GI; gWorld = World;
    if (!gReady || !World) return;
    if (World != gTickWorld)
    {
        // travel: PCs from the old world are gone (a new one may reuse an address) -> forget queued leaves and sent names
        gTickWorld = World;
        for (void*& P : gPendingLeave) P = nullptr;
        for (int s = 0; s <= UTS_MAX_SLOTS; ++s) { gNamedPC[s] = nullptr; gNamedAs[s][0] = 0; }
    }
    int M = pNetMode(World) & 0xFF;
    if (M != gMode)
    {
        UTSplit_Log(L"net: net mode %d -> %d (%s)", gMode, M,
                    M == 0 ? L"standalone" : M == 1 ? L"dedicated server" : M == 2 ? L"LISTEN SERVER" : M == 3 ? L"CLIENT" : L"?");
        gMode = M;
        for (int s = 0; s <= UTS_MAX_SLOTS; ++s) { gNamedPC[s] = nullptr; gNamedAs[s][0] = 0; }
    }
    if (!gOffsetsOk) return;
    // Listen host: UT's ?BotFill=N also sets GameSession->MaxPlayers = N (AUTGameMode::InitGame), and every split player
    // is a login: a full server refuses the split-join and that drops the whole client. Keep at least UT's default 10.
    // Checked every tick (cheap once the offsets are known), so a ServerTravel that reuses a world address is covered.
    if (gMode == UTS_NM_LISTEN && pGetAuthGM)
    {
        void* GM = pGetAuthGM(World);
        if (GM && gOffSession == -2) gOffSession = Reflect(ClassOf(GM), L"GameSession");
        void* Sess = (GM && gOffSession > 0) ? At<void*>(GM, gOffSession) : nullptr;
        if (Sess && gOffMaxPlayers == -2) gOffMaxPlayers = Reflect(ClassOf(Sess), L"MaxPlayers");
        if (Sess && gOffMaxPlayers > 0)
        {
            int Max = At<int>(Sess, gOffMaxPlayers);
            if (Max < 10)
            {
                Put<int>(Sess, gOffMaxPlayers, 10);
                UTSplit_Log(L"net: listen host: GameSession->MaxPlayers %d -> 10 (room for split players)", Max);
            }
        }
    }
    if (gNullRhi && gOffMyHUD > 0 && gPropShowHUD && pBoolSet)   // headless test instance: no HUD drawing at all
    {
        FArr* L = LocalPlayers();
        for (int i = 0; L && i < L->Num; ++i)
        {
            void* PC = PCOf(L->Data[i]);
            void* HUD = PC ? At<void*>(PC, gOffMyHUD) : nullptr;
            bool Done = false;
            for (void* H : gHudHidden) if (H == HUD) Done = true;
            if (!HUD || Done) continue;
            pBoolSet(gPropShowHUD, HUD, false, 0);
            static int Next = 0; gHudHidden[Next++ % 8] = HUD;
            UTSplit_Log(L"net: -nullrhi: HUD %p of PC %p hidden (UT's scoreboard minimap would assert without an RHI)", HUD, PC);
        }
    }
    if (gMode == UTS_NM_CLIENT)
    {
        void* SC = ServerConnOf(World);
        if (SC != gServerConn)
        {
            FArr* L = LocalPlayers();
            gServerConn = SC;
            for (int s = 0; s <= UTS_MAX_SLOTS; ++s) { gNamedPC[s] = nullptr; gNamedAs[s][0] = 0; }   // new connection: re-send names
            gJoinsSent = L ? L->Num - 1 : 0;   // the engine re-sends a split-join for every extra player on (re)connect
            UTSplit_Log(L"net: server connection %p; split-join budget %d of %d used", SC, gJoinsSent, gMaxSplitJoins);
        }
        for (int s = 2; s <= UTS_MAX_SLOTS; ++s)
        {
            void* LP = Profiles_SlotLP(s);
            if (LP && Players_SlotForLocalPlayer(LP) == s) Net_PushName(s, LP, Profiles_SlotName(s));
        }
    }
    if (gMode != UTS_NM_STANDALONE) LogStates();
}

bool Net_Exec(const wchar_t* Rest)
{
    if (_wcsnicmp(Rest, L"net", 3) || (Rest[3] && Rest[3] != L' ')) return false;
    gStateSig[0] = 0;
    UTSplit_Log(L"net: mode %d, ready %d, offsets %d, joins sent %d/%d", gMode, gReady, gOffsetsOk, gJoinsSent, gMaxSplitJoins);
    if (gOffsetsOk) LogStates();
    return true;
}

void* Net_ListenAddPlayer(void* GI, void* World, int Cid, wchar_t* OutErr, int ErrCount)
{
    if (OutErr && ErrCount) OutErr[0] = 0;
    if (!gReady || !GI || !World) return nullptr;
    FString Err = { nullptr, 0, 0 };
    void* LP = pCreateLP(GI, Cid, &Err, false);
    if (Err.Data && Err.Num && OutErr) wcsncpy_s(OutErr, ErrCount, Err.Data, _TRUNCATE);
    if (Err.Data) { pFree(Err.Data); Err = FString{ nullptr, 0, 0 }; }
    if (!LP) return nullptr;
    wchar_t UrlBuf[] = L"?VersionCheck=1";
    FString Url = { UrlBuf, (int32_t)_countof(UrlBuf), (int32_t)_countof(UrlBuf) };
    bool Ok = pSpawnPlayActor(LP, &Url, &Err, World);
    UTSplit_Log(L"net: listen server: SpawnPlayActor(LP %p, \"%s\") -> %d \"%s\"", LP, UrlBuf, Ok ? 1 : 0,
                (Err.Data && Err.Num) ? Err.Data : L"");
    if (Err.Data && Err.Num && OutErr) wcsncpy_s(OutErr, ErrCount, Err.Data, _TRUNCATE);
    if (Err.Data) pFree(Err.Data);
    if (!Ok) { pRemoveLP(GI, LP); return nullptr; }
    return LP;
}

bool Net_ClientJoinAllowed(const wchar_t** Why)
{
    if (gMode != UTS_NM_CLIENT) return true;
    if (!gOffsetsOk) { if (Why) *Why = L"Join not available on this connection"; return false; }
    if (gJoinsSent >= gMaxSplitJoins)
    {
        if (Why) *Why = L"Server limit: no more joins until the next map";
        return false;
    }
    return true;
}

void Net_ClientJoinSent()
{
    if (gMode != UTS_NM_CLIENT) return;
    ++gJoinsSent;
    UTSplit_Log(L"net: split-join sent (%d of %d this connection)", gJoinsSent, gMaxSplitJoins);
}

bool Net_ClientLeave(void* GI, void* LP)
{
    void* PC = PCOf(LP);
    if (gOffsetsOk && PC && IsRemotePC(PC))
    {
        wchar_t Cmd[] = L"utsplit.leave";
        FString S = { Cmd, (int32_t)_countof(Cmd), (int32_t)_countof(Cmd) };
        pServerMutate(PC, &S);   // reliable RPC on the child's PC: queued now, before anything is torn down
        // On a client the child PC's NetConnection is the PARENT (UChildConnection::HandleClientPlayer is called with
        // the server connection); its child is the entry of ServerConnection->Children whose PlayerController is PC.
        void* SC = ServerConnOf(gWorld);
        FArr* Kids = SC ? (FArr*)((uint8_t*)SC + OFF_Conn_Children) : nullptr;
        void* Conn = nullptr;
        for (int i = 0; Kids && i < Kids->Num; ++i)
            if (Kids->Data[i] && At<void*>(Kids->Data[i], OFF_Conn_PlayerController) == PC) { Conn = Kids->Data[i]; break; }
        if (Conn)
        {
            bool Rem = ArrRemove(Kids, Conn);
            Put<void*>(Conn, OFF_Conn_PlayerController, nullptr);   // its cleanup must never touch the PC again
            Put<void*>(Conn, OFF_Conn_OwningActor, nullptr);
            UTSplit_Log(L"net: client leave: utsplit.leave sent on PC %p; child %p %s (children now %d)", PC, Conn,
                        Rem ? L"dropped" : L"not in the list", Kids ? Kids->Num : -1);
        }
        else UTSplit_Log(L"net: client leave: PC %p has no child connection (%p)", PC, Conn);
    }
    else UTSplit_Log(L"net: client leave: LP %p has no replicated PC yet (%p); removing locally", LP, PC);
    // Decide before RemoveLocalPlayer: it destroys an AUTHORITY PC (standalone/listen), so that PC is never read again.
    // A replicated (autonomous) PC is not destroyed by it on a client (the server owns it); only that one is orphaned.
    bool Remote = PC && IsRemotePC(PC);
    bool Ok = pRemoveLP(GI, LP);
    if (Remote) Put<void*>(PC, OFF_PC_Player, nullptr);   // the orphaned PC must not tick as a local player
    for (int s = 0; s <= UTS_MAX_SLOTS; ++s) if (gNamedPC[s] == PC) { gNamedPC[s] = nullptr; gNamedAs[s][0] = 0; }
    return Ok;
}

void Net_PushName(int Slot, void* LP, const wchar_t* Name)
{
    if (gMode != UTS_NM_CLIENT || !gOffsetsOk || Slot < 2 || Slot > UTS_MAX_SLOTS || !Name || !Name[0]) return;
    void* PC = PCOf(LP);
    if (!IsRemotePC(PC)) return;
    if (gNamedPC[Slot] == PC && !wcscmp(gNamedAs[Slot], Name)) return;
    wchar_t Buf[64];
    wcsncpy_s(Buf, Name, _TRUNCATE);
    FString S = { Buf, (int32_t)wcslen(Buf) + 1, (int32_t)wcslen(Buf) + 1 };
    pServerChangeName(PC, &S);
    gNamedPC[Slot] = PC;
    wcsncpy_s(gNamedAs[Slot], Name, _TRUNCATE);
    UTSplit_Log(L"net: P%d name \"%s\" sent to the server (ServerChangeName on PC %p)", Slot, Buf, PC);
}

static void Call(PCVoid_t Rpc, PCVoid_t Impl, void* PC, const wchar_t* What)
{
    if (!PC) return;
    bool Remote = gMode == UTS_NM_CLIENT;
    PCVoid_t F = Remote ? Rpc : Impl;
    if (!F) F = Impl ? Impl : Rpc;
    if (!F) { UTSplit_Log(L"net: %s NOT CALLED: export missing (see \"net: MISSING export\" at startup)", What); return; }
    if (Remote) UTSplit_Log(L"net: %s via RPC (client) on PC %p", What, PC);
    F(PC);
}
void Net_ServerSuicide(void* PC) { Call(pSuicideRpc, pSuicideImpl, PC, L"ServerSuicide"); }
void Net_ServerSwitchTeam(void* PC) { Call(pTeamRpc, pTeamImpl, PC, L"ServerSwitchTeam"); }
void Net_ServerToggleWarmup(void* PC) { Call(pWarmupRpc, pWarmupImpl, PC, L"ServerToggleWarmup"); }
void Net_ServerRestartPlayer(void* PC) { Call(pRestartRpc, pRestartImpl, PC, L"ServerRestartPlayer"); }

bool Net_ServerTravel(const wchar_t* Url)
{
    if (!gReady || !gWorld || !Url) return false;
    wchar_t Buf[800];
    _snwprintf_s(Buf, _countof(Buf), _TRUNCATE, L"%s%s", Url, wcsstr(Url, L"?listen") ? L"" : L"?listen");
    FString S = { Buf, (int32_t)wcslen(Buf) + 1, (int32_t)wcslen(Buf) + 1 };
    bool R = pServerTravel(gWorld, &S, true, false);
    UTSplit_Log(L"net: ServerTravel(\"%s\", absolute) -> %d", Buf, R ? 1 : 0);
    return R;
}
