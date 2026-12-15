// UTSplit — header-free UE 4.15 plugin module for Unreal Tournament 4 (CL 3525360).
// S1: add extra local players (splitscreen) via UGameInstance::CreateLocalPlayer.
// S2: gamepad offset (GameMapsSettings CDO), auto match start, per-player names, scripted commands.
//
// No UE headers: engine/game functions are resolved by decorated export name
// (GetProcAddress) and called with hand-written signatures; per-frame and console
// hooks use funchook. See work/s1/REPORT.md for the ABI notes.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdarg.h>
#include <wchar.h>
#include <stdint.h>
#include <share.h>

#include "funchook.h"
#include "version.h"
#include "input.h"
#include "players.h"
#include "overlay.h"
#include "profiles.h"
#include "matchopts.h"
#include "settings.h"
#include "controls.h"
#include "aim.h"
#include "cursor.h"
#include "net.h"

// ---------------------------------------------------------------------------
// Minimal UE4 ABI pieces
// ---------------------------------------------------------------------------

// FString == TArray<TCHAR> { Data, ArrayNum, ArrayMax }
struct FString
{
    wchar_t* Data;
    int32_t Num;
    int32_t Max;
};

// FName is 8 bytes in a shipping (non case-preserving) build; keep slack.
struct alignas(8) FNameBuf { uint8_t Bytes[16]; };

// IModuleInterface (Core/Public/Modules/ModuleInterface.h, 4.15) — vtable order matters.
class IModuleInterfaceAbi
{
public:
    virtual ~IModuleInterfaceAbi() {}
    virtual void StartupModule() {}
    virtual void PreUnloadCallback() {}
    virtual void PostLoadCallback() {}
    virtual void ShutdownModule() {}
    virtual bool SupportsDynamicReloading() { return true; }
    virtual bool SupportsAutomaticShutdown() { return true; }
    virtual bool IsGameModule() const { return false; }
};

// Offsets (UE 4.15, verified against source + Ghidra; see REPORT.md)
static const size_t OFF_UPlayer_PlayerController = 0x30;   // UObject(0x28) + FExec vptr
static const size_t OFF_UObject_Size_FExec = 0x28;         // FExec subobject in UEngine (and UPlayer)
// UGameMapsSettings (EngineSettings/Classes/GameMapsSettings.h): UObject 0x28, EditorStartupMap 0x28,
// LocalMapOptions 0x38, TransitionMap 0x48, bUseSplitscreen 0x58, TwoPlayer 0x59, ThreePlayer 0x5a,
// bOffsetPlayerGamepadIds 0x5b (matches UGameViewportClient::InputKey @0x18054d220 in the shipped Engine DLL).
static const size_t OFF_GMS_bUseSplitscreen = 0x58;
static const size_t OFF_GMS_bOffsetPlayerGamepadIds = 0x5b;

// ---------------------------------------------------------------------------
// Resolved exports
// ---------------------------------------------------------------------------
typedef void   (*FMsgLogfVA_t)(const char* File, int Line, const FNameBuf& Category, uint8_t Verbosity, const wchar_t* Fmt, ...);
typedef void   (*FNameCtor_t)(FNameBuf* This, const wchar_t* Name, int FindType);
typedef void*  (*FMemoryMalloc_t)(size_t Count, uint32_t Alignment);
typedef void   (*FMemoryFree_t)(void* Ptr);
typedef void*  (*VPGetGameInstance_t)(void* ViewportClient);
typedef void*  (*VPGetWorld_t)(void* ViewportClient);
typedef bool   (*VPHandleScreenshot_t)(void* ViewportClient, const wchar_t* Cmd, void* Ar);
typedef void*  (*GICreateLocalPlayer_t)(void* GameInstance, int ControllerId, FString* OutError, bool bSpawnActor);
typedef bool   (*GIRemoveLocalPlayer_t)(void* GameInstance, void* LocalPlayer);
typedef void*  (*GIFindLocalPlayer_t)(void* GameInstance, int ControllerId);
typedef void*  (*GIGetFirstGamePlayer_t)(void* GameInstance);
typedef int    (*GIGetNumLocalPlayers_t)(void* GameInstance);
typedef int    (*LPGetControllerId_t)(void* LocalPlayer);
typedef bool   (*UTLPIsMenuGame_t)(void* LocalPlayer);
typedef void   (*UTVPTick_t)(void* This, float DeltaTime);
typedef bool   (*UTEngineExec_t)(void* This, void* World, const wchar_t* Cmd, void* Ar);
typedef void*  (*GetGlobalLog_t)();
typedef void*  (*StaticClass_t)();
typedef void*  (*UClassGetDefaultObject_t)(void* Class, bool bCreateIfNeeded);
typedef FString* (*GetNickname_t)(const void* LocalPlayer, FString* Ret);        // hidden return ptr in RDX
typedef FString* (*ValidatePlayerName_t)(void* PlayerState, FString* Ret);
typedef void   (*SetPlayerName_t)(void* PlayerState, const FString* Name);
typedef void*  (*GetProfileSettings_t)(void* LocalPlayer);
typedef void*  (*ControllerGetPawn_t)(const void* Controller);
typedef void*  (*WorldGetGameState_t)(const void* World);
typedef bool   (*GSIsMatchInProgress_t)(const void* GameState);
typedef void   (*PCVoid_t)(void* PC);
typedef FNameBuf* (*GSGetMatchState_t)(const void* GameState, FNameBuf* Ret);  // FName returned via hidden ptr
typedef void   (*FNameToString_t)(const FNameBuf* Name, FString* Out);

static FMsgLogfVA_t           pLogf;
static FNameCtor_t            pFNameCtor;
static FMemoryFree_t          pFree;
static VPGetGameInstance_t    pVPGetGameInstance;
static VPGetWorld_t           pVPGetWorld;
static VPHandleScreenshot_t   pVPHandleScreenshot;
static GICreateLocalPlayer_t  pCreateLocalPlayer;
static GIRemoveLocalPlayer_t  pRemoveLocalPlayer;
static GIFindLocalPlayer_t    pFindLocalPlayer;
static GIGetFirstGamePlayer_t pGetFirstGamePlayer;
static GIGetNumLocalPlayers_t pGetNumLocalPlayers;
static LPGetControllerId_t    pGetControllerId;
static UTLPIsMenuGame_t       pIsMenuGame;
static UTVPTick_t             pOrigTick;     // trampoline after hook
static UTEngineExec_t         pOrigExec;     // trampoline after hook
static GetGlobalLog_t         pGetGlobalLog; // GLog (FOutputDeviceRedirector*)
static void**                 pGEngine;      // &GEngine
static FMemoryMalloc_t        pMalloc;
static StaticClass_t          pGameMapsSettingsStaticClass;
static UClassGetDefaultObject_t pGetDefaultObject;
static GetNickname_t          pOrigGetNickname;
static ValidatePlayerName_t   pOrigValidatePlayerName;
static SetPlayerName_t        pOrigSetPlayerName;
static GetProfileSettings_t   pGetProfileSettings;
static ControllerGetPawn_t    pGetPawn;
static WorldGetGameState_t    pWorldGetGameState;
static GSIsMatchInProgress_t  pIsMatchInProgress;
static PCVoid_t               pServerToggleWarmup;   // AUTPlayerController::ServerToggleWarmup_Implementation
static PCVoid_t               pServerRestartPlayer;  // AUTPlayerController::ServerRestartPlayer_Implementation
static GSGetMatchState_t      pGetMatchState;
static FNameToString_t        pFNameToString;
static wchar_t                gMatchState[64];
typedef bool (*GMBool_t)(void* GameMode);
typedef bool (*WorldIsPaused_t)(const void* World);
typedef void*(*WorldGetAuthGameMode_t)(const void* World);
static WorldIsPaused_t        pWorldIsPaused;
static PCVoid_t               pHideMenu;           // UUTLocalPlayer::HideMenu (void(this))
static GMBool_t               pClearPause;         // AGameModeBase::ClearPause
static WorldGetAuthGameMode_t pGetAuthGameMode;
static int                    gPausedLast = -1;
static int                    gUnpauseTries = 0;
static ULONGLONG              gUnpauseMs = 0;

static FNameBuf  gLogCategory;
static bool      gLogCategoryOk = false;
static FILE*     gLogFile = nullptr;
static funchook_t* gHooks = nullptr;

// Options from the command line
static int gWantPlayers = 0;     // -utsplit=N (2..4); 0 = off
static int gShot = 0;            // -utsplit_shot=1
static int gDelayTicks = 120;    // -utsplit_delay=N (ticks after the match world is ready)
static wchar_t gMapUrl[512];     // -utsplit_map=<URL> (shipping ignores a command-line map; we "open" it from the menu)
static bool gMapOpened = false;
static int64_t gWorldTick = 0;   // tick at which the current world appeared
static int gPadOffset = 1;       // -utsplit_p1=kbm (default, 1: P1 = keyboard/mouse, pad N -> player N+1) | pad (0: pad 0 = P1)
static int gAutoStart = -1;      // -utsplit_start=1: close the pre-match menu (it pauses standalone), ready every local player, spawn late joiners
                                 // at once; 0.0.0.17: -1 (no switch) = Splitscreen settings "Auto-start match" (5 s countdown default) on a
                                 // match we host (standalone / listen); -utsplit_start=0 = off for the run
static ULONGLONG gCountMs = 0;   // 0.0.0.17: countdown start (first frame of this world with a game state and the match not in progress)
static int gCountLeft = -1;      // last whole second shown
static bool gCountDone = false;  // countdown over (or immediate): ready-up allowed
static wchar_t gNames[4][64];    // [1..3] names for ControllerId 1..3 (-utsplit_names=a,b,c): shown name = base + marker;
                                 // 0.0.0.19: [0] = Player 1 on a Guest / named profile (standalone / listen host), "" = UT's own
static wchar_t gBaseNames[4][64];// M3: the name without the aim-assist marker
static int     gNameMark[4];     // M3: aim assist level on the name: 0 none, 1 Low " +", 2 Standard " ++" (0.0.0.20)
static const wchar_t* gEnableSource = L"default (installed = on)";
enum { UTS_MAX_CMDS = 192, UTS_CMDLIST_CHARS = 16384 };   // M2: scripted-run limits (one place)
static wchar_t gCmdList[UTS_CMDLIST_CHARS];  // -utsplit_cmds=cmd1,cmd2,...  (run after the match is in progress; held during travel)
static int gCmdDelayS = 20;      // -utsplit_cmddelay=<s> after match in progress
static int gCmdGapS = 8;         // -utsplit_cmdgap=<s> between commands

// Runtime state
static uint64_t gTick = 0;
static int64_t  gReadyTick = -1;
static int64_t  gAddedTick = -1;
static int      gShotsTaken = 0;
static bool     gAddDone = false;
static void*    gLastWorld = nullptr;

// Per-slot monitor (ControllerId 0..3)
struct FSlot { void* LP; void* Pawn; bool HadPawn; bool RestartTried; ULONGLONG JoinMs; };
static FSlot     gSlots[5];
static bool      gInProgress = false;
static ULONGLONG gInProgressMs = 0;
static ULONGLONG gAllPawnsMs = 0;
static ULONGLONG gLastBeatMs = 0;
static bool      gWarmupFallbackDone = false;
static int       gCmdNext = 0;      // index into gCmds
static ULONGLONG gCmdNextMs = 0;
// 0.0.0.10 (agent tests): -utsplit_menucmds=c1,c2,... run in the menu world (UT-Entry), -utsplit_menucmddelay=<s> after the
// menu world appears (default 20), -utsplit_menucmdgap=<s> between them (default 3). Not run when -utsplit_map opens a match.
static wchar_t   gMenuCmds[64][160];
static int       gNumMenuCmds = 0, gMenuCmdNext = 0, gMenuCmdDelayS = 20, gMenuCmdGapS = 3;
static ULONGLONG gMenuCmdNextMs = 0;
static wchar_t   gCmds[UTS_MAX_CMDS][160];
static bool      gCmdHold = false;   // M2: a travel happened; resume the queue once the next match is in progress
static ULONGLONG gWorldMs = 0;       // when the current world appeared
static int       gNumCmds = 0;

// PlayerState -> forced name (extra local players only)
struct FNameFix { void* PS; int Slot; };   // Slot = gNames index (0 = Player 1, 0.0.0.19; 1..3 = P2..P4)
static FNameFix  gNameFix[8];
static bool      gInNameFix = false;

// ---------------------------------------------------------------------------
// Logging: own file Saved\Logs\UT4-splitscreen.log + engine log (LogUT4Splitscreen)
// ---------------------------------------------------------------------------
static void Log(const wchar_t* Fmt, ...)
{
    wchar_t Buf[1024];
    va_list Args;
    va_start(Args, Fmt);
    _vsnwprintf_s(Buf, _countof(Buf), _TRUNCATE, Fmt, Args);
    va_end(Args);

    if (gLogFile)
    {
        SYSTEMTIME St; GetLocalTime(&St);
        fwprintf(gLogFile, L"[%02d:%02d:%02d.%03d][t%llu] %s\n", St.wHour, St.wMinute, St.wSecond, St.wMilliseconds,
                 (unsigned long long)gTick, Buf);
        fflush(gLogFile);
    }
    if (pLogf && gLogCategoryOk)
    {
        pLogf(__FILE__, __LINE__, gLogCategory, 4 /*ELogVerbosity::Display*/, L"%s", Buf);
    }
}

static void OpenOwnLog()
{
    // M3: -utsplit_logname=<file name> (not -utsplit_log=: the engine would read its LOG= too) (two instances on one box, e.g. a LAN test: each needs its own log)
    wchar_t Name[64] = L"UT4-splitscreen.log";   // 0.0.0.21: public name (was UTSplit.log)
    if (const wchar_t* P = wcsstr(GetCommandLineW(), L"-utsplit_logname="))
    {
        size_t n = 0;
        for (P += 17; *P && *P != L' ' && *P != L'"' && n + 1 < _countof(Name); ++P)
            if (iswalnum(*P) || *P == L'-' || *P == L'_' || *P == L'.') Name[n++] = *P;
        if (n) Name[n] = 0;
    }
    PWSTR Docs = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &Docs)))
    {
        wchar_t Path[MAX_PATH * 2];
        _snwprintf_s(Path, _countof(Path), _TRUNCATE, L"%s\\UnrealTournament\\Saved\\Logs\\%s", Docs, Name);
        CoTaskMemFree(Docs);
        gLogFile = _wfsopen(Path, L"w, ccs=UTF-8", _SH_DENYWR);
    }
}

// ---------------------------------------------------------------------------
// 0.0.0.21: per-user data moved from Saved\UTSplit to Saved\UT4-splitscreen (public name). Once, on startup: if the new
// dir is missing and the old one exists, copy the old tree (recursively) to "<new>.migrating" and rename it into place,
// so a failed copy leaves no half dir and is retried next launch. The old dir is never deleted.
// ---------------------------------------------------------------------------
static bool CopyTree(const wchar_t* From, const wchar_t* To, int& Files)
{
    if (!CreateDirectoryW(To, nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
    wchar_t Pat[MAX_PATH * 2];
    _snwprintf_s(Pat, _countof(Pat), _TRUNCATE, L"%s\\*", From);
    WIN32_FIND_DATAW Fd;
    HANDLE H = FindFirstFileW(Pat, &Fd);
    if (H == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    bool Ok = true;
    do
    {
        if (!wcscmp(Fd.cFileName, L".") || !wcscmp(Fd.cFileName, L"..")) continue;
        wchar_t S[MAX_PATH * 2], D[MAX_PATH * 2];
        _snwprintf_s(S, _countof(S), _TRUNCATE, L"%s\\%s", From, Fd.cFileName);
        _snwprintf_s(D, _countof(D), _TRUNCATE, L"%s\\%s", To, Fd.cFileName);
        if (Fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        if (Fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) Ok = CopyTree(S, D, Files) && Ok;
        else if (CopyFileW(S, D, FALSE)) ++Files;
        else Ok = false;
    } while (FindNextFileW(H, &Fd));
    FindClose(H);
    return Ok;
}

static bool DeleteTree(const wchar_t* Dir)
{
    wchar_t Pat[MAX_PATH * 2];
    _snwprintf_s(Pat, _countof(Pat), _TRUNCATE, L"%s\\*", Dir);
    WIN32_FIND_DATAW Fd;
    HANDLE H = FindFirstFileW(Pat, &Fd);
    if (H != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!wcscmp(Fd.cFileName, L".") || !wcscmp(Fd.cFileName, L"..")) continue;
            wchar_t P[MAX_PATH * 2];
            _snwprintf_s(P, _countof(P), _TRUNCATE, L"%s\\%s", Dir, Fd.cFileName);
            if ((Fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(Fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) DeleteTree(P);
            else { SetFileAttributesW(P, FILE_ATTRIBUTE_NORMAL); DeleteFileW(P); }
        } while (FindNextFileW(H, &Fd));
        FindClose(H);
    }
    return RemoveDirectoryW(Dir) != 0;
}

static void MigrateSavedDir()
{
    PWSTR Docs = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &Docs))) return;
    wchar_t Old[MAX_PATH * 2], New[MAX_PATH * 2], Tmp[MAX_PATH * 2];
    _snwprintf_s(Old, _countof(Old), _TRUNCATE, L"%s\\UnrealTournament\\Saved\\UTSplit", Docs);
    _snwprintf_s(New, _countof(New), _TRUNCATE, L"%s\\UnrealTournament\\Saved\\UT4-splitscreen", Docs);
    _snwprintf_s(Tmp, _countof(Tmp), _TRUNCATE, L"%s.migrating", New);
    CoTaskMemFree(Docs);
    const DWORD NA = GetFileAttributesW(New), OA = GetFileAttributesW(Old);
    if (NA != INVALID_FILE_ATTRIBUTES) return;   // already there (migrated or fresh): nothing to do
    if (OA == INVALID_FILE_ATTRIBUTES || !(OA & FILE_ATTRIBUTE_DIRECTORY)) return;   // no old data: a fresh install
    if (GetFileAttributesW(Tmp) != INVALID_FILE_ATTRIBUTES) DeleteTree(Tmp);   // a half copy from an interrupted launch
    int Files = 0;
    if (CopyTree(Old, Tmp, Files) && MoveFileW(Tmp, New))
        Log(L"migrated Saved\\UTSplit -> Saved\\UT4-splitscreen (%d files; the old dir is kept)", Files);
    else
    {
        Log(L"migration Saved\\UTSplit -> Saved\\UT4-splitscreen FAILED (error %lu after %d files); starting from defaults, "
            L"retried next launch", GetLastError(), Files);
        DeleteTree(Tmp);
    }
}

// ---------------------------------------------------------------------------
// Export resolution
// ---------------------------------------------------------------------------
static HMODULE gCore, gEngine, gUT;

template <typename T>
static bool Resolve(T& Out, HMODULE Mod, const char* Name)
{
    Out = Mod ? (T)GetProcAddress(Mod, Name) : nullptr;
    if (!Out)
    {
        Log(L"MISSING export %S", Name);
        return false;
    }
    return true;
}

static HMODULE GetOrLoadModule(const wchar_t* Name, const wchar_t* RelFromExeDir)
{
    HMODULE M = GetModuleHandleW(Name);
    if (M) return M;
    wchar_t Exe[MAX_PATH * 2];
    DWORD N = GetModuleFileNameW(nullptr, Exe, MAX_PATH * 2);
    if (!N) return nullptr;
    wchar_t* Slash = wcsrchr(Exe, L'\\');
    if (!Slash) return nullptr;
    *Slash = 0;
    wchar_t Full[MAX_PATH * 3];
    _snwprintf_s(Full, _countof(Full), _TRUNCATE, L"%s\\%s\\%s", Exe, RelFromExeDir, Name);
    M = LoadLibraryW(Full);
    Log(L"LoadLibrary %s -> %p", Full, M);
    return M;
}

// ---------------------------------------------------------------------------
// Splitscreen actions
// ---------------------------------------------------------------------------
static void FreeFString(FString& S)
{
    if (S.Data && pFree) pFree(S.Data);
    S.Data = nullptr; S.Num = S.Max = 0;
}

static void SetFString(FString& S, const wchar_t* Text)
{
    int N = (int)wcslen(Text) + 1;
    S.Data = (wchar_t*)pMalloc(sizeof(wchar_t) * N, 0);
    memcpy(S.Data, Text, sizeof(wchar_t) * N);
    S.Num = S.Max = N;
}

static const wchar_t* FStr(const FString& S) { return (S.Data && S.Num) ? S.Data : L""; }

// ---------------------------------------------------------------------------
// Gamepad routing: UGameMapsSettings CDO bOffsetPlayerGamepadIds (read live by UGameViewportClient::InputKey/InputAxis)
// ---------------------------------------------------------------------------
static void ApplyPadMode(const wchar_t* When)
{
    if (!pGameMapsSettingsStaticClass || !pGetDefaultObject) return;
    void* Cls = pGameMapsSettingsStaticClass();
    uint8_t* Cdo = Cls ? (uint8_t*)pGetDefaultObject(Cls, true) : nullptr;
    if (!Cdo) { Log(L"pads(%s): no GameMapsSettings CDO", When); return; }
    uint8_t Before = Cdo[OFF_GMS_bOffsetPlayerGamepadIds];
    Cdo[OFF_GMS_bOffsetPlayerGamepadIds] = gPadOffset ? 1 : 0;
    Log(L"pads(%s): GameMapsSettings CDO %p bUseSplitscreen=%u bOffsetPlayerGamepadIds %u -> %u  => %s", When, Cdo,
        Cdo[OFF_GMS_bUseSplitscreen], Before, Cdo[OFF_GMS_bOffsetPlayerGamepadIds],
        gPadOffset ? L"P1 = keyboard/mouse, pad N -> player N+1 (ControllerId N+1)"
                   : L"P1 = keyboard/mouse + pad 0, pad N -> player N (ControllerId N)");
}

// ---------------------------------------------------------------------------
// Names: extra local players get gNames[ControllerId]
// ---------------------------------------------------------------------------
// UUTLocalPlayer::GetNickname() const -> FString (feeds ?Name= in ULocalPlayer::SpawnPlayActor)
// Integration fix: UUTLocalPlayer::SaveProfileSettings does `CurrentProfileSettings->PlayerName = GetNickname()` before it
// writes user_profile_2.local (and the Epic cloud copy when logged in): while Player 1 saves, GetNickname is UT's own.
static int gP1Saving = 0;
void UTSplit_P1Saving(bool Enter) { gP1Saving += Enter ? 1 : -1; if (gP1Saving < 0) gP1Saving = 0; }

static FString* HookGetNickname(const void* This, FString* Ret)
{
    int Id = (gWantPlayers >= 1 && pGetControllerId) ? pGetControllerId((void*)This) : 0;
    // 0.0.0.19: Player 1 (ControllerId 0) on a Guest / named profile logs in with that name (never on a LAN client)
    if (gWantPlayers >= 1 && pGetControllerId && Id == 0 && gNames[0][0] && !Net_IsClient() && !gP1Saving)
    {
        SetFString(*Ret, gNames[0]);
        return Ret;
    }
    int Slot = Id >= 1 ? Players_SlotForControllerId(Id) : 0;   // M1: name by slot ("Player N"), not by ControllerId
    int Ni = (Slot >= 2 && Slot <= 4) ? Slot - 1 : Id;
    if (Id >= 1 && Ni >= 1 && Ni <= 3 && gNames[Ni][0])
    {
        SetFString(*Ret, gNames[Ni]);
        return Ret;
    }
    return pOrigGetNickname(This, Ret);
}

static bool SameIgnoringSpaces(const wchar_t* A, const wchar_t* B)
{
    for (;;)
    {
        while (*A == L' ') ++A;
        while (*B == L' ') ++B;
        if (*A != *B) return false;
        if (!*A) return true;
        ++A; ++B;
    }
}

static int NameFixFind(void* PS)
{
    for (int i = 0; i < 8; ++i) if (gNameFix[i].PS == PS) return i;
    return -1;
}

// AUTPlayerState::SetPlayerName(const FString&): log every name and remember our extra players' states
static void HookSetPlayerName(void* PS, const FString* Name)
{
    pOrigSetPlayerName(PS, Name);
    if (gWantPlayers < 1 || gInNameFix || !Name) return;
    const wchar_t* N = FStr(*Name);
    int Slot = -1;   // gNames index, -1 = not one of ours
    // URL options lose spaces ("Player 2" arrives as "Player2"): compare without spaces.
    // 0.0.0.19: [0] (Player 1) only for P1's own PlayerState: a LAN guest may well be called "Player 1" too.
    for (int i = 0; i <= 3; ++i)
        if (gNames[i][0] && SameIgnoringSpaces(gNames[i], N) && (i > 0 || PS == Profiles_SlotPS(1))) Slot = i;
    int Idx = NameFixFind(PS);
    if (Slot >= 0)
    {
        if (Idx < 0) Idx = NameFixFind(nullptr);
        if (Idx >= 0) { gNameFix[Idx].PS = PS; gNameFix[Idx].Slot = Slot; }
    }
    else if (Idx >= 0)
    {
        gNameFix[Idx].PS = nullptr;   // renamed explicitly to something else: stop forcing
    }
    Log(L"SetPlayerName(PS=%p, \"%s\")%s", PS, N, Slot > 0 ? L" [local extra player]" : Slot == 0 ? L" [player 1 profile]" : L"");
    if (Slot >= 0 && wcscmp(gNames[Slot], N) != 0)
    {
        FString Tmp = { gNames[Slot], (int32_t)wcslen(gNames[Slot]) + 1, (int32_t)wcslen(gNames[Slot]) + 1 };
        gInNameFix = true;
        pOrigSetPlayerName(PS, &Tmp);
        gInNameFix = false;
        Log(L"SetPlayerName(PS=%p): restored \"%s\"", PS, gNames[Slot]);
    }
}

// AUTPlayerState::ValidatePlayerName(): replaces PlayerName with the Epic account name looked up by StatsID.
// Extra local players share P1's account id, so put their own name back.
static FString* HookValidatePlayerName(void* PS, FString* Ret)
{
    pOrigValidatePlayerName(PS, Ret);
    int Idx = gWantPlayers >= 1 ? NameFixFind(PS) : -1;
    if (Idx < 0 || gInNameFix) return Ret;
    const wchar_t* Want = gNames[gNameFix[Idx].Slot];
    if (!Want[0]) { gNameFix[Idx].PS = nullptr; return Ret; }   // 0.0.0.19: Player 1 went back to UT's own name
    if (wcscmp(FStr(*Ret), Want) != 0)
    {
        Log(L"ValidatePlayerName(PS=%p) gave \"%s\"; restoring \"%s\"", PS, FStr(*Ret), Want);
        FString Tmp = { (wchar_t*)Want, (int32_t)wcslen(Want) + 1, (int32_t)wcslen(Want) + 1 };
        gInNameFix = true;
        pOrigSetPlayerName(PS, &Tmp);
        gInNameFix = false;
        FreeFString(*Ret);
        SetFString(*Ret, Want);
    }
    return Ret;
}

static void* AddPlayer(void* GI, int ControllerId)
{
    if (!GI || !pCreateLocalPlayer) return nullptr;
    if (Net_IsListen() && gLastWorld)
    {
        // M3: a listen server's login needs ?VersionCheck=1 (AUTGameSession::ApproveLogin); the engine passes "".
        wchar_t E[256];
        Log(L"CreateLocalPlayer(ControllerId=%d) on a LISTEN server: PC via SpawnPlayActor(?VersionCheck=1) ...", ControllerId);
        void* LPL = Net_ListenAddPlayer(GI, gLastWorld, ControllerId, E, _countof(E));
        void* PCL = LPL ? *(void**)((uint8_t*)LPL + OFF_UPlayer_PlayerController) : nullptr;
        Log(L"CreateLocalPlayer(ControllerId=%d) returned LP=%p PC=%p OutError=\"%s\" NumLocalPlayers=%d", ControllerId, LPL, PCL, E,
            pGetNumLocalPlayers ? pGetNumLocalPlayers(GI) : -1);
        if (LPL) ApplyPadMode(L"add");
        return LPL;
    }
    FString Err = { nullptr, 0, 0 };
    Log(L"CreateLocalPlayer(ControllerId=%d, bSpawnActor=true) on GameInstance %p%s ...", ControllerId, GI,
        Net_IsClient() ? L" (LAN CLIENT: split-join to the server)" : L"");
    void* LP = pCreateLocalPlayer(GI, ControllerId, &Err, true);
    if (LP) Net_ClientJoinSent();
    void* PC = LP ? *(void**)((uint8_t*)LP + OFF_UPlayer_PlayerController) : nullptr;
    Log(L"CreateLocalPlayer(ControllerId=%d) returned LP=%p PC=%p OutError=\"%s\" NumLocalPlayers=%d",
        ControllerId, LP, PC, (Err.Data && Err.Num) ? Err.Data : L"", pGetNumLocalPlayers ? pGetNumLocalPlayers(GI) : -1);
    FreeFString(Err);
    if (LP)
    {
        Log(L"  LP=%p ControllerId=%d ProfileSettings=%p", LP, pGetControllerId(LP),
            pGetProfileSettings ? pGetProfileSettings(LP) : nullptr);
        ApplyPadMode(L"add");
    }
    return LP;
}

static bool RemovePlayer(void* GI, int ControllerId)
{
    if (!GI || !pFindLocalPlayer || !pRemoveLocalPlayer) return false;
    void* LP = pFindLocalPlayer(GI, ControllerId);
    if (!LP) { Log(L"remove: no local player for ControllerId %d", ControllerId); return false; }
    if (LP == pGetFirstGamePlayer(GI)) { Log(L"remove: refusing to remove the primary player"); return false; }
    bool Ok = Net_IsClient() ? Net_ClientLeave(GI, LP) : pRemoveLocalPlayer(GI, LP);   // M3: a client drops its child connection
    Log(L"RemoveLocalPlayer(ControllerId=%d, LP=%p) -> %d NumLocalPlayers=%d", ControllerId, LP, Ok ? 1 : 0,
        pGetNumLocalPlayers(GI));
    return Ok;
}

static void TakeShot(void* ViewportClient, const wchar_t* Args)
{
    if (!pVPHandleScreenshot) return;
    pVPHandleScreenshot(ViewportClient, Args, pGetGlobalLog());
    Log(L"Screenshot requested (args \"%s\")", Args);
}

static void* gViewportClient = nullptr;
static bool HookExec(void* This, void* World, const wchar_t* Cmd, void* Ar);


static void RunCommand(void* World, const wchar_t* Cmd)
{
    if (!pGEngine || !*pGEngine) return;
    Log(L"cmd: \"%s\"", Cmd);
    bool R = HookExec((uint8_t*)*pGEngine + OFF_UObject_Size_FExec, World, Cmd, pGetGlobalLog());
    Log(L"cmd: \"%s\" -> %d", Cmd, R ? 1 : 0);
}

// Track local players, pawns and match state; auto-start fallbacks; scripted commands; screenshots.
static void MonitorMatch(void* ViewportClient, void* GI, void* World)
{
    ULONGLONG Now = GetTickCount64();
    void* GS = pWorldGetGameState ? pWorldGetGameState(World) : nullptr;
    bool InProgress = GS && pIsMatchInProgress && pIsMatchInProgress(GS);
    // 0.0.0.17: auto-start for every match this PC hosts (standalone / listen; a client's server decides): a countdown note
    // in every view, then the -utsplit_start=1 path (pre-match menu closed so nothing stays paused, everyone readied).
    const int NM = Net_Mode();
    const int DelayS = gAutoStart == 1 ? 0 : gAutoStart == 0 ? -1 : Settings_AutoStartSeconds();
    const bool AutoOn = gAutoStart == 1 || (DelayS >= 0 && (NM == 0 || NM == 2));
    if (GS && pGetMatchState && pFNameToString)
    {
        FNameBuf MS = {};
        pGetMatchState(GS, &MS);
        FString Str = { nullptr, 0, 0 };
        pFNameToString(&MS, &Str);
        if (wcscmp(FStr(Str), gMatchState) != 0)
        {
            Log(L"match state: %s -> %s", gMatchState[0] ? gMatchState : L"(none)", FStr(Str));
            wcsncpy_s(gMatchState, FStr(Str), _TRUNCATE);
        }
        FreeFString(Str);
    }
    // 0.0.0.18 review: the countdown and the ready-up fallback belong to the pre-match screen only (EnteringMap /
    // WaitingToStart; without the state reader: not in progress and never was in this world). Any other state (UT's own
    // PlayerIntro / CountdownToBegin, InProgress, WaitingPostMatch, MapVoteHappening, ...) ends them for this world, so a
    // match that was already running at the first sample (fast start / after travel) never gets a countdown or a
    // ServerToggleWarmup on its post-match screen. One countdown per world (re-armed on a world change).
    const bool StateKnown = gMatchState[0] != 0;
    const bool PreMatch = GS && !InProgress && (StateKnown ? (!wcscmp(gMatchState, L"WaitingToStart") || !wcscmp(gMatchState, L"EnteringMap"))
                                                           : !gCountDone);
    if (GS && !PreMatch && !gCountDone)
    {
        gCountDone = true;
        if (AutoOn)
            Log(L"autostart: %s (match state %s): no countdown / ready-up in this world", gCountMs ? L"the match started before the countdown ended (UT started it)"
                : L"match past the pre-match screen at the first sample", StateKnown ? gMatchState : InProgress ? L"InProgress" : L"?");
    }
    if (GS && !PreMatch) gWarmupFallbackDone = true;
    if (AutoOn && PreMatch && gAddDone && !gCountDone)
    {
        if (!gCountMs)
        {
            gCountMs = Now;
            Log(L"autostart: match world up (net mode %d): starting in %d s%s", NM, DelayS, gAutoStart == 1 ? L" (-utsplit_start=1)" : L"");
        }
        int Left = DelayS - (int)((Now - gCountMs) / 1000);
        if (Left <= 0)
        {
            gCountDone = true;
            Log(L"autostart: countdown over: readying every local player");
        }
        else if (Left != gCountLeft)
        {
            gCountLeft = Left;
            wchar_t N[48];
            _snwprintf_s(N, _countof(N), _TRUNCATE, L"Match starts in %d...", Left);
            for (int s = 1; s <= 4; ++s) if (Players_SlotLP(s)) UTSplit_Note(s, N, 1.1f);
        }
    }
    if (InProgress != gInProgress)
    {
        gInProgress = InProgress;
        Log(L"match: %s (GameState=%p)", InProgress ? L"IN PROGRESS" : L"not in progress", GS);
        if (InProgress && !gInProgressMs)
        {
            gInProgressMs = Now;
            gCmdNextMs = Now + (ULONGLONG)gCmdDelayS * 1000;
        }
        else if (InProgress && gCmdHold)
        {
            gCmdHold = false;   // M2: next match after a travel is up: go on with the scripted commands
            gCmdNextMs = Now + (ULONGLONG)gCmdDelayS * 1000;
            Log(L"cmds: match in progress after travel; next command (%d/%d) in %d s", gCmdNext + 1, gNumCmds, gCmdDelayS);
        }
    }

    bool Paused = pWorldIsPaused && pWorldIsPaused(World);
    if ((int)Paused != gPausedLast)
    {
        Log(L"world: %s", Paused ? L"PAUSED" : L"running");
        gPausedLast = Paused;
    }
    // Agent runs: UT's pre-match menu pauses a standalone game and nobody can click it away.
    if (AutoOn && gAddDone && Paused && PreMatch && gUnpauseTries < 3 && Now - gUnpauseMs > 3000)
    {
        ++gUnpauseTries;
        gUnpauseMs = Now;
        for (int Id = 0; Id < 4; ++Id)
        {
            void* LP = pFindLocalPlayer(GI, Id);
            if (LP) { Log(L"autostart: HideMenu on ControllerId %d", Id); pHideMenu(LP); }
        }
        if (pWorldIsPaused(World) && pGetAuthGameMode)
        {
            void* GM = pGetAuthGameMode(World);
            bool R = GM ? pClearPause(GM) : false;
            Log(L"autostart: still paused; ClearPause(GM=%p) -> %d", GM, R ? 1 : 0);
        }
    }

    int NumWithPawn = 0, NumLP = 0;
    for (int Id = 0; Id < 5; ++Id)
    {
        FSlot& S = gSlots[Id];
        void* LP = pFindLocalPlayer(GI, Id);
        if (LP != S.LP)
        {
            Log(L"slot %d: local player %p -> %p", Id, S.LP, LP);
            S.LP = LP; S.Pawn = nullptr; S.HadPawn = false; S.RestartTried = false; S.JoinMs = Now;
        }
        if (!LP) continue;
        ++NumLP;
        void* PC = *(void**)((uint8_t*)LP + OFF_UPlayer_PlayerController);
        void* Pawn = (PC && pGetPawn) ? pGetPawn(PC) : nullptr;
        if (Pawn != S.Pawn)
        {
            Log(L"slot %d (ControllerId %d): pawn %p -> %p (PC=%p)", Id, pGetControllerId(LP), S.Pawn, Pawn, PC);
            S.Pawn = Pawn;
            if (Pawn) S.HadPawn = true;
        }
        if (Pawn) ++NumWithPawn;
        // A player who joined an in-progress match without a pawn (no input to press fire): spawn once.
        if (AutoOn && InProgress && PC && !Pawn && !S.HadPawn && !S.RestartTried && Now - S.JoinMs > 5000 &&
            Now - gInProgressMs > 3000 && pServerRestartPlayer)
        {
            S.RestartTried = true;
            Log(L"slot %d: no pawn %llu ms after joining an in-progress match; ServerRestartPlayer", Id, Now - S.JoinMs);
            Net_ServerRestartPlayer(PC);   // M3: RPC on a LAN client
        }
        // Still waiting to start (ForceWarmup missing/ignored): ready every local player once.
        if (AutoOn && gCountDone && PreMatch && gAddDone && !gWarmupFallbackDone && Now - S.JoinMs > 3000 && Now - gWorldMs > 3000 &&
            pServerToggleWarmup && PC)
        {
            // Standalone: ServerToggleWarmup_Implementation just sets bIsWarmingUp (= ready); AUTGameMode::ReadyToStartMatch
            // then starts once every non-bot player is ready. (?ForceWarmup=1 on the URL did not ready anyone in run2.)
            Log(L"slot %d: autostart: ServerToggleWarmup (ready up)", Id);
            Net_ServerToggleWarmup(PC);   // M3: RPC on a LAN client (the _Implementation only changes our copy)
            if (Id == 4 || !pFindLocalPlayer(GI, Id + 1)) gWarmupFallbackDone = true;
        }
    }

    if (InProgress && NumLP >= 2 && NumWithPawn == NumLP && !gAllPawnsMs)
    {
        gAllPawnsMs = Now;
        Log(L"match: all %d local players have pawns", NumLP);
    }
    if (gShot && gAllPawnsMs)
    {
        if (gShotsTaken == 0 && Now - gAllPawnsMs >= 5000) { TakeShot(ViewportClient, L""); ++gShotsTaken; }
        else if (gShotsTaken == 1 && Now - gAllPawnsMs >= 65000) { TakeShot(ViewportClient, L""); ++gShotsTaken; }
    }

    if (gInProgressMs && !gCmdHold && gCmdNext < gNumCmds && Now >= gCmdNextMs)
    {
        RunCommand(World, gCmds[gCmdNext++]);
        gCmdNextMs = Now + (ULONGLONG)gCmdGapS * 1000;
    }

    if (Now - gLastBeatMs >= 10000)
    {
        gLastBeatMs = Now;
        Log(L"heartbeat: paused=%d NumLocalPlayers=%d withPawn=%d match=%s ids=[%d %d %d %d] padOffset=%d", Paused ? 1 : 0, pGetNumLocalPlayers(GI),
            NumWithPawn, InProgress ? L"InProgress" : L"waiting",
            gSlots[0].LP ? pGetControllerId(gSlots[0].LP) : -1, gSlots[1].LP ? pGetControllerId(gSlots[1].LP) : -1,
            gSlots[2].LP ? pGetControllerId(gSlots[2].LP) : -1, gSlots[3].LP ? pGetControllerId(gSlots[3].LP) : -1,
            gPadOffset);
    }
}

// UUTGameViewportClient::Tick(float)
static void HookTick(void* This, float DeltaTime)
{
    pOrigTick(This, DeltaTime);
    ++gTick;
    gViewportClient = This;
    Settings_Tick();                 // 0.0.0.16: Game volume, written every frame (no-op when the lever is off / plugin disabled)

    void* GI = pVPGetGameInstance ? pVPGetGameInstance(This) : nullptr;
    void* World = pVPGetWorld ? pVPGetWorld(This) : nullptr;
    if (!GI || !World) return;

    if (World != gLastWorld)
    {
        Log(L"World changed %p -> %p (NumLocalPlayers=%d)", gLastWorld, World, pGetNumLocalPlayers(GI));
        bool Travel = gLastWorld != nullptr && gAddDone;
        gLastWorld = World;
        gReadyTick = -1;
        gWorldTick = (int64_t)gTick;
        gInProgress = false;
        gWorldMs = GetTickCount64();
        gCountMs = 0; gCountLeft = -1; gCountDone = false;   // 0.0.0.17: a new countdown per match world
        if (Travel)
        {
            // M2: -utsplit_start readies players once per match, not once per process: re-arm after a travel
            // (match options restart), and hold the scripted commands until the new match is in progress.
            gWarmupFallbackDone = false;
            gUnpauseTries = 0;
            gUnpauseMs = 0;
            gAllPawnsMs = 0;
            gMatchState[0] = 0;
            if (gInProgressMs && gCmdNext < gNumCmds) gCmdHold = true;
            Log(L"travel: auto start re-armed (start=%d); scripted commands %s", gAutoStart,
                gCmdHold ? L"held until the match is in progress" : L"not affected");
        }
    }
    Net_Tick(GI, World);             // M3: net mode, server-side leave requests, client names
    Players_Tick(This, GI, World);   // M1: join/leave/hint state machine
    Aim_Tick(GI, World, DeltaTime);  // M3: right-stick aim + aim assist for pad players (DeltaTime = this frame's engine delta)
    MatchOpts_Tick(GI, World);       // M2: deferred match-options apply (one travel)
    if (gWantPlayers < 1) return;
    Cursor_Tick(World, DeltaTime);   // 0.0.0.10: P1's pad cursor + clicks in UT's own menus (foreground window only)
    Controls_P1Tick();               // 0.0.0.10: P1 on a pad gets RB = next weapon, LB = previous; 0.0.0.19: P1's profile applied
    // 0.0.0.19: Player 1's aim-assist " +" goes on the name when we own that name (else overlay.cpp draws the corner glyph)
    if (gUTSplitAssistMark) UTSplit_SetSlotMark(1, UTSplit_SlotNameOurs(1) ? gUTSplitAssistMark(1) : 0, Profiles_SlotPS(1));

    void* LP0 = pGetFirstGamePlayer(GI);
    if (!LP0) return;
    void* PC0 = *(void**)((uint8_t*)LP0 + OFF_UPlayer_PlayerController);
    if (!PC0) return;
    if (pIsMenuGame(LP0))   // still in UT-Entry (menu)
    {
        if (gMenuCmdNext < gNumMenuCmds)
        {
            ULONGLONG Now = GetTickCount64();
            if (!gMenuCmdNextMs) gMenuCmdNextMs = Now + (ULONGLONG)gMenuCmdDelayS * 1000;
            else if (Now >= gMenuCmdNextMs)
            {
                RunCommand(World, gMenuCmds[gMenuCmdNext++]);
                gMenuCmdNextMs = Now + (ULONGLONG)gMenuCmdGapS * 1000;
            }
        }
        if (gMapUrl[0] && !gMapOpened && (int64_t)gTick - gWorldTick >= 60 && pGEngine && *pGEngine)
        {
            gMapOpened = true;
            wchar_t Cmd[700];
            _snwprintf_s(Cmd, _countof(Cmd), _TRUNCATE, L"open %s", gMapUrl);
            // Exec is the FExec override: 'this' is the FExec subobject at UEngine+0x28 (UObject is 0x28 bytes),
            // confirmed in UEngine::Exec (it uses this-0x28 for the UEngine vtable).
            bool R = pOrigExec((uint8_t*)*pGEngine + OFF_UObject_Size_FExec, World, Cmd, pGetGlobalLog());
            Log(L"menu world: exec \"%s\" -> %d", Cmd, R ? 1 : 0);
        }
        return;
    }

    if (!gAddDone)
    {
        if (gReadyTick < 0)
        {
            gReadyTick = (int64_t)gTick;
            Log(L"Match world ready (LP0=%p PC0=%p ControllerId=%d ProfileSettings=%p); adding %d player(s) in %d ticks",
                LP0, PC0, pGetControllerId(LP0), pGetProfileSettings ? pGetProfileSettings(LP0) : nullptr,
                gWantPlayers - 1, gDelayTicks);
        }
        if ((int64_t)gTick - gReadyTick < gDelayTicks) return;
        for (int i = 1; i < gWantPlayers; ++i)
        {
            AddPlayer(GI, i);
        }
        gAddDone = true;
        gAddedTick = (int64_t)gTick;
    }
    MonitorMatch(This, GI, World);
}

static bool StartsWithI(const wchar_t* S, const wchar_t* Prefix)
{
    return _wcsnicmp(S, Prefix, wcslen(Prefix)) == 0;
}

// UUTGameEngine::Exec(UWorld*, const TCHAR*, FOutputDevice&)
static bool HookExec(void* This, void* World, const wchar_t* Cmd, void* Ar)
{
    if (Cmd)
    {
        const wchar_t* C = Cmd;
        while (*C == L' ') ++C;
        if (StartsWithI(C, L"utsplit."))
        {
            void* GI = gViewportClient ? pVPGetGameInstance(gViewportClient) : nullptr;
            const wchar_t* Rest = C + 8;
            int Id = -1;
            if (StartsWithI(Rest, L"add"))
            {
                Id = (int)wcstol(Rest + 3, nullptr, 10);
                if (Id <= 0) Id = GI ? pGetNumLocalPlayers(GI) : 1;
                AddPlayer(GI, Id);
            }
            else if (StartsWithI(Rest, L"remove"))
            {
                Id = (int)wcstol(Rest + 6, nullptr, 10);
                RemovePlayer(GI, Id);
            }
            else if (StartsWithI(Rest, L"shot"))
            {
                const wchar_t* A = Rest + 4;   // 0.0.0.12: "utsplit.shot showui" includes UT's Slate menus
                while (*A == L' ') ++A;
                if (gViewportClient) TakeShot(gViewportClient, A);
            }
            else if (StartsWithI(Rest, L"kinject ") || StartsWithI(Rest, L"minject "))
            {
                // M3: utsplit.kinject <Key> <0|1> | utsplit.minject <Axis> <value> = keyboard/mouse event as ControllerId 0 through
                // the engine's (hooked) InputKey/InputAxis, to show that P1's keyboard/mouse path is untouched
                wchar_t K[64] = L""; float V = 0.f;
                if (swscanf_s(Rest + 8, L"%63s %f", K, (unsigned)_countof(K), &V) == 2) Input_InjectKbm(K, V, StartsWithI(Rest, L"minject"));
                else Log(L"usage: utsplit.kinject <Key> <0|1> | utsplit.minject <MouseX|MouseY> <value>");
            }
            else if (Net_Exec(Rest) || Input_Exec(Rest) || Players_Exec(Rest) || Overlay_Exec(Rest) || MatchOpts_Exec(Rest) || Settings_Exec(Rest) || Controls_Exec(Rest) || Aim_Exec(Rest) || Cursor_Exec(Rest) || Profiles_Exec(Rest))
            {
            }
            else
            {
                Log(L"utsplit: unknown command \"%s\" (use utsplit.add <id>, utsplit.remove <id>, utsplit.shot)", C);
            }
            return true;
        }
    }
    return pOrigExec(This, World, Cmd, Ar);
}

// ---------------------------------------------------------------------------
// M1 bridge for input.cpp / players.cpp
// ---------------------------------------------------------------------------
void UTSplit_Log(const wchar_t* Fmt, ...)
{
    wchar_t Buf[1024];
    va_list Args;
    va_start(Args, Fmt);
    _vsnwprintf_s(Buf, _countof(Buf), _TRUNCATE, Fmt, Args);
    va_end(Args);
    Log(L"%s", Buf);
}
void* UTSplit_AddPlayer(void* GI, int ControllerId) { return AddPlayer(GI, ControllerId); }

// M2 match options: one console command through UUTGameEngine::Exec (FExec sub-object at GEngine+0x28), e.g. "open <URL>".
bool UTSplit_EngineExec(const wchar_t* Cmd)
{
    if (!pGEngine || !*pGEngine || !gLastWorld || !Cmd) return false;
    bool R = pOrigExec((uint8_t*)*pGEngine + OFF_UObject_Size_FExec, gLastWorld, Cmd, pGetGlobalLog());
    Log(L"exec \"%s\" -> %d", Cmd, R ? 1 : 0);
    return R;
}
void* UTSplit_ViewportClient() { return gViewportClient; }   // M2 (settings.cpp, controls.cpp)
bool  UTSplit_RemovePlayer(void* GI, int ControllerId) { return RemovePlayer(GI, ControllerId); }

// Profiles (M1 T4): the slot's name feeds GetNickname (login URL); with a PlayerState the name is set now through the
// SetPlayerName hook, which also remembers the state so ValidatePlayerName cannot replace it.
static void ComposeName(int i)
{
    // UT clamps names at 20: base cut to 18 for " +" (Low), 17 for " ++" (Standard)
    _snwprintf_s(gNames[i], _countof(gNames[i]), _TRUNCATE, gNameMark[i] >= 2 ? L"%.17s ++" : (gNameMark[i] ? L"%.18s +" : L"%.20s"), gBaseNames[i]);
}

// 0.0.0.19: UT's own name for Player 1 = the original UUTLocalPlayer::GetNickname (Epic login / UT profile), cached 0.5 s.
const wchar_t* UTSplit_P1UTName()
{
    static wchar_t Cache[64];
    static ULONGLONG CacheMs = 0;
    ULONGLONG Now = GetTickCount64();
    if (CacheMs && Now - CacheMs < 500) return Cache;   // also an empty UT name: GetNickname at most twice a second
    CacheMs = Now;
    void* GI = (gViewportClient && pVPGetGameInstance) ? pVPGetGameInstance(gViewportClient) : nullptr;
    void* LP0 = (GI && pGetFirstGamePlayer) ? pGetFirstGamePlayer(GI) : nullptr;
    if (!LP0 || !pOrigGetNickname) return Cache;
    FString R = {};
    pOrigGetNickname(LP0, &R);
    _snwprintf_s(Cache, _countof(Cache), _TRUNCATE, L"%.20s", FStr(R));
    FreeFString(R);
    return Cache;
}

// Whose shown name we set: P2..P4 always; Player 1 only on a Guest / named profile and not on a LAN client.
bool UTSplit_SlotNameOurs(int Slot)
{
    if (Slot >= 2 && Slot <= 4) return true;
    return Slot == 1 && gBaseNames[0][0] && !Net_IsClient();
}

void UTSplit_SetSlotMark(int Slot, int Level, void* PlayerState)
{
    if (Level < 0 || Level > 2) Level = 0;
    const bool On = Level != 0;
    if (Slot < 1 || Slot > 4 || gNameMark[Slot - 1] == Level) return;
    if (Slot == 1 && On && !UTSplit_SlotNameOurs(1)) return;   // UT's own / LAN client: the overlay draws the corner "+" instead
    if (Slot == 1 && !PlayerState) return;   // no PlayerState yet (travel): not recorded; the per-frame call applies it once one exists
    gNameMark[Slot - 1] = Level;
    Log(L"name: P%d aim assist marker %s", Slot, Level == 2 ? L"Standard (\" ++\")" : (Level ? L"Low (\" +\")" : L"off"));
    if (Slot == 1 && !gBaseNames[0][0]) return;
    UTSplit_SetSlotName(Slot, gBaseNames[Slot - 1], PlayerState);
}

// 0.0.0.19: Player 1. Name null/"" (UT's own) or a LAN client (the server owns P1's name): the name goes back to UT.
static void SetP1Name(const wchar_t* Name, void* PlayerState)
{
    if (!Name || !Name[0] || Net_IsClient())
    {
        if (!gBaseNames[0][0]) return;
        gBaseNames[0][0] = 0; gNames[0][0] = 0; gNameMark[0] = 0;
        for (FNameFix& F : gNameFix) if (F.PS && F.Slot == 0) F.PS = nullptr;
        const wchar_t* UT = UTSplit_P1UTName();
        Log(L"name: P1 back to UT's own name \"%s\"%s", UT, Net_IsClient() ? L" (LAN client: the server owns it)" : L"");
        if (PlayerState && UT[0] && !Net_IsClient())
        {
            FString Tmp = { (wchar_t*)UT, (int32_t)wcslen(UT) + 1, (int32_t)wcslen(UT) + 1 };
            HookSetPlayerName(PlayerState, &Tmp);
        }
        return;
    }
    wchar_t Old[64];
    wcscpy_s(Old, gNames[0]);
    if (Name != gBaseNames[0]) _snwprintf_s(gBaseNames[0], _countof(gBaseNames[0]), _TRUNCATE, L"%.20s", Name);
    ComposeName(0);
    if (wcscmp(Old, gNames[0]) != 0) Log(L"name: P1 \"%s\" -> \"%s\"", Old[0] ? Old : L"(UT's own)", gNames[0]);
    if (PlayerState)
    {
        FString Tmp = { gNames[0], (int32_t)wcslen(gNames[0]) + 1, (int32_t)wcslen(gNames[0]) + 1 };
        HookSetPlayerName(PlayerState, &Tmp);
    }
}

void UTSplit_SetSlotName(int Slot, const wchar_t* Name, void* PlayerState)
{
    if (Slot == 1) { SetP1Name(Name, PlayerState); return; }
    if (Slot < 2 || Slot > 4 || !Name || !Name[0]) return;
    wchar_t Old[64];
    wcscpy_s(Old, gNames[Slot - 1]);
    if (Name != gBaseNames[Slot - 1]) _snwprintf_s(gBaseNames[Slot - 1], _countof(gBaseNames[Slot - 1]), _TRUNCATE, L"%.20s", Name);
    ComposeName(Slot - 1);
    if (wcscmp(Old, gNames[Slot - 1]) != 0) Log(L"name: P%d \"%s\" -> \"%s\"", Slot, Old, gNames[Slot - 1]);
    if (Net_IsClient())
    {
        // M3: the server owns the PlayerState. Slot 1 is intentionally not pushed (Net_PushName ignores it): on a LAN
        // client P1 is UT's own login whose name the engine already sent; writing the replicated PS would be undone.
        Net_PushName(Slot, Profiles_SlotLP(Slot), gNames[Slot - 1]);
        return;
    }
    if (PlayerState)
    {
        FString Tmp = { gNames[Slot - 1], (int32_t)wcslen(gNames[Slot - 1]) + 1, (int32_t)wcslen(gNames[Slot - 1]) + 1 };
        HookSetPlayerName(PlayerState, &Tmp);
    }
}

// ---------------------------------------------------------------------------
// Module
// ---------------------------------------------------------------------------
static int ParseIntParam(const wchar_t* CmdLine, const wchar_t* Key, int Default)
{
    const wchar_t* P = CmdLine;
    size_t L = wcslen(Key);
    while ((P = wcsstr(P, Key)) != nullptr)
    {
        if ((P == CmdLine || P[-1] == L' ' || P[-1] == L'"') && P[L] == L'=')
        {
            return (int)wcstol(P + L + 1, nullptr, 10);
        }
        P += L;
    }
    return Default;
}

static void ParseStrParam(const wchar_t* CmdLine, const wchar_t* Key, wchar_t* Out, size_t OutCount)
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
            bool Quoted = (P != CmdLine && P[-1] == L'"');   // "-key=value with spaces"
            while (V[N] && (Quoted || V[N] != L' ') && V[N] != L'"' && N + 1 < OutCount) { Out[N] = V[N]; ++N; }
            Out[N] = 0;
            return;
        }
        P += L;
    }
}

class FUTSplitModule : public IModuleInterfaceAbi
{
public:
    void StartupModule() override
    {
        OpenOwnLog();
        gCore = GetModuleHandleW(L"UE4-Core-Win64-Shipping.dll");
        gEngine = GetModuleHandleW(L"UE4-Engine-Win64-Shipping.dll");
        gUT = GetOrLoadModule(L"UE4-UnrealTournament-Win64-Shipping.dll", L"..\\..\\..\\UnrealTournament\\Binaries\\Win64");

        Resolve(pLogf, gCore, "?Logf_Internal__VA@FMsg@@SAXPEBDHAEBVFName@@W4Type@ELogVerbosity@@PEB_WZZ");
        Resolve(pFNameCtor, gCore, "??0FName@@QEAA@PEB_WW4EFindName@@@Z");
        Resolve(pFree, gCore, "?Free@FMemory@@SAXPEAX@Z");
        if (pFNameCtor)
        {
            pFNameCtor(&gLogCategory, L"LogUT4Splitscreen", 1 /*FNAME_Add*/);
            gLogCategoryOk = true;
        }
        MigrateSavedDir();   // 0.0.0.21: before anything reads Saved\UT4-splitscreen (settings, profiles, matchopts)

        const wchar_t* CmdLine = GetCommandLineW();
        // M3: enabled by default (installed = join by hold A, as -utsplit=1). -utsplit=0 turns it off for a run, "Splitscreen:
        // Disabled" in settings.txt off for every launch (-utsplit=N still turns it on).
        const bool Explicit = ParseIntParam(CmdLine, L"-utsplit", -1) != -1 || ParseIntParam(CmdLine, L"-utsplit", -2) != -2;
        gWantPlayers = Explicit ? ParseIntParam(CmdLine, L"-utsplit", 0) : 1;
        if (gWantPlayers != 0 && (gWantPlayers < 1 || gWantPlayers > 4)) gWantPlayers = gWantPlayers < 1 ? 0 : 4;   // 1 = join only
        if (Explicit) gEnableSource = gWantPlayers >= 1 ? L"-utsplit switch" : L"off by -utsplit=0";
        gShot = ParseIntParam(CmdLine, L"-utsplit_shot", 0);
        gDelayTicks = ParseIntParam(CmdLine, L"-utsplit_delay", 120);
        ParseStrParam(CmdLine, L"-utsplit_map", gMapUrl, _countof(gMapUrl));
        if (!_wcsicmp(gMapUrl, L"last") && !MatchOpts_LastUrl(gMapUrl, _countof(gMapUrl)))
            gMapUrl[0] = 0;   // M2: the last match options (Saved\UT4-splitscreen\matchopts.txt); none saved = stay in the menu
        gAutoStart = ParseIntParam(CmdLine, L"-utsplit_start", -1);
        wchar_t P1[16];
        ParseStrParam(CmdLine, L"-utsplit_p1", P1, _countof(P1));
        if (gWantPlayers >= 1) Settings_Init(CmdLine);   // M2: Saved\UT4-splitscreen\settings.txt (switches override it)
        if (gWantPlayers >= 1 && !Explicit && !Settings_Enabled())
        {
            gWantPlayers = 0;   // M3: "Splitscreen: Disabled" (settings.txt); inert like an uninstalled plugin
            Settings_Disable();
            gEnableSource = L"off by settings.txt (splitscreen \"disabled\"; -utsplit=1 turns it on)";
        }
        if (P1[0]) gPadOffset = (_wcsicmp(P1, L"pad") == 0) ? 0 : 1;
        else gPadOffset = (gWantPlayers >= 1 && Settings_P1UsesPad()) ? 0 : 1;   // M2: "Player 1 uses" (next launch)
        // 0.0.0.10: default pad. settings.txt is read above, before ApplyPadMode("startup") writes the CDO, so a fresh or
        // migrated settings.txt already gives pad mode on this launch.
        if (gWantPlayers >= 1)
            Log(L"P1 uses %s (%s)", gPadOffset ? L"keyboard+mouse (pad 0 -> Player 2)" : L"pad (the first pad to press Start or A = Player 1; keyboard+mouse also drive P1)",
                P1[0] ? L"-utsplit_p1 switch" : L"settings.txt / default");
        for (int i = 1; i <= 3; ++i) _snwprintf_s(gNames[i], _countof(gNames[i]), _TRUNCATE, L"Player %d", i + 1);
        wchar_t Names[256];
        ParseStrParam(CmdLine, L"-utsplit_names", Names, _countof(Names));
        if (Names[0])
        {
            wchar_t* Ctx = nullptr;
            int i = 1;
            for (wchar_t* T = wcstok_s(Names, L",", &Ctx); T && i <= 3; T = wcstok_s(nullptr, L",", &Ctx), ++i)
                _snwprintf_s(gNames[i], _countof(gNames[i]), _TRUNCATE, L"%.20s", T);   // UT clamps names at 20
        }
        for (int i = 1; i <= 3; ++i) wcscpy_s(gBaseNames[i], gNames[i]);
        ParseStrParam(CmdLine, L"-utsplit_cmds", gCmdList, _countof(gCmdList));
        gCmdDelayS = ParseIntParam(CmdLine, L"-utsplit_cmddelay", 20);
        gCmdGapS = ParseIntParam(CmdLine, L"-utsplit_cmdgap", 8);
        if (gCmdList[0])
        {
            static wchar_t Tmp[UTS_CMDLIST_CHARS];
            wcscpy_s(Tmp, gCmdList);
            wchar_t* Ctx = nullptr;
            for (wchar_t* T = wcstok_s(Tmp, L",", &Ctx); T && gNumCmds < UTS_MAX_CMDS; T = wcstok_s(nullptr, L",", &Ctx))
                wcsncpy_s(gCmds[gNumCmds++], T, _TRUNCATE);
        }

        {
            static wchar_t MTmp[UTS_CMDLIST_CHARS];
            ParseStrParam(CmdLine, L"-utsplit_menucmds", MTmp, _countof(MTmp));
            gMenuCmdDelayS = ParseIntParam(CmdLine, L"-utsplit_menucmddelay", 20);
            gMenuCmdGapS = ParseIntParam(CmdLine, L"-utsplit_menucmdgap", 3);
            wchar_t* Ctx = nullptr;
            for (wchar_t* T = wcstok_s(MTmp, L",", &Ctx); T && gNumMenuCmds < 64; T = wcstok_s(nullptr, L",", &Ctx))
                wcsncpy_s(gMenuCmds[gNumMenuCmds++], T, _TRUNCATE);
        }

        Log(L"==== UT4-splitscreen %s (build %S %S) loaded; Core=%p Engine=%p UT=%p; utsplit=%d shot=%d delay=%d start=%d map=\"%s\" ====",
            UTSPLIT_VERSION_W, __DATE__, __TIME__, gCore, gEngine, gUT, gWantPlayers, gShot, gDelayTicks, gAutoStart, gMapUrl);
        Log(L"splitscreen %s: %s", gWantPlayers >= 1 ? L"ON (join by the join button on a free pad)" : L"OFF (hooks pass through)", gEnableSource);
        Log(L"options: p1=%s (padOffset=%d) names=[%s|%s|%s] cmds=%d \"%s\" (delay %d s, gap %d s)",
            gPadOffset ? L"kbm" : L"pad", gPadOffset, gNames[1], gNames[2], gNames[3], gNumCmds, gCmdList, gCmdDelayS, gCmdGapS);

        bool Ok = true;
        Ok &= Resolve(pGetGlobalLog, gCore, "?GetGlobalLogSingleton@@YAPEAVFOutputDeviceRedirector@@XZ");
        Ok &= Resolve(pGEngine, gEngine, "?GEngine@@3PEAVUEngine@@EA");
        Ok &= Resolve(pVPGetGameInstance, gEngine, "?GetGameInstance@UGameViewportClient@@QEBAPEAVUGameInstance@@XZ");
        Ok &= Resolve(pVPGetWorld, gEngine, "?GetWorld@UGameViewportClient@@UEBAPEAVUWorld@@XZ");
        Ok &= Resolve(pVPHandleScreenshot, gEngine, "?HandleScreenshotCommand@UGameViewportClient@@QEAA_NPEB_WAEAVFOutputDevice@@@Z");
        Ok &= Resolve(pCreateLocalPlayer, gEngine, "?CreateLocalPlayer@UGameInstance@@QEAAPEAVULocalPlayer@@HAEAVFString@@_N@Z");
        Ok &= Resolve(pRemoveLocalPlayer, gEngine, "?RemoveLocalPlayer@UGameInstance@@QEAA_NPEAVULocalPlayer@@@Z");
        Ok &= Resolve(pFindLocalPlayer, gEngine, "?FindLocalPlayerFromControllerId@UGameInstance@@QEBAPEAVULocalPlayer@@H@Z");
        Ok &= Resolve(pGetFirstGamePlayer, gEngine, "?GetFirstGamePlayer@UGameInstance@@QEBAPEAVULocalPlayer@@XZ");
        Ok &= Resolve(pGetNumLocalPlayers, gEngine, "?GetNumLocalPlayers@UGameInstance@@QEBAHXZ");
        Ok &= Resolve(pGetControllerId, gEngine, "?GetControllerId@ULocalPlayer@@QEBAHXZ");
        Ok &= Resolve(pIsMenuGame, gUT, "?IsMenuGame@UUTLocalPlayer@@UEAA_NXZ");
        Ok &= Resolve(pOrigTick, gUT, "?Tick@UUTGameViewportClient@@UEAAXM@Z");
        Ok &= Resolve(pOrigExec, gUT, "?Exec@UUTGameEngine@@UEAA_NPEAVUWorld@@PEB_WAEAVFOutputDevice@@@Z");
        HMODULE gES = GetModuleHandleW(L"UE4-EngineSettings-Win64-Shipping.dll");
        HMODULE gCUO = GetModuleHandleW(L"UE4-CoreUObject-Win64-Shipping.dll");
        Ok &= Resolve(pMalloc, gCore, "?Malloc@FMemory@@SAPEAX_KI@Z");
        Ok &= Resolve(pGameMapsSettingsStaticClass, gES, "?StaticClass@UGameMapsSettings@@SAPEAVUClass@@XZ");
        Ok &= Resolve(pGetDefaultObject, gCUO, "?GetDefaultObject@UClass@@QEAAPEAVUObject@@_N@Z");
        Ok &= Resolve(pOrigGetNickname, gUT, "?GetNickname@UUTLocalPlayer@@UEBA?AVFString@@XZ");
        Ok &= Resolve(pOrigValidatePlayerName, gUT, "?ValidatePlayerName@AUTPlayerState@@UEAA?AVFString@@XZ");
        Ok &= Resolve(pOrigSetPlayerName, gUT, "?SetPlayerName@AUTPlayerState@@UEAAXAEBVFString@@@Z");
        Ok &= Resolve(pGetProfileSettings, gUT, "?GetProfileSettings@UUTLocalPlayer@@UEAAPEAVUUTProfileSettings@@XZ");
        Ok &= Resolve(pGetPawn, gEngine, "?GetPawn@AController@@QEBAPEAVAPawn@@XZ");
        Ok &= Resolve(pWorldGetGameState, gEngine, "?GetGameState@UWorld@@QEBAPEAVAGameStateBase@@XZ");
        Ok &= Resolve(pIsMatchInProgress, gUT, "?IsMatchInProgress@AUTGameState@@UEBA_NXZ");
        Ok &= Resolve(pServerToggleWarmup, gUT, "?ServerToggleWarmup_Implementation@AUTPlayerController@@UEAAXXZ");
        Ok &= Resolve(pGetMatchState, gEngine, "?GetMatchState@AGameState@@QEBA?AVFName@@XZ");
        Ok &= Resolve(pFNameToString, gCore, "?ToString@FName@@QEBAXAEAVFString@@@Z");
        Ok &= Resolve(pWorldIsPaused, gEngine, "?IsPaused@UWorld@@QEBA_NXZ");
        Ok &= Resolve(pHideMenu, gUT, "?HideMenu@UUTLocalPlayer@@UEAAXXZ");
        Ok &= Resolve(pClearPause, gEngine, "?ClearPause@AGameModeBase@@UEAA_NXZ");
        Ok &= Resolve(pGetAuthGameMode, gEngine, "?GetAuthGameMode@UWorld@@QEBAPEAVAGameModeBase@@XZ");
        Ok &= Resolve(pServerRestartPlayer, gUT, "?ServerRestartPlayer_Implementation@AUTPlayerController@@UEAAXXZ");
        if (!Ok)
        {
            Log(L"UT4-splitscreen disabled: missing exports");
            return;
        }

        gHooks = funchook_create();
        int R1 = funchook_prepare(gHooks, (void**)&pOrigTick, (void*)&HookTick);
        int R2 = funchook_prepare(gHooks, (void**)&pOrigExec, (void*)&HookExec);
        int R4 = funchook_prepare(gHooks, (void**)&pOrigGetNickname, (void*)&HookGetNickname);
        int R5 = funchook_prepare(gHooks, (void**)&pOrigValidatePlayerName, (void*)&HookValidatePlayerName);
        int R6 = funchook_prepare(gHooks, (void**)&pOrigSetPlayerName, (void*)&HookSetPlayerName);
        Players_Init(CmdLine, gWantPlayers, gPadOffset);
        if (gWantPlayers >= 1) Settings_ApplyToPlayers();   // M2: join options from settings.txt unless a switch set them
        if (gWantPlayers >= 1) Profiles_Init();    // M1 T4 store
        if (gWantPlayers >= 1) Net_Init(CmdLine);  // M3 LAN
        int R11 = Profiles_PrepareHooks(gHooks);  // P2..P4 never save user_profile_2.local
        int R9 = Input_PrepareHooks(gHooks);   // non-fatal: join/leave need it, the rest does not
        FOverlayHost OvHost = { &Log, []() -> void* { return gViewportClient ? pVPGetGameInstance(gViewportClient) : nullptr; } };
        int R10 = Overlay_Prepare(gHooks, OvHost);   // overlay is optional: a failure only disables it
        Players_WireOverlay();   // M1: overlay <-> players (slot map, leave, hint)
        if (gWantPlayers >= 1) MatchOpts_Init();  // M2 match options page (registers its overlay pages)
        if (gWantPlayers >= 1) MatchOpts_PrepareHooks(gHooks);   // 0.0.0.10: self/falling damage, power-ups (non-fatal)
        int R12 = gWantPlayers >= 1 ? Settings_PrepareHooks(gHooks) : -1;   // M2: layout hook (UpdateActiveSplitscreenType)
        int R13 = gWantPlayers >= 1 ? Net_PrepareHooks(gHooks) : -1;        // M3: split-join id, child PC binding, leave, logs
        if (gWantPlayers >= 1) { Settings_InitPages(); Controls_Init(); }    // M2: Splitscreen settings, Controls, Buttons pages
        if (gWantPlayers >= 1) Aim_Init();                                    // M3: right-stick aim feel + aim assist
        if (gWantPlayers >= 1) Cursor_Init(CmdLine, gPadOffset == 0);         // 0.0.0.10: P1 pad cursor in UT's menus
        int R3 = (R1 == 0 && R2 == 0 && R4 == 0 && R5 == 0 && R6 == 0) ? funchook_install(gHooks, 0) : -100;
        Log(L"hooks: prepare Tick=%d Exec=%d GetNickname=%d ValidatePlayerName=%d SetPlayerName=%d install=%d (%S)",
            R1, R2, R4, R5, R6, R3, R3 == 0 ? "ok" : funchook_error_message(gHooks));
        Log(L"hooks: input (InputKey/InputAxis) prepare=%d, overlay (PostRender) prepare=%d, profiles (save guards) prepare=%d, layout prepare=%d, net prepare=%d", R9, R10, R11, R12, R13);
        if (R3 == 0 && gWantPlayers >= 1) ApplyPadMode(L"startup");
        if (R3 != 0)
        {
            funchook_destroy(gHooks);
            gHooks = nullptr;
        }
    }

    void ShutdownModule() override
    {
        if (gHooks)
        {
            funchook_uninstall(gHooks, 0);
            funchook_destroy(gHooks);
            gHooks = nullptr;
        }
        Log(L"UT4-splitscreen shutdown");
        if (gLogFile) { fclose(gLogFile); gLogFile = nullptr; }
    }

    bool SupportsDynamicReloading() override { return false; }
};

extern "C" __declspec(dllexport) IModuleInterfaceAbi* InitializeModule()
{
    return new FUTSplitModule();
}

BOOL WINAPI DllMain(HINSTANCE Inst, DWORD Reason, LPVOID)
{
    if (Reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(Inst);
    return TRUE;
}
