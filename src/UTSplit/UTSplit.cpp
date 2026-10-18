// UTSplit — header-free UE 4.15 plugin module for Unreal Tournament 4 (CL 3525360).
// S1 spike: add extra local players (splitscreen) via UGameInstance::CreateLocalPlayer.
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

#include "funchook.h"
#include "version.h"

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

// Runtime state
static uint64_t gTick = 0;
static int64_t  gReadyTick = -1;
static int64_t  gAddedTick = -1;
static int      gShotsTaken = 0;
static bool     gAddDone = false;
static void*    gLastWorld = nullptr;

// ---------------------------------------------------------------------------
// Logging: own file + engine log (LogUTSplit)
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
    PWSTR Docs = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &Docs)))
    {
        wchar_t Path[MAX_PATH * 2];
        _snwprintf_s(Path, _countof(Path), _TRUNCATE, L"%s\\UnrealTournament\\Saved\\Logs\\UTSplit.log", Docs);
        CoTaskMemFree(Docs);
        _wfopen_s(&gLogFile, Path, L"w, ccs=UTF-8");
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

static void* AddPlayer(void* GI, int ControllerId)
{
    if (!GI || !pCreateLocalPlayer) return nullptr;
    FString Err = { nullptr, 0, 0 };
    Log(L"CreateLocalPlayer(ControllerId=%d, bSpawnActor=true) on GameInstance %p ...", ControllerId, GI);
    void* LP = pCreateLocalPlayer(GI, ControllerId, &Err, true);
    void* PC = LP ? *(void**)((uint8_t*)LP + OFF_UPlayer_PlayerController) : nullptr;
    Log(L"CreateLocalPlayer(ControllerId=%d) returned LP=%p PC=%p OutError=\"%s\" NumLocalPlayers=%d",
        ControllerId, LP, PC, (Err.Data && Err.Num) ? Err.Data : L"", pGetNumLocalPlayers ? pGetNumLocalPlayers(GI) : -1);
    FreeFString(Err);
    return LP;
}

static bool RemovePlayer(void* GI, int ControllerId)
{
    if (!GI || !pFindLocalPlayer || !pRemoveLocalPlayer) return false;
    void* LP = pFindLocalPlayer(GI, ControllerId);
    if (!LP) { Log(L"remove: no local player for ControllerId %d", ControllerId); return false; }
    if (LP == pGetFirstGamePlayer(GI)) { Log(L"remove: refusing to remove the primary player"); return false; }
    bool Ok = pRemoveLocalPlayer(GI, LP);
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

// UUTGameViewportClient::Tick(float)
static void HookTick(void* This, float DeltaTime)
{
    pOrigTick(This, DeltaTime);
    ++gTick;
    gViewportClient = This;

    void* GI = pVPGetGameInstance ? pVPGetGameInstance(This) : nullptr;
    void* World = pVPGetWorld ? pVPGetWorld(This) : nullptr;
    if (!GI || !World) return;

    if (World != gLastWorld)
    {
        Log(L"World changed %p -> %p (NumLocalPlayers=%d)", gLastWorld, World, pGetNumLocalPlayers(GI));
        gLastWorld = World;
        gReadyTick = -1;
        gWorldTick = (int64_t)gTick;
    }

    if ((gTick % 1800) == 0)
    {
        Log(L"heartbeat: NumLocalPlayers=%d world=%p", pGetNumLocalPlayers(GI), World);
    }

    if (gWantPlayers < 2 || gAddDone)
    {
        // Screenshot sequence after the add.
        if (gAddDone && gShot && gAddedTick >= 0)
        {
            int64_t Since = (int64_t)gTick - gAddedTick;
            if (gShotsTaken == 0 && Since >= 90) { TakeShot(This, L""); ++gShotsTaken; }
            else if (gShotsTaken == 1 && Since >= 150) { TakeShot(This, L"showui"); ++gShotsTaken; }
            else if (gShotsTaken == 2 && Since >= 3600) { TakeShot(This, L""); ++gShotsTaken; } // ~60 s later
        }
        return;
    }

    void* LP0 = pGetFirstGamePlayer(GI);
    if (!LP0) return;
    void* PC0 = *(void**)((uint8_t*)LP0 + OFF_UPlayer_PlayerController);
    if (!PC0) return;
    if (pIsMenuGame(LP0))   // still in UT-Entry (menu)
    {
        if (gMapUrl[0] && !gMapOpened && (int64_t)gTick - gWorldTick >= 60 && pGEngine && *pGEngine)
        {
            gMapOpened = true;
            wchar_t Cmd[600];
            _snwprintf_s(Cmd, _countof(Cmd), _TRUNCATE, L"open %s", gMapUrl);
            // Exec is the FExec override: 'this' is the FExec subobject at UEngine+0x28 (UObject is 0x28 bytes),
            // confirmed in UEngine::Exec (it uses this-0x28 for the UEngine vtable).
            bool R = pOrigExec((uint8_t*)*pGEngine + OFF_UObject_Size_FExec, World, Cmd, pGetGlobalLog());
            Log(L"menu world: exec \"%s\" -> %d", Cmd, R ? 1 : 0);
        }
        return;
    }

    if (gReadyTick < 0)
    {
        gReadyTick = (int64_t)gTick;
        Log(L"Match world ready (LP0=%p PC0=%p); adding %d player(s) in %d ticks", LP0, PC0, gWantPlayers - 1, gDelayTicks);
    }
    if ((int64_t)gTick - gReadyTick < gDelayTicks) return;

    for (int i = 1; i < gWantPlayers; ++i)
    {
        AddPlayer(GI, i);
    }
    gAddDone = true;
    gAddedTick = (int64_t)gTick;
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
                if (gViewportClient) TakeShot(gViewportClient, L"");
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
            while (V[N] && V[N] != L' ' && V[N] != L'"' && N + 1 < OutCount) { Out[N] = V[N]; ++N; }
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
            pFNameCtor(&gLogCategory, L"LogUTSplit", 1 /*FNAME_Add*/);
            gLogCategoryOk = true;
        }

        const wchar_t* CmdLine = GetCommandLineW();
        gWantPlayers = ParseIntParam(CmdLine, L"-utsplit", 0);
        if (gWantPlayers != 0 && (gWantPlayers < 2 || gWantPlayers > 4)) gWantPlayers = gWantPlayers < 2 ? 0 : 4;
        gShot = ParseIntParam(CmdLine, L"-utsplit_shot", 0);
        gDelayTicks = ParseIntParam(CmdLine, L"-utsplit_delay", 120);
        ParseStrParam(CmdLine, L"-utsplit_map", gMapUrl, _countof(gMapUrl));

        Log(L"==== UTSplit %s (build %S %S) loaded; Core=%p Engine=%p UT=%p; utsplit=%d shot=%d delay=%d map=\"%s\" ====",
            UTSPLIT_VERSION_W, __DATE__, __TIME__, gCore, gEngine, gUT, gWantPlayers, gShot, gDelayTicks, gMapUrl);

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
        if (!Ok)
        {
            Log(L"UTSplit disabled: missing exports");
            return;
        }

        gHooks = funchook_create();
        int R1 = funchook_prepare(gHooks, (void**)&pOrigTick, (void*)&HookTick);
        int R2 = funchook_prepare(gHooks, (void**)&pOrigExec, (void*)&HookExec);
        int R3 = (R1 == 0 && R2 == 0) ? funchook_install(gHooks, 0) : -100;
        Log(L"hooks: prepare Tick=%d Exec=%d install=%d (%S)", R1, R2, R3, R3 == 0 ? "ok" : funchook_error_message(gHooks));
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
        Log(L"UTSplit shutdown");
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
