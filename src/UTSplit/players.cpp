// UTSplit M1 T2 â€” player slots, join / leave state machine, re-add after travel, join hint, notes.
// DESIGN.md Â§2. Slots P1..P4 are sparse and never renumber. A slot owns one ControllerId (the engine id after the kbm
// offset: pad n -> n+1 with -utsplit_p1=kbm, pad n -> n with -utsplit_p1=pad). P1 = the game instance's first player.
//
// M1 T4: hold A reserves the slot and opens the profile picker (overlay, drawn in P1's view); accept creates the player
// on the next Tick and applies the profile (profiles.cpp); B/Start cancels and nothing is created.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "players.h"
#include "input.h"
#include "overlay.h"
#include "profiles.h"
#include "net.h"
#include "settings.h"

typedef void* (*GIFindLocalPlayer_t)(void* GameInstance, int ControllerId);
typedef void* (*GIGetFirstGamePlayer_t)(void* GameInstance);
typedef int   (*LPGetControllerId_t)(void* LocalPlayer);
typedef bool  (*UTLPIsMenuGame_t)(void* LocalPlayer);
typedef void* (*WorldGetGameState_t)(const void* World);

static GIFindLocalPlayer_t    pFindLocalPlayer;
static GIGetFirstGamePlayer_t pGetFirstGamePlayer;
static LPGetControllerId_t    pGetControllerId;
static UTLPIsMenuGame_t       pIsMenuGame;
static WorldGetGameState_t    pGetGameState;
typedef void* (*CtlGetPawn_t)(const void* Controller);
static CtlGetPawn_t           pGetPawn;            // 0.0.0.12: Start hint once the player's pawn exists
static bool                   gStartHintDone[UTS_MAX_SLOTS + 1];   // once per launch per slot

// Options
static bool gEnabled = false;
static int  gPadOffset = 1;
static int  gJoinHoldMs = 700;      // -utsplit_joinhold=<ms> (0 = a press joins)
static int  gJoinKey = PK_A;        // -utsplit_joinbutton=<EKeys name or A/B/X/Y/LB/RB/Back/Start>
static int  gLeaveHoldMs = 2000;    // -utsplit_leavehold=<ms>
static int  gMaxPlayers = UTS_MAX_SLOTS;   // 0.0.0.20: fixed at 4 (UE 4.15 XInput reads 4 pads); -utsplit_max=<1..4> is a hidden test switch
static int  gHintMode = 1;          // -utsplit_joinhint=0 off | 1 when a pad is used (default) | 2 for 10 s at level start

struct FSlotInfo
{
    bool  Used;
    bool  Missing;         // local player gone during travel: re-create on the next match
    int   ControllerId;
    void* LP;
    ULONGLONG JoinMs;
    // 0.0.0.21 pad loss (DESIGN §2.3). Not `Missing`: that one means "no local player" (Players_SlotLP, HostSlot, travel
    // re-add); a player whose pad is gone keeps its local player and its view.
    bool  PadLost;         // its XInput slot read empty for >= kPadLossDebounceMs: waits for any press on a free pad
    ULONGLONG LostMs;
    int   LostPad;         // raw XInput slot it lost (log only)
};
static FSlotInfo gSlot[UTS_MAX_SLOTS + 1];   // [1..4]

struct FPadJoin
{
    bool      JoinArmed;      // join key pressed on an unowned pad, nothing else pressed since
    bool      JoinFire;       // hold reached: Tick performs the join
    bool      LeaveArmed;
    ULONGLONG LeaveStartMs;
    bool      LeaveFire;
    bool      StartSwallowLogged;
};
static FPadJoin gPadJ[UTS_MAX_PADS];

// Leave requests from the overlay ("Leave game" confirmed), done in Players_Tick
static bool gLeaveReq[UTS_MAX_SLOTS + 1];

// Join reservations: the picker is open for that slot; no player exists yet (DESIGN 2.2)
struct FReserve { bool Active; int Pad; int Cid; bool Accept; int Prof; ULONGLONG Ms; };
static FReserve gRes[UTS_MAX_SLOTS + 1];

// Pending reservation while CreateLocalPlayer runs (GetNickname is called inside it)
static int gPendingSlot = 0, gPendingCid = -1;

// World / match tracking
static void*     gWorld = nullptr;
static ULONGLONG gWorldMs = 0;
static bool      gMenuWorld = true;
static bool      gMatchUp = false;
static bool      gTravelPending = false;   // world changed; re-add missing slots once the next match is up
static void*     gGI = nullptr;

// Synthetic holds (utsplit.hold)
struct FHold { bool Active; int Pad; int Keys[4]; int NumKeys; ULONGLONG ReleaseMs; bool ViaEngine; };
static FHold gHolds[8];

// Notes (overlay API)
struct FNote { wchar_t Text[128]; ULONGLONG UntilMs; };
static FNote gNotes[UTS_MAX_SLOTS + 1];

// Hint decision log
static wchar_t gHintLast[UTS_MAX_PADS + 1][96];

// 0.0.0.17 dynamic Player 1 pad (pad mode only, DESIGN §2.1). Our pad tables stay indexed by the raw XInput slot the engine
// reports; gCidOfSlot maps a raw slot to the ControllerId the engine (and our slot table) uses for it. It starts as the
// identity and only ever changes by swapping Player 1's id 0 with the slot that takes over P1 (an unowned slot), so an
// id that belongs to a joined player never moves. Until a pad presses Start or A (gP1Assigned false) no pad is P1: the
// slot that currently holds id 0 is treated as a pad without a player.
static int  gCidOfSlot[UTS_MAX_PADS] = { 0, 1, 2, 3, 4, 5, 6, 7 };
static bool gP1Assigned = false;
static int  gP1Slot = -1;
static int  gP1Choice = -1;   // settings row "Player 1 pad": -1 first to press, 0..3 that XInput slot
static void AssignP1(int Pad, const wchar_t* Why);

// 0.0.0.21 pad loss for players 2-4 (DESIGN §2.3, reference §1.4 auto-heal, AQtion cl_splitPadGrace). A raw slot that was
// present while it belonged to P2..P4 and then reads empty starts a timer; still empty after kPadLossDebounceMs (this box's
// 8BitDo receivers read idle slots as empty for a moment) = the player's pad is lost. The first press on a pad without a
// player or picker then takes the slot map entry of that player's ControllerId (the AssignP1 mechanism for any id), so UT's
// own routing keeps working. "Lost pad: Remove after 30 s" (Splitscreen settings) removes a player whose pad never returns.
static const ULONGLONG kPadLossDebounceMs = 2000;
static const ULONGLONG kPadLostGraceMs = 30000;
static ULONGLONG gPadGoneMs[UTS_MAX_PADS];   // a player's raw slot read empty at this time (0 = not timing)
static bool      gLostRemove = false;         // settings row "Lost pad": false Wait for a pad, true Remove after 30 s

// ---------------------------------------------------------------------------
static int ParseInt(const wchar_t* CmdLine, const wchar_t* Key, int Default)
{
    const wchar_t* P = CmdLine;
    size_t L = wcslen(Key);
    while ((P = wcsstr(P, Key)) != nullptr)
    {
        if ((P == CmdLine || P[-1] == L' ' || P[-1] == L'"') && P[L] == L'=') return (int)wcstol(P + L + 1, nullptr, 10);
        P += L;
    }
    return Default;
}

static void ParseStr(const wchar_t* CmdLine, const wchar_t* Key, wchar_t* Out, size_t OutCount)
{
    Out[0] = 0;
    const wchar_t* P = CmdLine;
    size_t L = wcslen(Key);
    while ((P = wcsstr(P, Key)) != nullptr)
    {
        if ((P == CmdLine || P[-1] == L' ' || P[-1] == L'"') && P[L] == L'=')
        {
            const wchar_t* V = P + L + 1;
            size_t N = 0;
            while (V[N] && V[N] != L' ' && V[N] != L'"' && N + 1 < OutCount) { Out[N] = V[N]; ++N; }
            Out[N] = 0;
            return;
        }
        P += L;
    }
}

template <typename T>
static bool Res(T& Out, const wchar_t* ModName, const char* Name)
{
    HMODULE M = GetModuleHandleW(ModName);
    Out = M ? (T)GetProcAddress(M, Name) : nullptr;
    if (!Out) UTSplit_Log(L"players: MISSING export %S", Name);
    return Out != nullptr;
}

void Players_Init(const wchar_t* CmdLine, int WantPlayers, int PadOffset)
{
    gPadOffset = PadOffset;
    for (int i = 0; i < UTS_MAX_PADS; ++i) gCidOfSlot[i] = gPadOffset ? i + 1 : i;   // 0.0.0.21: kbm raw pad n -> player id n+1
    gLostRemove = Settings_LostPadRemove();
    const wchar_t* Eng = L"UE4-Engine-Win64-Shipping.dll";
    const wchar_t* UT = L"UE4-UnrealTournament-Win64-Shipping.dll";
    bool Ok = true;
    Ok &= Res(pFindLocalPlayer, Eng, "?FindLocalPlayerFromControllerId@UGameInstance@@QEBAPEAVULocalPlayer@@H@Z");
    Ok &= Res(pGetFirstGamePlayer, Eng, "?GetFirstGamePlayer@UGameInstance@@QEBAPEAVULocalPlayer@@XZ");
    Ok &= Res(pGetControllerId, Eng, "?GetControllerId@ULocalPlayer@@QEBAHXZ");
    Ok &= Res(pGetGameState, Eng, "?GetGameState@UWorld@@QEBAPEAVAGameStateBase@@XZ");
    Ok &= Res(pIsMenuGame, UT, "?IsMenuGame@UUTLocalPlayer@@UEAA_NXZ");
    Res(pGetPawn, Eng, "?GetPawn@AController@@QEBAPEAVAPawn@@XZ");   // optional: no Start hint without it

    gJoinHoldMs = ParseInt(CmdLine, L"-utsplit_joinhold", 700);
    if (gJoinHoldMs < 0) gJoinHoldMs = 0;
    if (gJoinHoldMs > 5000) gJoinHoldMs = 5000;
    gLeaveHoldMs = ParseInt(CmdLine, L"-utsplit_leavehold", 2000);
    if (gLeaveHoldMs < 250) gLeaveHoldMs = 250;
    if (gLeaveHoldMs > 10000) gLeaveHoldMs = 10000;
    gMaxPlayers = ParseInt(CmdLine, L"-utsplit_max", UTS_MAX_SLOTS);
    if (gMaxPlayers < 1) gMaxPlayers = 1;
    if (gMaxPlayers > UTS_MAX_SLOTS) gMaxPlayers = UTS_MAX_SLOTS;
    gHintMode = ParseInt(CmdLine, L"-utsplit_joinhint", 1);
    wchar_t Btn[64];
    ParseStr(CmdLine, L"-utsplit_joinbutton", Btn, _countof(Btn));
    if (Btn[0])
    {
        int K = Input_KeyFromName(Btn);
        if (K >= PK_NUM_AXES) gJoinKey = K;
        else UTSplit_Log(L"players: unknown -utsplit_joinbutton=%s; using A", Btn);
    }
    gEnabled = Ok && WantPlayers >= 1 && ParseInt(CmdLine, L"-utsplit_join", 1) != 0;
    // 0.0.0.17: Player 1's pad in pad mode: the first pad to press Start or A, or the slot fixed in Splitscreen settings
    // (-utsplit_p1pad=<0..3|first> overrides it for one run).
    wchar_t P1Pad[16];
    ParseStr(CmdLine, L"-utsplit_p1pad", P1Pad, _countof(P1Pad));
    gP1Choice = P1Pad[0] ? (iswdigit(P1Pad[0]) ? (int)wcstol(P1Pad, nullptr, 10) : -1) : (WantPlayers >= 1 ? Settings_P1PadChoice() : -1);
    if (gP1Choice > 3) gP1Choice = -1;
    if (gEnabled && !gPadOffset)
    {
        UTSplit_Log(L"players: P1 pad: %s%s", gP1Choice >= 0 ? L"fixed XInput slot " : L"the first pad to press Start or A",
                    gP1Choice >= 0 ? (gP1Choice == 0 ? L"0" : gP1Choice == 1 ? L"1" : gP1Choice == 2 ? L"2" : L"3") : L"");
        if (gP1Choice >= 0) AssignP1(gP1Choice, P1Pad[0] ? L"-utsplit_p1pad" : L"Splitscreen settings");
    }
    UTSplit_Log(L"players: join %s; button %s (%s) hold %d ms; leave Back+Start %d ms; max %d; hint mode %d; pads %s",
                gEnabled ? L"ON" : L"off", Input_KeyName(gJoinKey), Input_KeyLabel(gJoinKey), gJoinHoldMs, gLeaveHoldMs,
                gMaxPlayers, gHintMode, gPadOffset ? L"kbm offset (pad n -> ControllerId n+1)" : L"pad 0 = P1");
}

bool Players_Enabled() { return gEnabled; }
void* Players_SlotLP(int Slot)
{
    if (Slot < 1 || Slot > UTS_MAX_SLOTS || !gSlot[Slot].Used || gSlot[Slot].Missing) return nullptr;
    return gSlot[Slot].LP;
}
int Players_SlotPad(int Slot)
{
    if (Slot < 1 || Slot > UTS_MAX_SLOTS || !gSlot[Slot].Used) return -1;
    // 0.0.0.21: one slot map for both modes (kbm: raw pad n starts at player id n+1; a pad reclaim can move it)
    if (!gPadOffset && Slot == 1 && !gP1Assigned) return -1;   // 0.0.0.17: no pad is Player 1's yet
    for (int Pad = 0; Pad < UTS_MAX_PADS; ++Pad)
        if (gCidOfSlot[Pad] == gSlot[Slot].ControllerId) return Pad;
    return -1;
}
bool Players_InMenuWorld() { return gMenuWorld; }
bool Players_MatchUp() { return gMatchUp; }
bool Players_P1PadMode() { return gPadOffset == 0; }
int  Players_P1PadSlot() { return (!gPadOffset && gP1Assigned) ? gP1Slot : -1; }
int  Players_EngineControllerId(int Pad)
{
    if (Pad < 0 || Pad >= UTS_MAX_PADS) return Pad;
    // kbm: the engine adds bOffsetPlayerGamepadIds' +1 itself (with more than one local player), so it gets the player id - 1;
    // the identity map gives the raw pad id, exactly as before 0.0.0.21
    return gPadOffset ? gCidOfSlot[Pad] - 1 : gCidOfSlot[Pad];
}
// 0.0.0.10: the slot whose pad menu shows the host pages (Match options, Splitscreen settings). P1 normally; when P1 plays on
// keyboard + mouse (no pad, so no pad menu) the lowest joined pad player, labelled "(host)" by the overlay. 0.0.0.17: also
// while "Player 1 uses: Gamepad" has no P1 pad yet (or it disconnected) and someone has joined.
int Players_HostSlot()
{
    if (!gPadOffset && gP1Assigned) return 1;
    for (int s = 2; s <= UTS_MAX_SLOTS; ++s)
        if (gSlot[s].Used && !gSlot[s].Missing && gSlot[s].LP) return s;
    return 1;
}

void Players_GetOptions(FUTSJoinOptions* Out)
{
    if (!Out) return;
    Out->JoinKey = gJoinKey; Out->JoinHoldMs = gJoinHoldMs; Out->HintMode = gHintMode; Out->MaxPlayers = gMaxPlayers;
    Out->LeaveHoldMs = gLeaveHoldMs;
}

void Players_SetOptions(const FUTSJoinOptions& In)
{
    if (In.JoinKey >= PK_NUM_AXES && In.JoinKey < PK_COUNT) gJoinKey = In.JoinKey;
    gJoinHoldMs = In.JoinHoldMs < 0 ? 0 : (In.JoinHoldMs > 5000 ? 5000 : In.JoinHoldMs);
    gHintMode = (In.HintMode >= 0 && In.HintMode <= 2) ? In.HintMode : 1;
    gMaxPlayers = In.MaxPlayers < 1 ? 1 : (In.MaxPlayers > UTS_MAX_SLOTS ? UTS_MAX_SLOTS : In.MaxPlayers);
    if (In.LeaveHoldMs >= 250 && In.LeaveHoldMs <= 10000) gLeaveHoldMs = In.LeaveHoldMs;
    for (FPadJoin& J : gPadJ) { J.JoinArmed = false; J.JoinFire = false; }   // a half-done gesture does not carry over
    UTSplit_Log(L"players: options now: join button %s, %s %d ms, hint mode %d, max %d players, leave %d ms",
                Input_KeyLabel(gJoinKey), gJoinHoldMs ? L"hold" : L"press", gJoinHoldMs, gHintMode, gMaxPlayers, gLeaveHoldMs);
}
int  Players_EffectiveControllerId(int Pad)
{
    if (Pad < 0 || Pad >= UTS_MAX_PADS) return gPadOffset ? Pad + 1 : Pad;
    return gCidOfSlot[Pad];   // pad mode: identity + P1 swap; kbm: n+1 (+ pad reclaims, 0.0.0.21)
}

static int SlotOfCid(int Cid)
{
    if (Cid < 0) return 0;
    if (gPendingCid == Cid && gPendingSlot) return gPendingSlot;
    for (int s = 1; s <= UTS_MAX_SLOTS; ++s)
        if (gSlot[s].Used && gSlot[s].ControllerId == Cid) return s;
    return 0;
}

static int LowestFreeSlot()
{
    for (int s = 2; s <= gMaxPlayers; ++s)
        if (!gSlot[s].Used && s != gPendingSlot && !gRes[s].Active) return s;
    return 0;
}

int Players_ReservedSlot(int Pad)
{
    for (int s = 2; s <= UTS_MAX_SLOTS; ++s)
        if (gRes[s].Active && !gRes[s].Accept && gRes[s].Pad == Pad) return s;
    return 0;
}

int Players_OwnerSlot(int Pad)
{
    int Cid = Players_EffectiveControllerId(Pad);
    if (!gPadOffset && !gP1Assigned && Cid == 0) return 0;   // 0.0.0.17: id 0's pad is nobody's until a pad claims P1
    return SlotOfCid(Cid);
}

// 0.0.0.17: make raw XInput slot Pad Player 1's pad: it takes id 0, the slot that held id 0 takes Pad's old id.
static void AssignP1(int Pad, const wchar_t* Why)
{
    if (Pad < 0 || Pad >= UTS_MAX_PADS) return;
    int Old = -1;
    for (int q = 0; q < UTS_MAX_PADS; ++q) if (gCidOfSlot[q] == 0) Old = q;
    int Cid = gCidOfSlot[Pad];
    if (Old >= 0 && Old != Pad) { gCidOfSlot[Old] = Cid; gCidOfSlot[Pad] = 0; }
    gP1Assigned = true;
    gP1Slot = Pad;
    gPadJ[Pad].JoinArmed = gPadJ[Pad].JoinFire = false;
    UTSplit_Log(L"P1 pad = XInput slot %d (%s); engine ControllerId: slot %d -> 0%s", Pad, Why, Pad,
                (Old >= 0 && Old != Pad) ? L", the slot that had 0 gets the old id" : L"");
    if (Old >= 0 && Old != Pad) UTSplit_Log(L"P1 pad: slot %d -> ControllerId %d", Old, Cid);
    wchar_t N[64];
    _snwprintf_s(N, _countof(N), _TRUNCATE, L"Player 1: controller %d", Pad + 1);
    UTSplit_Note(1, N, 3.0f);
}

// 0.0.0.21: the lowest player 2..4 waiting for a pad (reference §1.4: lowest slot first), 0 = none
static int LostSlot()
{
    for (int s = 2; s <= UTS_MAX_SLOTS; ++s)
        if (gSlot[s].Used && gSlot[s].PadLost) return s;
    return 0;
}

static void ClearPadLost(int s)
{
    gSlot[s].PadLost = false; gSlot[s].LostMs = 0; gSlot[s].LostPad = -1;
    gNotes[s].UntilMs = 0;   // the persistent note goes (UTSplit_NoteText); no stale timed note either
}

// 0.0.0.21: the player of slot s takes raw XInput slot NewPad: NewPad gets the player's ControllerId, the slot that had it
// gets NewPad's old id (a swap, so the map stays one id per slot and no other player's id moves).
static void ReclaimPad(int s, int NewPad, const wchar_t* Why)
{
    const int Cid = gSlot[s].ControllerId;
    const int Old = Players_SlotPad(s);
    if (Old >= 0 && Old != NewPad)
    {
        const int D = gCidOfSlot[NewPad];
        gCidOfSlot[Old] = D;
        gCidOfSlot[NewPad] = Cid;
        gPadGoneMs[Old] = 0;
    }
    gPadGoneMs[NewPad] = 0;
    gPadJ[NewPad].JoinArmed = gPadJ[NewPad].JoinFire = false;
    UTSplit_Log(L"P%d pad: slot %d -> slot %d (reconnect)", s, Old, NewPad);
    UTSplit_Log(L"P%d pad: %s after %llu ms; ControllerId %d now on XInput slot %d (engine id %d)", s, Why,
                gSlot[s].LostMs ? GetTickCount64() - gSlot[s].LostMs : 0ull, Cid, NewPad, Players_EngineControllerId(NewPad));
    ClearPadLost(s);
    wchar_t N[64];
    _snwprintf_s(N, _countof(N), _TRUNCATE, L"Player %d: controller %d", s, NewPad + 1);
    UTSplit_Note(s, N, 3.0f);
}

bool Players_OnPadPress(int Pad, int Key)
{
    if (!gEnabled || Pad < 0 || Pad >= 4) return false;
    // 0.0.0.17: "Player 1 uses: Gamepad" without a P1 pad: Start / A claims player 1 first (the press goes on to UT)
    if (!gPadOffset && !gP1Assigned && (Key == PK_Start || Key == PK_A) && (gP1Choice < 0 || Pad == gP1Choice))
    {
        int Cid = gCidOfSlot[Pad];
        if (!(Cid != 0 && (SlotOfCid(Cid) || Players_ReservedSlot(Pad))))   // not another player's pad
        {
            AssignP1(Pad, Key == PK_Start ? L"first to press Start" : L"first to press A");
            return false;
        }
    }
    // 0.0.0.21: a player 2..4 waiting for a pad. Its own pad (XInput gave the slot back) just works again; any press on a pad
    // without a player or picker takes the player over (a reclaim, never a join) and is kept from UT.
    const int Own = Players_OwnerSlot(Pad);
    if (Own >= 2 && gSlot[Own].PadLost) { ReclaimPad(Own, Pad, L"its own slot pressed"); return false; }
    if (Own || Players_ReservedSlot(Pad)) return false;
    if (!gPadOffset && !gP1Assigned && gCidOfSlot[Pad] == 0) return false;   // the would-be P1 pad (id 0) is not a free pad
    const int s = LostSlot();
    if (!s) return false;
    ReclaimPad(s, Pad, L"a free pad pressed");
    return true;
}

void Players_PadConnection(int Pad, bool Connected)
{
    if (Pad < 0 || Pad >= UTS_MAX_PADS) return;
    // 0.0.0.21: players 2..4 (both modes). Only a slot that was present while it was the player's can be lost, so synthetic
    // players without an XInput slot (utsplit.hold / inject runs, -utsplit=N) are never "disconnected".
    const int Own = Players_OwnerSlot(Pad);
    if (Connected)
    {
        gPadGoneMs[Pad] = 0;
        if (Own >= 2 && gSlot[Own].PadLost) ReclaimPad(Own, Pad, L"its own slot reconnected");
    }
    else if (Own >= 2 && gSlot[Own].Used && !gSlot[Own].PadLost)
    {
        gPadGoneMs[Pad] = GetTickCount64();
        UTSplit_Log(L"P%d pad (XInput slot %d) reads empty: lost if still empty in %llu ms", Own, Pad, kPadLossDebounceMs);
    }
    if (Connected || gPadOffset || !gP1Assigned || Pad != gP1Slot) return;
    if (gP1Choice >= 0) { UTSplit_Log(L"P1 pad (XInput slot %d, fixed in settings) disconnected; it stays player 1's", Pad); return; }
    gP1Assigned = false;
    gP1Slot = -1;
    UTSplit_Log(L"P1 pad (XInput slot %d) disconnected: the next pad to press Start or A becomes player 1's", Pad);
    UTSplit_Note(1, L"Player 1's pad is gone: press Start on a pad", 4.0f);
}

void Players_SetLostPadRemove(bool Remove)
{
    if (gLostRemove == Remove) return;
    gLostRemove = Remove;
    ULONGLONG Now = GetTickCount64();
    for (int s = 2; s <= UTS_MAX_SLOTS; ++s)   // the 30 s start when the host picks Remove, not when the pad went
        if (gSlot[s].Used && gSlot[s].PadLost) gSlot[s].LostMs = Now;
    UTSplit_Log(L"players: lost pad -> %s", Remove ? L"remove the player after 30 s" : L"wait for a pad");
}
bool Players_PadLost(int Slot) { return Slot >= 2 && Slot <= UTS_MAX_SLOTS && gSlot[Slot].Used && gSlot[Slot].PadLost; }

void Players_SetP1PadChoice(int Choice)
{
    gP1Choice = (Choice >= 0 && Choice < 4) ? Choice : -1;
    if (gPadOffset) return;
    if (gP1Choice < 0) { UTSplit_Log(L"P1 pad choice: first to press (now %s)", gP1Assigned ? L"kept until it disconnects" : L"none yet"); return; }
    if (gP1Assigned && gP1Slot == gP1Choice) return;
    int Cid = gCidOfSlot[gP1Choice];
    int Other = Cid != 0 ? SlotOfCid(Cid) : 0;
    if (Other >= 2)
    {
        UTSplit_Log(L"P1 pad choice: XInput slot %d is P%d's pad; not moved", gP1Choice, Other);
        UTSplit_Note(1, L"That pad belongs to another player", 3.0f);
        return;
    }
    AssignP1(gP1Choice, L"Splitscreen settings");
}

int Players_SlotForControllerId(int ControllerId)
{
    int S = SlotOfCid(ControllerId);
    return S ? S : LowestFreeSlot();
}

bool Players_ShouldSwallowPad(int Pad)
{
    // kbm mode: pad n belongs to ControllerId n+1. With one local player the engine skips the offset and would route an
    // unowned pad 0 to P1, so swallow unowned pads in a match (UT's Slate menus get pad input elsewhere).
    // 0.0.0.17 pad mode: until a pad claims P1, the slot holding id 0 would drive P1 the same way: swallow it too.
    // 0.0.0.18: buttons (input.cpp HandleKey) and sticks/triggers (HandleAxis) alike.
    if (!gEnabled || gMenuWorld) return false;
    return gPadOffset || (!gP1Assigned && Players_EngineControllerId(Pad) == 0);
}

// ---------------------------------------------------------------------------
// Notes
void UTSplit_Note(int Slot, const wchar_t* Text, float Seconds)
{
    if (Slot < 1 || Slot > UTS_MAX_SLOTS || !Text) return;
    wcsncpy_s(gNotes[Slot].Text, Text, _TRUNCATE);
    gNotes[Slot].UntilMs = GetTickCount64() + (ULONGLONG)(Seconds * 1000.0f);
    UTSplit_Log(L"note[P%d] (%.1f s): %s", Slot, Seconds, Text);
}

const wchar_t* UTSplit_NoteText(int Slot)
{
    if (Slot < 1 || Slot > UTS_MAX_SLOTS) return nullptr;
    ULONGLONG Now = GetTickCount64();
    if (Now < gNotes[Slot].UntilMs) return gNotes[Slot].Text;
    if (Slot >= 2 && gSlot[Slot].Used && gSlot[Slot].PadLost)   // 0.0.0.21: persistent while the pad is missing
    {
        static wchar_t Lost[UTS_MAX_SLOTS + 1][96];
        ULONGLONG Gone = Now - gSlot[Slot].LostMs;
        if (gLostRemove && Gone < kPadLostGraceMs)
            _snwprintf_s(Lost[Slot], _countof(Lost[Slot]), _TRUNCATE, L"Controller disconnected: press any button on a free pad (%llu s)",
                         (kPadLostGraceMs - Gone + 999) / 1000);
        else wcscpy_s(Lost[Slot], L"Controller disconnected: press any button on a free pad");
        return Lost[Slot];
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// Join hint (reference Â§1.2). Drawing is the overlay's job; this is the decision.
const wchar_t* UTSplit_JoinHintText(int Pad)
{
    static wchar_t Buf[UTS_MAX_PADS + 1][96];
    if (!gEnabled || gHintMode == 0) return nullptr;
    // 0.0.0.17: "Player 1 uses: Gamepad" with no P1 pad yet: one hint for everybody, at the main menu and in a match.
    const bool P1Wanted = !gPadOffset && !gP1Assigned;
    // 0.0.0.21: with no pad connected the main-menu line also names F1 (opens the Splitscreen page from the keyboard)
    const bool F1Hint = gMenuWorld && UTSplit_OverlayMainMenuReady() && !Input_AnyPadConnected();
    if (P1Wanted && gMenuWorld)
    {
        if (Pad >= 0 || UTSplit_NoteText(1)) return nullptr;
        wcscpy_s(Buf[UTS_MAX_PADS], F1Hint ? L"Press Start to play as Player 1, or press F1 for Splitscreen" : L"Press Start to play as Player 1");
        return Buf[UTS_MAX_PADS];
    }
    if (F1Hint && Pad < 0)   // keyboard + mouse Player 1, no pad yet
    {
        if (UTSplit_NoteText(1)) return nullptr;
        wcscpy_s(Buf[UTS_MAX_PADS], L"Splitscreen: connect pads, or press F1");
        return Buf[UTS_MAX_PADS];
    }
    if (gMenuWorld && Pad >= 0 && Pad < UTS_MAX_PADS)
    {
        // 0.0.0.12: at the main menu a pad without a player only gets told how joining works (join needs a match; DESIGN
        // §2.2). 0.0.0.17: the pad that is player 1's gets none.
        if (Players_OwnerSlot(Pad) == 1) return nullptr;
        const FPadState* P = Input_Pad(Pad);
        ULONGLONG Now = GetTickCount64();
        if (!P || !P->LastRealMs || Now - P->LastRealMs > 10000 || UTSplit_NoteText(1)) return nullptr;
        int Next = 2;
        for (int Q = 0, N = 2; Q < Pad; ++Q)   // number the pads in the order they would join
            if (Players_OwnerSlot(Q) != 1)
                if (const FPadState* O = Input_Pad(Q)) if (O->LastRealMs && Now - O->LastRealMs <= 10000) Next = ++N;
        if (Next > gMaxPlayers) return nullptr;
        _snwprintf_s(Buf[Pad], _countof(Buf[Pad]), _TRUNCATE, L"Player %d: joins in the match (%s %s when the game starts)", Next,
                     gJoinHoldMs > 0 ? L"hold" : L"press", Input_KeyLabel(gJoinKey));
        return Buf[Pad];
    }
    if (!gMatchUp) return nullptr;
    // 0.0.0.21: a player waiting for a pad: a free pad that is used is told it takes that player over (reference §1.4)
    if (const int L = LostSlot())
    {
        if (Pad < 0 || Pad >= UTS_MAX_PADS || gHintMode == 0 || UTSplit_NoteText(1)) return nullptr;
        const FPadState* P = Input_Pad(Pad);
        if (!P || !P->LastRealMs || GetTickCount64() - P->LastRealMs > 10000) return nullptr;
        if (Players_OwnerSlot(Pad) || Players_ReservedSlot(Pad)) return nullptr;
        if (P1Wanted && gCidOfSlot[Pad] == 0) return nullptr;   // the would-be P1 pad does not take a lost player over
        _snwprintf_s(Buf[Pad], _countof(Buf[Pad]), _TRUNCATE, L"Player %d: press any button", L);
        return Buf[Pad];
    }
    int Next = LowestFreeSlot();
    if (!Next) return nullptr;                       // max players: no hint
    if (UTSplit_NoteText(1)) return nullptr;         // a note in P1's view suppresses the hint
    ULONGLONG Now = GetTickCount64();
    const wchar_t* Verb = gJoinHoldMs > 0 ? L"hold" : L"press";
    if (Pad < 0)
    {
        if (gHintMode != 2 || Now - gWorldMs > 12000) return nullptr;   // ~10 s after the match world is up (2 s settle)
        _snwprintf_s(Buf[UTS_MAX_PADS], _countof(Buf[UTS_MAX_PADS]), _TRUNCATE, L"Press %s on a controller to join",
                     Input_KeyLabel(gJoinKey));
        return Buf[UTS_MAX_PADS];
    }
    if (gHintMode != 1 || Pad >= UTS_MAX_PADS) return nullptr;
    const FPadState* P = Input_Pad(Pad);
    if (!P || !P->LastRealMs || Now - P->LastRealMs > 10000) return nullptr;   // real input in the last 10 s only
    if (Players_OwnerSlot(Pad) || Players_ReservedSlot(Pad)) return nullptr;
    if (P1Wanted && Pad < 4)   // 0.0.0.17: the first pad to press Start (or A) becomes player 1, not a joiner
    {
        wcscpy_s(Buf[Pad], L"Press Start to play as Player 1");
        return Buf[Pad];
    }
    if (pFindLocalPlayer && gGI && pFindLocalPlayer(gGI, Players_EffectiveControllerId(Pad))) return nullptr;
    _snwprintf_s(Buf[Pad], _countof(Buf[Pad]), _TRUNCATE, L"Player %d: %s %s to join", Next, Verb, Input_KeyLabel(gJoinKey));
    return Buf[Pad];
}

// ---------------------------------------------------------------------------
// Input state machine (called from the input hooks on the game thread)
bool Players_OnPadKey(int Pad, int Key, int Event, bool Synthetic)
{
    (void)Synthetic;
    if (!gEnabled || Pad < 0 || Pad >= UTS_MAX_PADS) return false;
    FPadJoin& J = gPadJ[Pad];
    int Owner = Players_OwnerSlot(Pad);
    if (Players_ReservedSlot(Pad)) { J.JoinArmed = J.JoinFire = false; return true; }   // its picker owns the pad
    if (Event == 0)
    {
        if (Key == gJoinKey)
        {
            // A fresh press of the join key on an unowned pad arms the join; nothing else may be held.
            const FPadState* P = Input_Pad(Pad);
            bool Others = P && (P->Down & ~(1ull << Key)) != 0;
            J.JoinArmed = !Owner && !Others;
            J.JoinFire = false;
            if (J.JoinArmed && gJoinHoldMs == 0) J.JoinFire = true;
        }
        else if (J.JoinArmed)
        {
            J.JoinArmed = false;   // joinDone latch: another key while holding A never joins
            UTSplit_Log(L"join: pad %d: %s pressed while holding %s; join cancelled until release", Pad, Input_KeyLabel(Key), Input_KeyLabel(gJoinKey));
        }
        // 0.0.0.12: Back+Start is also the menu chord (input.cpp). Only P2..P4 can leave by holding it; for P1 it is the
        // menu only (P1 ends the game from its menu).
        if (Owner >= 2 && (Key == PK_Back || Key == PK_Start) && Input_IsDown(Pad, PK_Back) && Input_IsDown(Pad, PK_Start))
        {
            J.LeaveArmed = true;
            J.LeaveStartMs = GetTickCount64();
            J.LeaveFire = false;
            UTSplit_Log(L"leave: pad %d (P%d): Back+Start held; leaving in %d ms", Pad, Owner, gLeaveHoldMs);
            wchar_t N[80];
            _snwprintf_s(N, _countof(N), _TRUNCATE, L"Keep holding Back+Start to leave (%.0f s)", gLeaveHoldMs / 1000.f);
            UTSplit_Note(Owner, N, gLeaveHoldMs / 1000.f);
        }
    }
    else if (Event == 1)
    {
        if (Key == gJoinKey) { J.JoinArmed = false; J.JoinFire = false; }
        if (Key == PK_Back || Key == PK_Start)
        {
            if (J.LeaveArmed && !J.LeaveFire)
            {
                UTSplit_Log(L"leave: pad %d: released after %llu ms (< %d): stays", Pad, GetTickCount64() - J.LeaveStartMs, gLeaveHoldMs);
                if (Owner >= 1 && Owner <= UTS_MAX_SLOTS) gNotes[Owner].UntilMs = 0;   // the "keep holding" note goes
            }
            J.LeaveArmed = false;
        }
    }
    // Start opens UT's full-window menu (ShowMenu binding) and pauses everyone; extra players must not reach it.
    // (Their own pause menu is the overlay, T3.) P1 keeps UT's menu.
    if (Key == PK_Start && Owner >= 2)
    {
        if (!J.StartSwallowLogged) { UTSplit_Log(L"input: pad %d Start swallowed for P%d (UT's menu stays P1's)", Pad, Owner); J.StartSwallowLogged = true; }
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
static void FreeSlot(int s, const wchar_t* Why)
{
    UTSplit_Log(L"slot P%d freed (ControllerId %d): %s", s, gSlot[s].ControllerId, Why);
    gSlot[s] = FSlotInfo{};
    gLeaveReq[s] = false;
    UTSplit_OverlayClose(s);   // no menu may outlive its player
    Profiles_SlotFreed(s);
}

static void DoJoin(int Pad)
{
    int Cid = Players_EffectiveControllerId(Pad);
    if (!gMatchUp)
    {
        UTSplit_Log(L"join refused (pad %d): join needs player 1 in a match%s", Pad, gMenuWorld ? L" (main menu)" : L" (level loading)");
        UTSplit_Note(1, L"Join needs a match: start a game first", 3.0f);
        return;
    }
    if (SlotOfCid(Cid) || Players_ReservedSlot(Pad) || (pFindLocalPlayer && pFindLocalPlayer(gGI, Cid)))
    {
        UTSplit_Log(L"join: pad %d (ControllerId %d) already has a player or a picker", Pad, Cid);
        return;
    }
    int s = LowestFreeSlot();
    if (!s)
    {
        UTSplit_Log(L"join refused (pad %d): all %d players are in", Pad, gMaxPlayers);
        return;
    }
    const wchar_t* Why = nullptr;
    if (!Net_ClientJoinAllowed(&Why))   // M3: LAN client split-join budget on this connection
    {
        UTSplit_Log(L"join refused (pad %d): %s", Pad, Why);
        UTSplit_Note(1, Why, 4.0f);
        return;
    }
    gRes[s] = FReserve{ true, Pad, Cid, false, -1, GetTickCount64() };
    int Last = Profiles_PadLast(Pad);
    UTSplit_Log(L"join: pad %d held %s %d ms -> P%d reserved (ControllerId %d); picker open (pad's last profile: %s)", Pad,
                Input_KeyLabel(gJoinKey), gJoinHoldMs, s, Cid, Last >= 0 ? Profiles_At(Last)->Name : L"Guest");
    if (!UTSplit_OverlayOpenPicker(s, Last))
    {
        UTSplit_Log(L"join: overlay unavailable; P%d joins as Guest without a picker", s);
        Players_PickerDone(s, -1);
    }
}

void Players_PickerDone(int Slot, int ProfileIndex)
{
    if (Slot < 2 || Slot > UTS_MAX_SLOTS || !gRes[Slot].Active) return;
    gRes[Slot].Accept = true;
    gRes[Slot].Prof = ProfileIndex;
    UTSplit_Log(L"join: P%d picked %s; creating the player on the next tick", Slot,
                (ProfileIndex >= 0 && Profiles_At(ProfileIndex)) ? Profiles_At(ProfileIndex)->Name : L"Guest");
}

void Players_PickerCancel(int Slot, const wchar_t* Why)
{
    if (Slot < 2 || Slot > UTS_MAX_SLOTS || !gRes[Slot].Active) return;
    UTSplit_Log(L"join: P%d cancelled (pad %d, %s): no player created", Slot, gRes[Slot].Pad, Why);
    gRes[Slot] = FReserve{};
    UTSplit_OverlayClose(Slot);
}

static void FinishJoin(int s)
{
    FReserve R = gRes[s];
    gRes[s] = FReserve{};
    UTSplit_OverlayClose(s);
    int Pad = R.Pad, Cid = R.Cid;
    if (!gMatchUp || SlotOfCid(Cid) || (pFindLocalPlayer && pFindLocalPlayer(gGI, Cid)))
    {
        UTSplit_Log(L"join: P%d not created (match down or ControllerId %d taken)", s, Cid);
        return;
    }
    Profiles_AssignSlot(s, R.Prof, false);   // sets the login name (GetNickname) before CreateLocalPlayer
    gPendingSlot = s; gPendingCid = Cid;
    UTSplit_Log(L"join: pad %d -> P%d (ControllerId %d) as \"%s\"", Pad, s, Cid, Profiles_SlotName(s));
    void* LP = UTSplit_AddPlayer(gGI, Cid);
    gPendingSlot = 0; gPendingCid = -1;
    if (!LP)
    {
        UTSplit_Log(L"join FAILED (pad %d): CreateLocalPlayer(%d) returned null", Pad, Cid);
        UTSplit_Note(1, L"Join failed", 3.0f);
        Profiles_SlotFreed(s);
        return;
    }
    gSlot[s].Used = true; gSlot[s].Missing = false; gSlot[s].ControllerId = Cid; gSlot[s].LP = LP; gSlot[s].JoinMs = GetTickCount64();
    Profiles_SetPadLast(Pad, R.Prof);
    Profiles_Watch(s, LP, gGI ? pGetFirstGamePlayer(gGI) : nullptr, false);   // duplicate P1's profile object, apply ours
    wchar_t Msg[64];
    if (R.Prof >= 0) _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"%s joined (player %d)", Profiles_SlotName(s), s);
    else _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"Player %d joined", s);
    UTSplit_Log(L"P%d JOINED: pad %d, ControllerId %d, LP %p, profile %s", s, Pad, Cid, LP, Profiles_SlotName(s));
    UTSplit_Note(s, Msg, 3.0f);
}

static void LeaveSlot(int s, const wchar_t* How)
{
    if (s < 2 || s > UTS_MAX_SLOTS || !gSlot[s].Used || gSlot[s].Missing || !gGI) return;
    int Cid = gSlot[s].ControllerId;
    bool Ok = UTSplit_RemovePlayer(gGI, Cid);
    if (Ok)
    {
        wchar_t Msg[64];
        _snwprintf_s(Msg, _countof(Msg), _TRUNCATE, L"Player %d left", s);
        UTSplit_Log(L"P%d LEFT: ControllerId %d (%s)", s, Cid, How);
        FreeSlot(s, L"left");
        UTSplit_Note(1, Msg, 3.0f);
    }
    else
    {
        UTSplit_Log(L"leave FAILED for P%d (ControllerId %d)", s, Cid);
    }
}

static void DoLeave(int Pad)
{
    int s = Players_OwnerSlot(Pad);
    if (s == 1 || (!s && Players_EffectiveControllerId(Pad) == 0))
    {
        UTSplit_Log(L"leave: pad %d is P1's: P1 cannot leave this way (end the game from its menu)", Pad);
        return;
    }
    if (!s) return;
    wchar_t How[64];
    _snwprintf_s(How, _countof(How), _TRUNCATE, L"pad %d Back+Start %d ms", Pad, gLeaveHoldMs);
    LeaveSlot(s, How);
}

void Players_RequestLeave(int Slot)
{
    if (Slot < 2 || Slot > UTS_MAX_SLOTS || !gSlot[Slot].Used)
    {
        UTSplit_Log(L"leave request for P%d ignored (%s)", Slot, Slot == 1 ? L"P1 ends the game instead" : L"no player");
        return;
    }
    gLeaveReq[Slot] = true;
    UTSplit_Log(L"leave: P%d requested from its menu; removing on the next tick", Slot);
}

int Players_SlotForLocalPlayer(void* LP)
{
    if (!LP) return 0;
    for (int s = 1; s <= UTS_MAX_SLOTS; ++s)
        if (gSlot[s].Used && gSlot[s].LP == LP) return s;
    int Cid = pGetControllerId ? pGetControllerId(LP) : -1;
    int s = SlotOfCid(Cid);
    if (s) return s;
    if (gGI && pGetFirstGamePlayer && pGetFirstGamePlayer(gGI) == LP) return 1;
    return 0;
}

// Overlay join-hint provider: the hint is drawn only in P1's view (bottom centre), while the decision says so.
static const wchar_t* HintForSlot(int Slot)
{
    if (Slot != 1) return nullptr;
    for (int Pad = 0; Pad < UTS_MAX_PADS; ++Pad)
        if (const wchar_t* T = UTSplit_JoinHintText(Pad)) return T;
    return UTSplit_JoinHintText(-1);
}

void Players_WireOverlay()
{
    gUTSplitSlotForLocalPlayer = &Players_SlotForLocalPlayer;
    gUTSplitLeaveHandler = &Players_RequestLeave;
    gUTSplitJoinHintProvider = &HintForSlot;
    UTSplit_Log(L"players: overlay wired (slot by LP/ControllerId, leave -> RemoveLocalPlayer, hint in P1's view)");
}

// Track local players the engine has (pre-joined via -utsplit=N, utsplit.add, re-added after travel).
static void Reconcile(void* GI, void* LP0)
{
    gSlot[1].Used = true; gSlot[1].LP = LP0; gSlot[1].ControllerId = pGetControllerId(LP0);
    bool Stable = gMatchUp && !gTravelPending;
    for (int s = 2; s <= UTS_MAX_SLOTS; ++s)
    {
        FSlotInfo& S = gSlot[s];
        if (!S.Used) continue;
        void* LP = pFindLocalPlayer(GI, S.ControllerId);
        if (LP) { if (S.Missing) UTSplit_Log(L"P%d is back (LP %p)", s, LP); S.LP = LP; S.Missing = false; continue; }
        if (S.Missing) continue;
        if (Stable) FreeSlot(s, L"local player removed");
        else { S.Missing = true; UTSplit_Log(L"P%d (ControllerId %d): local player gone during travel; will re-add on the next match", s, S.ControllerId); }
    }
    for (int Cid = 0; Cid < 8; ++Cid)
    {
        void* LP = pFindLocalPlayer(GI, Cid);
        if (!LP || LP == LP0 || SlotOfCid(Cid)) continue;
        int s = LowestFreeSlot();
        if (!s) { UTSplit_Log(L"players: ControllerId %d has a local player but no slot is free", Cid); continue; }
        gSlot[s].Used = true; gSlot[s].Missing = false; gSlot[s].ControllerId = Cid; gSlot[s].LP = LP; gSlot[s].JoinMs = GetTickCount64();
        UTSplit_Log(L"P%d adopted: ControllerId %d, LP %p", s, Cid, LP);
    }
}

void Players_Tick(void* ViewportClient, void* GI, void* World)
{
    if (!gEnabled || !GI || !World) return;
    Input_SetViewportClient(ViewportClient);
    gGI = GI;
    ULONGLONG Now = GetTickCount64();
    void* LP0 = pGetFirstGamePlayer(GI);
    if (!LP0 || !*(void**)((uint8_t*)LP0 + 0x30 /*UPlayer::PlayerController*/)) return;   // as S2: IsMenuGame needs a live world
    bool Menu = pIsMenuGame(LP0);

    if (World != gWorld)
    {
        UTSplit_Log(L"players: world %p -> %p (%s)", gWorld, World, Menu ? L"menu" : L"game");
        if (gWorld) gTravelPending = true;
        gWorld = World; gWorldMs = Now; gMatchUp = false;
    }
    if (Menu != gMenuWorld)
    {
        gMenuWorld = Menu;
        if (Menu)
        {
            for (int s = 2; s <= UTS_MAX_SLOTS; ++s)
                if (gSlot[s].Used) FreeSlot(s, L"back at the main menu");
            if (gPadOffset)   // 0.0.0.21: pad reclaims are undone with the players (kbm: raw pad n -> player id n+1 again)
                for (int i = 0; i < UTS_MAX_PADS; ++i) gCidOfSlot[i] = i + 1;
            memset(gPadGoneMs, 0, sizeof(gPadGoneMs));
        }
    }
    bool Up = !Menu && pGetGameState(World) && Now - gWorldMs >= 2000;
    if (Up != gMatchUp)
    {
        gMatchUp = Up;
        UTSplit_Log(L"players: match %s", Up ? L"up (join allowed)" : L"down (join refused)");
    }

    Reconcile(GI, LP0);
    Input_XTick(gMenuWorld);   // 0.0.0.17: XInput slots 0..3 (main-menu input, P1 pad connection, pad cursor state)

    // 0.0.0.21: pad loss for players 2..4 (debounced), and "Lost pad: Remove after 30 s"
    for (int Pad = 0; Pad < UTS_MAX_PADS; ++Pad)
    {
        if (!gPadGoneMs[Pad] || Now - gPadGoneMs[Pad] < kPadLossDebounceMs) continue;
        const ULONGLONG GoneMs = Now - gPadGoneMs[Pad];
        gPadGoneMs[Pad] = 0;
        const int s = Players_OwnerSlot(Pad);
        if (s < 2 || !gSlot[s].Used || gSlot[s].PadLost) continue;
        gSlot[s].PadLost = true; gSlot[s].LostMs = Now; gSlot[s].LostPad = Pad;
        if (UTSplit_OverlayIsOpen(s)) UTSplit_OverlayClose(s);   // nobody can drive its menu now
        UTSplit_Log(L"P%d pad LOST: XInput slot %d empty for %llu ms; waiting for a press on a free pad%s", s, Pad, GoneMs,
                    gLostRemove ? L" (removed after 30 s: Lost pad setting)" : L"");
    }
    for (int s = 2; s <= UTS_MAX_SLOTS; ++s)
    {
        FSlotInfo& S = gSlot[s];
        if (!gLostRemove || !S.Used || !S.PadLost || S.Missing || !S.LP || Now - S.LostMs < kPadLostGraceMs) continue;
        UTSplit_Log(L"P%d: pad lost for %llu ms (Lost pad: Remove after 30 s): removing", s, Now - S.LostMs);
        LeaveSlot(s, L"pad lost 30 s");
    }

    // Join pickers: create accepted players; drop reservations when the match goes away.
    for (int s = 2; s <= UTS_MAX_SLOTS; ++s)
    {
        if (!gRes[s].Active) continue;
        if (!gMatchUp) Players_PickerCancel(s, L"match not up");
        else if (gRes[s].Accept) FinishJoin(s);
    }
    // Profiles: every extra player owns a UUTProfileSettings and its settings follow it through travel.
    for (int s = 2; s <= UTS_MAX_SLOTS; ++s)
        if (gSlot[s].Used && !gSlot[s].Missing && gSlot[s].LP) Profiles_Watch(s, gSlot[s].LP, LP0, false);
    Profiles_Tick();

    // Re-add players that were lost in travel, once the next match is up.
    if (gTravelPending && gMatchUp)
    {
        gTravelPending = false;
        for (int s = 2; s <= UTS_MAX_SLOTS; ++s)
        {
            FSlotInfo& S = gSlot[s];
            if (!S.Used) continue;
            if (!S.Missing) { UTSplit_Log(L"travel: P%d kept its local player (ControllerId %d)", s, S.ControllerId); continue; }
            gPendingSlot = s; gPendingCid = S.ControllerId;
            void* LP = UTSplit_AddPlayer(GI, S.ControllerId);
            gPendingSlot = 0; gPendingCid = -1;
            if (LP) { S.LP = LP; S.Missing = false; UTSplit_Log(L"travel: P%d re-added (ControllerId %d, LP %p)", s, S.ControllerId, LP); }
            else FreeSlot(s, L"re-add after travel failed");
        }
    }

    // 0.0.0.12: Start hint, the first time each pad player's pawn exists in a match (per launch); join hint Off = none.
    // Waits for that player's own notes (e.g. "Player 2 joined") to end first.
    if (gMatchUp && gHintMode != 0 && pGetPawn)
    {
        for (int s = 1; s <= UTS_MAX_SLOTS; ++s)
        {
            if (gStartHintDone[s] || !gSlot[s].Used || gSlot[s].Missing || !gSlot[s].LP || Players_SlotPad(s) < 0) continue;
            void* PC = *(void**)((uint8_t*)gSlot[s].LP + 0x30 /*UPlayer::PlayerController*/);
            if (!PC || !pGetPawn(PC) || UTSplit_NoteText(s)) continue;
            gStartHintDone[s] = true;
            wchar_t N[128];
            if (s == 1) wcscpy_s(N, L"Start: your menu  |  Back+Start: your menu");
            else _snwprintf_s(N, _countof(N), _TRUNCATE, L"Start: your menu  |  Back+Start: your menu (hold %.0f s to leave)", gLeaveHoldMs / 1000.f);
            UTSplit_Note(s, N, 5.0f);
            UTSplit_Log(L"hint[start]: P%d (pad %d) pawn up: Start hint shown once", s, Players_SlotPad(s));
        }
    }

    // Leave requests from the overlay menus
    for (int s = 2; s <= UTS_MAX_SLOTS; ++s)
        if (gLeaveReq[s]) { gLeaveReq[s] = false; LeaveSlot(s, L"menu: Leave game"); }

    // Synthetic hold releases
    for (FHold& H : gHolds)
    {
        if (!H.Active || Now < H.ReleaseMs) continue;
        H.Active = false;
        for (int i = H.NumKeys - 1; i >= 0; --i) Input_SyntheticKey(H.Pad, H.Keys[i], false, H.ViaEngine);
    }

    // Hold timers
    for (int Pad = 0; Pad < UTS_MAX_PADS; ++Pad)
    {
        FPadJoin& J = gPadJ[Pad];
        const FPadState* P = Input_Pad(Pad);
        if (J.JoinArmed && !J.JoinFire && Input_IsDown(Pad, gJoinKey) && Now - P->DownMs[gJoinKey] >= (ULONGLONG)gJoinHoldMs)
            J.JoinFire = true;
        if (J.JoinFire)
        {
            J.JoinFire = false; J.JoinArmed = false;   // latch until release
            DoJoin(Pad);
        }
        if (J.LeaveArmed && !J.LeaveFire && Now - J.LeaveStartMs >= (ULONGLONG)gLeaveHoldMs)
        {
            J.LeaveFire = true; J.LeaveArmed = false;
            DoLeave(Pad);
        }
        if (J.StartSwallowLogged && !Players_OwnerSlot(Pad)) J.StartSwallowLogged = false;
    }

    // Join hint decisions (logged on change)
    for (int Pad = -1; Pad < UTS_MAX_PADS; ++Pad)
    {
        const wchar_t* T = UTSplit_JoinHintText(Pad);
        wchar_t* Last = gHintLast[Pad < 0 ? UTS_MAX_PADS : Pad];
        const wchar_t* Cur = T ? T : L"";
        if (wcscmp(Cur, Last) != 0)
        {
            if (Pad < 0) UTSplit_Log(L"hint[general]: %s", T ? T : L"(none)");
            else UTSplit_Log(L"hint[pad %d]: %s", Pad, T ? T : L"(none)");
            wcsncpy_s(Last, 96, Cur, _TRUNCATE);
        }
    }
}

// ---------------------------------------------------------------------------
// Console: utsplit.key <pad> <Key> <0|1> | utsplit.axis <pad> <Key> <value> |
//          utsplit.hold <pad> <ms> <Key[+Key...]> [engine|direct] | utsplit.inject <pad> <Key> <0|1> | utsplit.players
static bool StartsWithI(const wchar_t* S, const wchar_t* Prefix) { return _wcsnicmp(S, Prefix, wcslen(Prefix)) == 0; }

static int NextTokens(const wchar_t* S, wchar_t Tok[][64], int Max)
{
    int N = 0;
    while (*S && N < Max)
    {
        while (*S == L' ') ++S;
        if (!*S) break;
        int i = 0;
        while (*S && *S != L' ' && i < 63) Tok[N][i++] = *S++;
        Tok[N][i] = 0;
        while (*S && *S != L' ') ++S;
        ++N;
    }
    return N;
}

bool Players_Exec(const wchar_t* Rest)
{
    wchar_t T[8][64];
    if (StartsWithI(Rest, L"players"))
    {
        for (int s = 1; s <= UTS_MAX_SLOTS; ++s)
            UTSplit_Log(L"players: P%d used=%d missing=%d ControllerId=%d LP=%p profile=%s reserved=%d pad=%d padlost=%d", s, gSlot[s].Used,
                        gSlot[s].Missing, gSlot[s].ControllerId, gSlot[s].LP, gSlot[s].Used ? Profiles_SlotName(s) : L"-",
                        gRes[s].Active ? 1 : 0, Players_SlotPad(s), gSlot[s].PadLost ? 1 : 0);
        UTSplit_Log(L"players: P1 pad %s (slot %d, choice %d); player ids by XInput slot 0..3: %d %d %d %d (engine ids %d %d %d %d); lost pad: %s",
                    gPadOffset ? L"n/a (keyboard+mouse P1)" : gP1Assigned ? L"assigned" : L"none yet", gP1Slot, gP1Choice,
                    Players_EffectiveControllerId(0), Players_EffectiveControllerId(1), Players_EffectiveControllerId(2), Players_EffectiveControllerId(3),
                    Players_EngineControllerId(0), Players_EngineControllerId(1), Players_EngineControllerId(2), Players_EngineControllerId(3),
                    gLostRemove ? L"remove after 30 s" : L"wait");
        return true;
    }
    bool IsKey = StartsWithI(Rest, L"key ") || StartsWithI(Rest, L"inject ");
    if (IsKey)
    {
        bool Engine = StartsWithI(Rest, L"inject ");
        int N = NextTokens(Rest + (Engine ? 7 : 4), T, 3);
        int K = N >= 2 ? Input_KeyFromName(T[1]) : -1;
        if (N < 3 || K < PK_NUM_AXES) { UTSplit_Log(L"usage: utsplit.%s <pad> <Gamepad_* button> <0|1>", Engine ? L"inject" : L"key"); return true; }
        Input_SyntheticKey((int)wcstol(T[0], nullptr, 10), K, wcstol(T[2], nullptr, 10) != 0, Engine);
        return true;
    }
    if (StartsWithI(Rest, L"axis "))
    {
        int N = NextTokens(Rest + 5, T, 3);
        int K = N >= 2 ? Input_KeyFromName(T[1]) : -1;
        if (N < 3 || K < 0 || K >= PK_NUM_AXES) { UTSplit_Log(L"usage: utsplit.axis <pad> <Gamepad_LeftX|...> <value>"); return true; }
        Input_SyntheticAxis((int)wcstol(T[0], nullptr, 10), K, (float)wcstod(T[2], nullptr));
        return true;
    }
    if (StartsWithI(Rest, L"hold "))
    {
        int N = NextTokens(Rest + 5, T, 4);
        if (N < 3) { UTSplit_Log(L"usage: utsplit.hold <pad> <ms> <Key[+Key...]> [engine|direct]"); return true; }
        FHold* H = nullptr;
        for (FHold& X : gHolds) if (!X.Active) { H = &X; break; }
        if (!H) { UTSplit_Log(L"utsplit.hold: too many holds"); return true; }
        H->Pad = (int)wcstol(T[0], nullptr, 10);
        int Ms = (int)wcstol(T[1], nullptr, 10);
        H->ViaEngine = !(N >= 4 && _wcsicmp(T[3], L"direct") == 0);
        H->NumKeys = 0;
        wchar_t* Ctx = nullptr;
        for (wchar_t* K = wcstok_s(T[2], L"+", &Ctx); K && H->NumKeys < 4; K = wcstok_s(nullptr, L"+", &Ctx))
        {
            int Idx = Input_KeyFromName(K);
            if (Idx < PK_NUM_AXES) { UTSplit_Log(L"utsplit.hold: unknown button %s", K); return true; }
            H->Keys[H->NumKeys++] = Idx;
        }
        UTSplit_Log(L"utsplit.hold: pad %d, %d ms, %d key(s), %s", H->Pad, Ms, H->NumKeys, H->ViaEngine ? L"via engine InputKey" : L"direct");
        for (int i = 0; i < H->NumKeys; ++i) Input_SyntheticKey(H->Pad, H->Keys[i], true, H->ViaEngine);
        H->ReleaseMs = GetTickCount64() + (ULONGLONG)(Ms > 0 ? Ms : 0);
        H->Active = true;
        return true;
    }
    return false;
}
