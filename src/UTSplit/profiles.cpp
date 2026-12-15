// UTSplit M1 T4 — profiles v1: text store, per-slot assignment, UT profile object + per-PC apply.
// See profiles.h and docs/DESIGN.md §3. Header-free: UE pieces by decorated export; object fields by UE reflection
// (UStruct::FindPropertyByName + UProperty::GetOffset_ForInternal), so no hard-coded member offsets except
// UObjectBase::ClassPrivate (+0x10) and UPlayer::PlayerController (+0x30, S1).
//
// 0.0.0.19 Player 1: Guest (default) / named profile / UT's own. P1's CurrentProfileSettings is UT's real profile, which UT
// saves to user_profile_2.local: for P1 we write only live state (PC ConfigDefaultFOV + camera DefaultFOV, PlayerInput
// mappings and axis deadzones, the PlayerState name) and bAutoWeaponSwitch on the profile object, which the save guards put
// back to UT's own value around every P1 save. Never PlayerFOV, PlayerName or GameActions (controls.cpp writes GameActions
// only for the duration of one ApplyInputSettings call and restores them).

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include <math.h>
#include <share.h>

#include "funchook.h"
#include "profiles.h"
#include "players.h"
#include "controls.h"
#include "settings.h"

// ---------------------------------------------------------------------------
// Store
// ---------------------------------------------------------------------------
static wchar_t     gDir[MAX_PATH * 2];
static bool        gStoreOk = false;
static FUTSProfile gProf[UTS_MAX_PROFILES];
static int         gNumProf = 0;
static FUTSProfile gGuest;
static wchar_t     gPadLast[8][UTS_NAME_MAX + 1];   // XInput slot -> key ("" = none / Guest)
// 0.0.0.19 Player 1: gSlotP[1].Guest = P1's Guest settings (kept in _p1guest.txt, not reset like other Guests);
// gP1Own = the aim rows used with "UT's own" (_p1.txt, as before); gP1Choice = `p1` line of _padlast.txt.
static FUTSProfile gP1Own;
static bool        gP1UT = false;
static wchar_t     gP1Choice[UTS_NAME_MAX + 1] = L"guest";   // "guest" | "ut" | profile key
static bool        gP1ChoiceSet = false;   // a `p1` line was read or a pick was made; the default (pad: guest, kbm: ut) is not saved

struct FSlotProf { bool Assigned; int Index; FUTSProfile Guest; wchar_t GuestName[16]; };
static FSlotProf gSlotP[UTS_MAX_SLOTS + 1];
struct FWatch { void* LP; void* PC; };
static FWatch gWatch[UTS_MAX_SLOTS + 1];   // UT side: the LP/PC we last applied to

static void SetDefaults(FUTSProfile& P)
{
    memset(&P, 0, sizeof(P));
    P.InvertLook = 0; P.Fov = 100.f; P.LookSens = 1.f; P.AutoSwitch = 1;   // UT defaults (ConfigDefaultFOV 100)
    Controls_Defaults(P);   // M2: deadzone, crouch, button table
}

static bool IsSep(wchar_t C) { return C == L' ' || C == L'_' || C == L'-'; }
static bool IsNameChar(wchar_t C)
{
    return (C >= L'a' && C <= L'z') || (C >= L'A' && C <= L'Z') || (C >= L'0' && C <= L'9') || IsSep(C);
}

static void MakeKey(const wchar_t* Name, wchar_t* Key)
{
    int i = 0;
    for (; Name[i] && i < UTS_NAME_MAX; ++i) Key[i] = Name[i] == L' ' ? L'_' : (wchar_t)towlower(Name[i]);
    Key[i] = 0;
}

static bool Reserved(const wchar_t* Key)
{
    static const wchar_t* kRes[] = { L"guest", L"con", L"nul", L"aux", L"prn" };
    for (const wchar_t* R : kRes) if (!wcscmp(Key, R)) return true;
    if ((!wcsncmp(Key, L"com", 3) || !wcsncmp(Key, L"lpt", 3)) && Key[3] >= L'1' && Key[3] <= L'9' && !Key[4]) return true;
    return false;
}

static int FindKey(const wchar_t* Key)
{
    for (int i = 0; i < gNumProf; ++i) if (!_wcsicmp(gProf[i].Key, Key)) return i;
    return -1;
}

int Profiles_CheckName(const wchar_t* In, wchar_t* Out)
{
    // letters, digits, space, _ and -; colour codes (^x) dropped; single spaces; no leading/trailing separators; max 20
    wchar_t Tmp[128]; int N = 0;
    for (const wchar_t* P = In ? In : L""; *P && N < 127; ++P)
    {
        if (*P == L'^' && P[1]) { ++P; continue; }
        if (!IsNameChar(*P)) continue;
        if (*P == L' ' && (N == 0 || Tmp[N - 1] == L' ')) continue;
        Tmp[N++] = *P;
    }
    Tmp[N] = 0;
    int S = 0;
    while (Tmp[S] && IsSep(Tmp[S])) ++S;
    int L = (int)wcslen(Tmp + S);
    if (L > UTS_NAME_MAX) L = UTS_NAME_MAX;
    while (L > 0 && IsSep(Tmp[S + L - 1])) --L;
    wcsncpy_s(Out, UTS_NAME_MAX + 1, Tmp + S, L);
    if (!L) return 1;
    wchar_t Key[UTS_NAME_MAX + 1];
    MakeKey(Out, Key);
    if (Reserved(Key)) return 2;
    if (FindKey(Key) >= 0) return 3;
    if (gNumProf >= UTS_MAX_PROFILES) return 4;
    return 0;
}

// --- file helpers (UTF-8 on disk) ---
static bool ReadText(const wchar_t* Path, wchar_t* Out, int OutCount, bool* Truncated)
{
    *Truncated = false;
    FILE* F = _wfsopen(Path, L"rb", _SH_DENYNO);
    if (!F) return false;
    static char Raw[64 * 1024 + 1];
    size_t N = fread(Raw, 1, 64 * 1024 + 1, F);
    fclose(F);
    if (N > 64 * 1024) { N = 64 * 1024; *Truncated = true; }
    size_t Off = (N >= 3 && (uint8_t)Raw[0] == 0xEF && (uint8_t)Raw[1] == 0xBB && (uint8_t)Raw[2] == 0xBF) ? 3 : 0;
    int W = MultiByteToWideChar(CP_UTF8, 0, Raw + Off, (int)(N - Off), Out, OutCount - 1);
    Out[W > 0 ? W : 0] = 0;
    return true;
}

static bool WriteText(const wchar_t* Path, const wchar_t* Text)
{
    static char Raw[64 * 1024];
    int N = WideCharToMultiByte(CP_UTF8, 0, Text, (int)wcslen(Text), Raw, sizeof(Raw), nullptr, nullptr);
    if (N <= 0) return false;
    wchar_t Tmp[MAX_PATH * 2];
    _snwprintf_s(Tmp, _countof(Tmp), _TRUNCATE, L"%s.tmp", Path);
    FILE* F = _wfsopen(Tmp, L"wb", _SH_DENYWR);
    if (!F) { UTSplit_Log(L"profiles: cannot write %s", Tmp); return false; }
    bool Ok = fwrite(Raw, 1, (size_t)N, F) == (size_t)N;
    Ok = (fclose(F) == 0) && Ok;
    if (Ok) Ok = MoveFileExW(Tmp, Path, MOVEFILE_REPLACE_EXISTING) != 0;
    if (!Ok) { UTSplit_Log(L"profiles: write FAILED %s (%lu)", Path, GetLastError()); DeleteFileW(Tmp); }
    return Ok;
}

static void PathFor(const wchar_t* Key, wchar_t* Out, size_t Count) { _snwprintf_s(Out, Count, _TRUNCATE, L"%s\\%s.txt", gDir, Key); }

// Tolerant reader: `keyword "value"` (or bare value) per line; // comments; unknown/invalid lines warn once per file.
typedef void (*KVFn)(const wchar_t* Kw, const wchar_t* Val, const wchar_t* Rest, void* Ctx, bool* Bad);   // Rest = after the value (M2: bind lines)
static bool ParseFile(const wchar_t* Path, KVFn Fn, void* Ctx)
{
    static wchar_t Buf[64 * 1024 + 1];
    bool Trunc = false;
    if (!ReadText(Path, Buf, _countof(Buf), &Trunc)) return false;
    bool Warned = false;
    if (Trunc) { UTSplit_Log(L"profiles: %s is over 64 KB; the rest is ignored", Path); Warned = true; }
    wchar_t* Ctx2 = nullptr;
    for (wchar_t* Line = wcstok_s(Buf, L"\r\n", &Ctx2); Line; Line = wcstok_s(nullptr, L"\r\n", &Ctx2))
    {
        if (wcslen(Line) > 512) { if (!Warned) UTSplit_Log(L"profiles: %s: line over 512 chars ignored", Path); Warned = true; continue; }
        while (*Line == L' ' || *Line == L'\t') ++Line;
        if (!*Line || (Line[0] == L'/' && Line[1] == L'/')) continue;
        wchar_t Kw[64]; int K = 0;
        while (*Line && *Line != L' ' && *Line != L'\t' && K < 63) Kw[K++] = *Line++;
        Kw[K] = 0;
        while (*Line == L' ' || *Line == L'\t') ++Line;
        wchar_t Val[512]; int V = 0;
        if (*Line == L'"') { ++Line; while (*Line && *Line != L'"' && V < 511) Val[V++] = *Line++; }
        else { while (*Line && *Line != L' ' && *Line != L'\t' && V < 511) Val[V++] = *Line++; }
        Val[V] = 0;
        bool Bad = false;
        if (*Line == L'"') ++Line;
        Fn(Kw, Val, Line, Ctx, &Bad);
        if (Bad && !Warned) { UTSplit_Log(L"profiles: %s: ignored line \"%s %s\" (unknown or invalid; defaults kept)", Path, Kw, Val); Warned = true; }
    }
    return true;
}

static bool ParseNum(const wchar_t* S, double Lo, double Hi, double* Out)
{
    wchar_t* End = nullptr;
    double D = wcstod(S, &End);
    if (End == S || D < Lo || D > Hi) return false;
    *Out = D;
    return true;
}

static void ProfileKV(const wchar_t* Kw, const wchar_t* Val, const wchar_t* Rest, void* Ctx, bool* Bad)
{
    FUTSProfile& P = *(FUTSProfile*)Ctx;
    double D;
    if (!_wcsicmp(Kw, L"name")) wcsncpy_s(P.Name, Val, _TRUNCATE);
    else if (!_wcsicmp(Kw, L"invert_look")) { if (ParseNum(Val, 0, 1, &D)) P.InvertLook = D >= 0.5 ? 1 : 0; else *Bad = true; }
    else if (!_wcsicmp(Kw, L"fov")) { if (ParseNum(Val, 80, 120, &D)) P.Fov = (float)D; else *Bad = true; }
    else if (!_wcsicmp(Kw, L"look_sens")) { if (ParseNum(Val, 0.25, 3.0, &D)) { P.LookSens = (float)D; P.ParseSeen |= 2; } else *Bad = true; }   // M3: migrated in Controls_ParseDone
    else if (!_wcsicmp(Kw, L"auto_weapon_switch")) { if (ParseNum(Val, 0, 1, &D)) P.AutoSwitch = D >= 0.5 ? 1 : 0; else *Bad = true; }
    else if (Controls_ParseKV(P, Kw, Val, Rest, Bad)) {}   // M2: deadzone, crouch, bind lines
    else *Bad = true;
}

static bool SaveFile(const wchar_t* Path, const FUTSProfile& P, bool IsGuest)
{
    wchar_t T[4096];
    _snwprintf_s(T, _countof(T), _TRUNCATE,
                 L"// UT4-splitscreen %s. One `keyword \"value\"` per line; unknown lines are ignored.\r\n"
                 L"%s%s%s"
                 L"invert_look \"%d\"\r\nfov \"%.0f\"\r\nauto_weapon_switch \"%d\"\r\n",
                 IsGuest ? L"guest defaults (every new Guest and new profile starts from these)" : L"profile",
                 IsGuest ? L"" : L"name \"", IsGuest ? L"" : P.Name, IsGuest ? L"" : L"\"\r\n",
                 P.InvertLook, P.Fov, P.AutoSwitch);
    size_t L = wcslen(T);
    Controls_SaveText(P, T + L, _countof(T) - L);   // M2
    return WriteText(Path, T);
}

static void SaveProfile(int i)
{
    if (i < 0 || i >= gNumProf || !gStoreOk) return;
    wchar_t Path[MAX_PATH * 2];
    PathFor(gProf[i].Key, Path, _countof(Path));
    bool Ok = SaveFile(Path, gProf[i], false);
    gProf[i].DirtyMs = 0;
    UTSplit_Log(L"profiles: saved \"%s\" -> %s (invert %d fov %.0f yaw %.0f pitch %.0f curve %d assist %d autoswitch %d)%s", gProf[i].Name, Path,
                gProf[i].InvertLook, gProf[i].Fov, gProf[i].YawSpeed, gProf[i].PitchSpeed, gProf[i].AimCurve, gProf[i].AimAssist,
                gProf[i].AutoSwitch, Ok ? L"" : L" FAILED");
}

static void LoadPadLast()
{
    wchar_t Path[MAX_PATH * 2], Buf[8192];
    _snwprintf_s(Path, _countof(Path), _TRUNCATE, L"%s\\_padlast.txt", gDir);
    bool Tr = false;
    if (!ReadText(Path, Buf, _countof(Buf), &Tr)) return;
    wchar_t* Ctx = nullptr;
    for (wchar_t* L = wcstok_s(Buf, L"\r\n", &Ctx); L; L = wcstok_s(nullptr, L"\r\n", &Ctx))
    {
        int Pad = -1; wchar_t Key[64] = L"";
        if (swscanf_s(L, L"pad \"%d\" \"%63[^\"]\"", &Pad, Key, (unsigned)_countof(Key)) == 2 && Pad >= 0 && Pad < 8)
            wcsncpy_s(gPadLast[Pad], Key, _TRUNCATE);
        else if (swscanf_s(L, L"p1 \"%63[^\"]\"", Key, (unsigned)_countof(Key)) == 1 && Key[0])   // 0.0.0.19
            { wcsncpy_s(gP1Choice, Key, _TRUNCATE); gP1ChoiceSet = true; }
    }
}

static void SavePadLast()
{
    wchar_t Path[MAX_PATH * 2], T[2048] = L"// UT4-splitscreen: last profile per XInput pad slot (UE4 has no pad GUIDs)\r\n";
    _snwprintf_s(Path, _countof(Path), _TRUNCATE, L"%s\\_padlast.txt", gDir);
    for (int p = 0; p < 8; ++p)
        if (gPadLast[p][0])
        {
            wchar_t L[96];
            _snwprintf_s(L, _countof(L), _TRUNCATE, L"pad \"%d\" \"%s\"\r\n", p, gPadLast[p]);
            wcscat_s(T, L);
        }
    wchar_t L1[96];   // 0.0.0.19: Player 1's profile: "guest", "ut" (UT's own) or a profile key
    _snwprintf_s(L1, _countof(L1), _TRUNCATE, L"p1 \"%s\"\r\n", gP1Choice);
    if (gP1ChoiceSet) wcscat_s(T, L1);   // only once chosen (a pick or an earlier `p1` line)
    WriteText(Path, T);
}

static void P1Path(const wchar_t* File, wchar_t* Out, size_t Count) { _snwprintf_s(Out, Count, _TRUNCATE, L"%s\\%s", gDir, File); }

static void SaveP1Guest()
{
    if (!gStoreOk) return;
    wchar_t Path[MAX_PATH * 2];
    P1Path(L"_p1guest.txt", Path, _countof(Path));
    bool Ok = SaveFile(Path, gSlotP[1].Guest, true);
    UTSplit_Log(L"profiles: saved player 1 Guest settings -> %s%s", Path, Ok ? L"" : L" FAILED");
}

static void SaveP1Own()
{
    if (!gStoreOk) return;
    wchar_t Path[MAX_PATH * 2];
    P1Path(L"_p1.txt", Path, _countof(Path));
    bool Ok = SaveFile(Path, gP1Own, true);
    UTSplit_Log(L"profiles: saved player 1 (UT's own) aim settings -> %s%s", Path, Ok ? L"" : L" FAILED");
}

// the `p1` line of _padlast.txt follows the live choice
static void SaveP1Choice()
{
    const FSlotProf& S = gSlotP[1];
    const wchar_t* C = gP1UT ? L"ut" : (S.Index >= 0 && S.Index < gNumProf) ? gProf[S.Index].Key : L"guest";
    if (!wcscmp(gP1Choice, C) && gP1ChoiceSet) return;
    wcsncpy_s(gP1Choice, C, _TRUNCATE);
    gP1ChoiceSet = true;
    if (gStoreOk) SavePadLast();
    UTSplit_Log(L"profiles: player 1 choice saved: p1 \"%s\"", gP1Choice);
}

void Profiles_Init()
{
    SetDefaults(gGuest);
    for (int s = 0; s <= UTS_MAX_SLOTS; ++s) { gSlotP[s] = FSlotProf{}; gSlotP[s].Index = -1; }
    PWSTR Docs = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &Docs))) { UTSplit_Log(L"profiles: no Documents folder; store off"); return; }
    _snwprintf_s(gDir, _countof(gDir), _TRUNCATE, L"%s\\UnrealTournament\\Saved\\UT4-splitscreen\\profiles", Docs);
    CoTaskMemFree(Docs);
    int R = SHCreateDirectoryExW(nullptr, gDir, nullptr);
    if (R != ERROR_SUCCESS && R != ERROR_ALREADY_EXISTS && R != ERROR_FILE_EXISTS) { UTSplit_Log(L"profiles: cannot create %s (%d)", gDir, R); return; }
    gStoreOk = true;

    wchar_t Path[MAX_PATH * 2];
    _snwprintf_s(Path, _countof(Path), _TRUNCATE, L"%s\\_guest.txt", gDir);
    if (!ParseFile(Path, &ProfileKV, &gGuest)) SaveFile(Path, gGuest, true);   // first run: write the defaults
    Controls_ParseDone(gGuest);
    gGuest.Name[0] = 0;

    _snwprintf_s(Path, _countof(Path), _TRUNCATE, L"%s\\*.txt", gDir);
    WIN32_FIND_DATAW FD;
    HANDLE H = FindFirstFileW(Path, &FD);
    if (H != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (FD.cFileName[0] == L'_' || (FD.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            if (gNumProf >= UTS_MAX_PROFILES) { UTSplit_Log(L"profiles: more than %d files; %s ignored", UTS_MAX_PROFILES, FD.cFileName); continue; }
            wchar_t Key[64];
            wcsncpy_s(Key, FD.cFileName, _TRUNCATE);
            wchar_t* Dot = wcsrchr(Key, L'.');
            if (Dot) *Dot = 0;
            if (wcslen(Key) > UTS_NAME_MAX) { UTSplit_Log(L"profiles: %s: key too long; ignored", FD.cFileName); continue; }
            FUTSProfile P = gGuest;   // missing fields keep the guest defaults
            P.Name[0] = 0;
            _snwprintf_s(Path, _countof(Path), _TRUNCATE, L"%s\\%s", gDir, FD.cFileName);
            if (!ParseFile(Path, &ProfileKV, &P)) continue;
            Controls_ParseDone(P);
            wchar_t Clean[UTS_NAME_MAX + 1];
            int C = Profiles_CheckName(P.Name[0] ? P.Name : Key, Clean);
            if (C == 1 || C == 2 || C == 3) { UTSplit_Log(L"profiles: %s: bad or duplicate name \"%s\" (%d); ignored", FD.cFileName, P.Name, C); continue; }
            wcscpy_s(P.Name, Clean);
            wcscpy_s(P.Key, Key);
            P.DirtyMs = 0;
            gProf[gNumProf++] = P;
        } while (FindNextFileW(H, &FD));
        FindClose(H);
    }
    // picker order: by name
    qsort(gProf, gNumProf, sizeof(FUTSProfile), [](const void* A, const void* B) {
        return _wcsicmp(((const FUTSProfile*)A)->Name, ((const FUTSProfile*)B)->Name);
    });
    LoadPadLast();
    // Review fix: with no `p1` line yet the default follows "Player 1 uses": a pad P1 starts as Guest ("Player 1"), a keyboard +
    // mouse P1 keeps UT's own (Epic name, FOV, binds). The default is not written; a pick in the menu saves the `p1` line.
    if (!gP1ChoiceSet)
    {
        wcscpy_s(gP1Choice, Players_P1PadMode() ? L"guest" : L"ut");
        UTSplit_Log(L"profiles: no player 1 choice saved yet: default %s (Player 1 uses %s)", gP1Choice,
                    Players_P1PadMode() ? L"a pad" : L"keyboard + mouse");
    }
    // Player 1 (0.0.0.19). "UT's own" keeps the M3 aim rows of _p1.txt (gP1Own). Guest settings live in _p1guest.txt; the
    // first time it is missing it is seeded once from _p1.txt, so the aim settings (aim assist etc.) made before carry over.
    {
        FSlotProf& S1 = gSlotP[1];
        S1.Assigned = true; S1.Index = -1;
        gP1Own = gGuest;
        _snwprintf_s(Path, _countof(Path), _TRUNCATE, L"%s\\_p1.txt", gDir);
        bool HaveOwn = ParseFile(Path, &ProfileKV, &gP1Own);
        if (HaveOwn) UTSplit_Log(L"profiles: player 1 (UT's own) aim settings from %s", Path);
        Controls_ParseDone(gP1Own);
        gP1Own.Name[0] = 0; gP1Own.Key[0] = 0; gP1Own.DirtyMs = 0;
        S1.Guest = gGuest;
        _snwprintf_s(Path, _countof(Path), _TRUNCATE, L"%s\\_p1guest.txt", gDir);
        if (ParseFile(Path, &ProfileKV, &S1.Guest))
        {
            Controls_ParseDone(S1.Guest);
            UTSplit_Log(L"profiles: player 1 Guest settings from %s", Path);
        }
        else if (HaveOwn)
        {
            S1.Guest = gP1Own;
            UTSplit_Log(L"profiles: MIGRATED _p1.txt -> _p1guest.txt (player 1 Guest starts with the old player 1 pad settings: yaw %.0f "
                        L"pitch %.0f curve %d assist %d deadzone %.2f/%.2f)", S1.Guest.YawSpeed, S1.Guest.PitchSpeed, S1.Guest.AimCurve,
                        S1.Guest.AimAssist, S1.Guest.DeadZone, S1.Guest.DeadZoneOuter);
            SaveFile(Path, S1.Guest, true);
        }
        S1.Guest.Name[0] = 0; S1.Guest.Key[0] = 0; S1.Guest.DirtyMs = 0;
        if (!_wcsicmp(gP1Choice, L"ut")) gP1UT = true;
        else if (_wcsicmp(gP1Choice, L"guest") != 0)
        {
            S1.Index = FindKey(gP1Choice);
            if (S1.Index < 0) { UTSplit_Log(L"profiles: player 1's profile \"%s\" is gone; Guest", gP1Choice); wcscpy_s(gP1Choice, L"guest"); }
        }
        UTSplit_Log(L"profiles: player 1 plays as %s", gP1UT ? L"UT's own profile" : S1.Index >= 0 ? gProf[S1.Index].Name : L"Guest (\"Player 1\")");
    }
    UTSplit_Log(L"profiles: store %s: %d profile(s); guest defaults invert %d fov %.0f sens %.2f autoswitch %d", gDir, gNumProf,
                gGuest.InvertLook, gGuest.Fov, gGuest.LookSens, gGuest.AutoSwitch);
    for (int i = 0; i < gNumProf; ++i) UTSplit_Log(L"profiles:   [%d] \"%s\" (%s.txt)", i, gProf[i].Name, gProf[i].Key);
    for (int p = 0; p < 8; ++p) if (gPadLast[p][0]) UTSplit_Log(L"profiles:   pad %d last \"%s\"", p, gPadLast[p]);
}

int                Profiles_Count() { return gNumProf; }
const FUTSProfile* Profiles_At(int i) { return (i >= 0 && i < gNumProf) ? &gProf[i] : nullptr; }
const FUTSProfile* Profiles_GuestDefaults() { return &gGuest; }
FUTSProfile*       Profiles_GuestDefaultsEdit() { return &gGuest; }
void Profiles_GuestDefaultsSave()
{
    if (!gStoreOk) return;
    wchar_t Path[MAX_PATH * 2];
    _snwprintf_s(Path, _countof(Path), _TRUNCATE, L"%s\\_guest.txt", gDir);
    bool Ok = SaveFile(Path, gGuest, true);
    UTSplit_Log(L"profiles: saved guest defaults -> %s (invert %d fov %.0f sens %.2f deadzone %.2f crouch %s binds %d)%s", Path,
                gGuest.InvertLook, gGuest.Fov, gGuest.LookSens, gGuest.DeadZone, gGuest.CrouchToggle ? L"toggle" : L"hold",
                gGuest.HasBinds, Ok ? L"" : L" FAILED");
}

int Profiles_Create(const wchar_t* CleanName, const FUTSProfile* From)
{
    wchar_t Clean[UTS_NAME_MAX + 1];
    if (!gStoreOk || Profiles_CheckName(CleanName, Clean) != 0) return -1;
    FUTSProfile P = From ? *From : gGuest;
    wcscpy_s(P.Name, Clean);
    MakeKey(Clean, P.Key);
    P.DirtyMs = 0;
    int i = gNumProf++;
    gProf[i] = P;
    UTSplit_Log(L"profiles: created \"%s\" (key %s)", P.Name, P.Key);
    SaveProfile(i);
    return i;
}

bool Profiles_Delete(int Index)
{
    if (Index < 0 || Index >= gNumProf) return false;
    wchar_t Path[MAX_PATH * 2];
    PathFor(gProf[Index].Key, Path, _countof(Path));
    BOOL Ok = DeleteFileW(Path);
    UTSplit_Log(L"profiles: deleted \"%s\" (%s) -> %d", gProf[Index].Name, Path, Ok ? 1 : 0);
    for (int s = 1; s <= UTS_MAX_SLOTS; ++s)
    {
        FSlotProf& SP = gSlotP[s];
        if (!SP.Assigned) continue;
        if (SP.Index == Index) { SP.Guest = gProf[Index]; SP.Guest.Name[0] = 0; SP.Guest.Key[0] = 0; SP.Guest.DirtyMs = 0; SP.Index = -1; }
        else if (SP.Index > Index) --SP.Index;
    }
    for (int i = Index; i + 1 < gNumProf; ++i) gProf[i] = gProf[i + 1];
    --gNumProf;
    if (!gP1UT && gSlotP[1].Index < 0 && _wcsicmp(gP1Choice, L"guest") != 0)   // 0.0.0.19: P1's own profile: P1 goes on as its Guest
    {
        SaveP1Guest();
        SaveP1Choice();
    }
    return true;
}

int Profiles_PadLast(int Pad)
{
    if (Pad < 0 || Pad >= 8 || !gPadLast[Pad][0]) return -1;
    return FindKey(gPadLast[Pad]);
}

void Profiles_SetPadLast(int Pad, int Index)
{
    if (Pad < 0 || Pad >= 8 || !gStoreOk) return;
    const wchar_t* Key = (Index >= 0 && Index < gNumProf) ? gProf[Index].Key : L"";
    if (!wcscmp(gPadLast[Pad], Key)) return;
    wcsncpy_s(gPadLast[Pad], Key, _TRUNCATE);
    SavePadLast();
    UTSplit_Log(L"profiles: pad %d remembers %s", Pad, Key[0] ? Key : L"Guest");
}

// ---------------------------------------------------------------------------
// Slots
// ---------------------------------------------------------------------------
static FSlotProf& SP(int Slot)
{
    static FSlotProf Dummy;
    if (Slot < 1 || Slot > UTS_MAX_SLOTS) return Dummy;
    FSlotProf& S = gSlotP[Slot];
    if (!S.Assigned) { S.Assigned = true; S.Index = -1; S.Guest = gGuest; }
    _snwprintf_s(S.GuestName, _countof(S.GuestName), _TRUNCATE, L"Player %d", Slot);
    return S;
}

int Profiles_SlotIndex(int Slot) { return SP(Slot).Index; }
bool Profiles_SlotUTOwn(int Slot) { return Slot == 1 && gP1UT; }
FUTSProfile* Profiles_SlotData(int Slot)
{
    FSlotProf& S = SP(Slot);
    if (Slot == 1 && gP1UT) return &gP1Own;
    return (S.Index >= 0 && S.Index < gNumProf) ? &gProf[S.Index] : &S.Guest;
}
const wchar_t* Profiles_SlotName(int Slot)
{
    FSlotProf& S = SP(Slot);
    if (Slot == 1 && gP1UT)
    {
        const wchar_t* N = UTSplit_P1UTName();
        return N[0] ? N : L"UT profile";
    }
    return (S.Index >= 0 && S.Index < gNumProf) ? gProf[S.Index].Name : S.GuestName;
}
int Profiles_SlotUsing(int Index)
{
    for (int s = 1; s <= UTS_MAX_SLOTS; ++s)
        if (gSlotP[s].Assigned && gSlotP[s].Index == Index) return s;
    return 0;
}

static void* SlotPSOf(void* LP);
static void* P1WatchLP();

// 0.0.0.19: Player 1: Guest (its own kept settings), a named profile, or UTS_PROFILE_UT. The UT side follows on the next
// Profiles_Watch(1) (the overlay forces one at once).
static void AssignP1(int Index, bool KeepSettings)
{
    FSlotProf& S = SP(1);
    if (S.Index >= 0 && S.Index < gNumProf && gProf[S.Index].DirtyMs) SaveProfile(S.Index);
    FUTSProfile Cur = *Profiles_SlotData(1);
    if (Index == UTS_PROFILE_UT) { gP1UT = true; S.Index = -1; }
    else
    {
        gP1UT = false;
        if (Index >= gNumProf || Index < -1) Index = -1;
        S.Index = Index;
        if (Index < 0 && KeepSettings) { S.Guest = Cur; S.Guest.Name[0] = 0; S.Guest.Key[0] = 0; S.Guest.DirtyMs = 0; SaveP1Guest(); }
    }
    UTSplit_Log(L"profiles: P1 plays as %s%s", gP1UT ? L"UT's own profile" : Index >= 0 ? gProf[Index].Name : L"Guest",
                (!gP1UT && Index < 0 && KeepSettings) ? L" (keeps its settings)" : L"");
    SaveP1Choice();
    void* LP = P1WatchLP();
    UTSplit_SetSlotName(1, gP1UT ? nullptr : Profiles_SlotName(1), LP ? SlotPSOf(LP) : nullptr);
}

void Profiles_AssignSlot(int Slot, int Index, bool KeepSettings)
{
    if (Slot < 1 || Slot > UTS_MAX_SLOTS) return;
    if (Slot == 1) { AssignP1(Index, KeepSettings); return; }
    FSlotProf& S = SP(Slot);
    if (S.Index >= 0 && S.Index < gNumProf && gProf[S.Index].DirtyMs) SaveProfile(S.Index);   // switching saves the old one first
    FUTSProfile Cur = *Profiles_SlotData(Slot);
    if (Index >= gNumProf || Index < -1) Index = -1;
    S.Index = Index;
    if (Index < 0) { S.Guest = KeepSettings ? Cur : gGuest; S.Guest.Name[0] = 0; S.Guest.Key[0] = 0; S.Guest.DirtyMs = 0; }
    UTSplit_Log(L"profiles: P%d plays as %s%s", Slot, Index >= 0 ? gProf[Index].Name : L"Guest",
                (Index < 0 && KeepSettings) ? L" (keeps its settings)" : L"");
    UTSplit_SetSlotName(Slot, Profiles_SlotName(Slot), nullptr);
}

void Profiles_SlotFreed(int Slot)
{
    if (Slot < 2 || Slot > UTS_MAX_SLOTS) return;   // 0.0.0.19: Player 1's choice lives for the whole run
    FSlotProf& S = gSlotP[Slot];
    if (S.Assigned && S.Index >= 0 && S.Index < gNumProf && gProf[S.Index].DirtyMs) SaveProfile(S.Index);
    S = FSlotProf{};
    S.Index = -1;
    gWatch[Slot] = FWatch{};
}

void Profiles_Tick()
{
    ULONGLONG Now = GetTickCount64();
    for (int i = 0; i < gNumProf; ++i)
        if (gProf[i].DirtyMs && Now - gProf[i].DirtyMs >= 1000) SaveProfile(i);
}

// ---------------------------------------------------------------------------
// UT side
// ---------------------------------------------------------------------------
struct alignas(8) FNameOut { uint8_t B[16]; };
struct FKeyAbi { uint64_t Name; void* DetailsObj; void* DetailsRef; };
struct FInputAxisProperties { float DeadZone, Sensitivity, Exponent; uint8_t bInvert; uint8_t Pad[3]; };
struct FStringAbi { wchar_t* Data; int32_t Num, Max; };

typedef void  (*LPVoid_t)(void* LP);
typedef int   (*LPGetControllerId_t)(const void* LP);
typedef void* (*LPGetProfile_t)(void* LP);
typedef uint32_t (*PPO_t)();
typedef void* (*StaticClass_t)();
typedef void  (*FNameCtor_t)(FNameOut* This, const wchar_t* Name, int FindType);
typedef void* (*FindProp_t)(const void* Struct, uint64_t Name);
typedef int   (*PropOffset_t)(const void* Prop);
typedef void  (*BoolSet_t)(const void* Prop, void* Container, bool Value, int ArrayIndex);
typedef bool  (*IsChildOf_t)(const void* Struct, const void* Other);
typedef void* (*Dup_t)(const void* Src, void* Outer, uint64_t Name, int Flags, void* Class, int Mode, int InternalFlags);
typedef void* (*Transient_t)();
typedef void  (*ApplyAll_t)(void* Profile, void* LP);
typedef bool  (*GetAxisProps_t)(void* PI, FKeyAbi* Key, FInputAxisProperties* Out);
typedef void  (*SetAxisProps_t)(void* PI, FKeyAbi* Key, const FInputAxisProperties* In);
typedef void* (*Malloc_t)(size_t, uint32_t);
typedef void  (*Free_t)(void*);

static LPVoid_t pOrigSaveProfile, pOrigSaveLocalProfile;
static LPGetControllerId_t pGetCid;
static LPGetProfile_t pGetProfile;
static FNameCtor_t pFNameCtor;
static FindProp_t pFindProp;
static PropOffset_t pPropOffset;
static BoolSet_t pBoolSet;
static IsChildOf_t pIsChildOf;
static Dup_t pDup;
static Transient_t pTransient;
static ApplyAll_t pApplyAll;
static GetAxisProps_t pGetAxis;
static SetAxisProps_t pSetAxis;
static Malloc_t pMalloc;
static Free_t pFree;
static StaticClass_t pClsProfile, pClsUTPC, pClsPC, pClsCam;
static uint32_t gOffCurProfile = 0;
static bool gUTReady = false, gFieldsTried = false, gFieldsOk = false;
// reflected offsets
static int   oPlayerName = -1, oPlayerFOV = -1, oCfgFOV = -1, oCam = -1, oPI = -1, oPS = -1, oDefFOV = -1;
static void* propAutoSwitch = nullptr;
static int   gAutoByte = -1;            // 0.0.0.19: byte offset + mask of bAutoWeaponSwitch in the object (probed, see ResolveFields)
static uint8_t gAutoMask = 0;
// 0.0.0.19 Player 1 live overrides (UT's real profile object: see the save guards)
static void* gP1AutoObj = nullptr;      // profile object whose bAutoWeaponSwitch carries our value
static int   gP1UTAuto = -1, gP1OurAuto = -1;   // UT's own value / ours on it (-1 = no override)
static bool  gP1Ours = false;           // the last P1 apply was a Guest / named profile (false = UT's own, nothing of ours)
static ULONGLONG gP1CheckMs = 0;
static float gP1FovLogged = -1.f;
static uint64_t gKeyRightX = 0, gKeyRightY = 0;
static int   gBlockedLogs = 0;

static const size_t OFF_UObject_Class = 0x10;
static const size_t OFF_UPlayer_PlayerController = 0x30;

template <typename T>
static bool Res(T& Out, const wchar_t* Mod, const char* Name)
{
    HMODULE M = GetModuleHandleW(Mod);
    Out = M ? (T)GetProcAddress(M, Name) : nullptr;
    if (!Out) UTSplit_Log(L"profiles: MISSING export %S", Name);
    return Out != nullptr;
}

static uint64_t NameOf(const wchar_t* S)
{
    FNameOut N = {};
    pFNameCtor(&N, S, 0 /*FNAME_Find*/);
    uint64_t V; memcpy(&V, &N, 8);
    return V;
}

static void* Prop(void* Cls, const wchar_t* Name)
{
    uint64_t N = NameOf(Name);
    void* P = (N && Cls) ? pFindProp(Cls, N) : nullptr;
    if (!P) UTSplit_Log(L"profiles: property %s not found", Name);
    return P;
}
static int Off(void* Cls, const wchar_t* Name)
{
    void* P = Prop(Cls, Name);
    int O = P ? pPropOffset(P) : -1;
    return (O > 0 && O < 0x4000) ? O : -1;
}

static bool IsA(const void* Obj, StaticClass_t Cls)
{
    if (!Obj || !Cls) return false;
    void* C = *(void**)((const uint8_t*)Obj + OFF_UObject_Class);
    return C && pIsChildOf(C, Cls());
}

static bool ResolveFields()
{
    if (gFieldsTried) return gFieldsOk;
    gFieldsTried = true;
    void* CP = pClsProfile(); void* CUTPC = pClsUTPC(); void* CPC = pClsPC(); void* CCam = pClsCam();
    oPlayerName = Off(CP, L"PlayerName");
    oPlayerFOV = Off(CP, L"PlayerFOV");
    propAutoSwitch = Prop(CP, L"bAutoWeaponSwitch");
    oCfgFOV = Off(CUTPC, L"ConfigDefaultFOV");
    oCam = Off(CPC, L"PlayerCameraManager");
    oPI = Off(CPC, L"PlayerInput");
    oPS = Off(CPC, L"PlayerState");
    oDefFOV = Off(CCam, L"DefaultFOV");
    // 0.0.0.19: the bool's storage byte and mask, header-free: set it on a zeroed scratch "container" through the exported
    // UBoolProperty::SetPropertyValue_InContainer and see which bit it touched (GetOffset_ForInternal is the storage start).
    if (propAutoSwitch)
    {
        static uint8_t Scratch[0x4000 + 16];
        int O = pPropOffset(propAutoSwitch);
        if (O > 0 && O < 0x4000)
        {
            memset(Scratch, 0, sizeof(Scratch));
            pBoolSet(propAutoSwitch, Scratch, true, 0);
            for (int b = O; b < O + 8 && b < (int)sizeof(Scratch); ++b)
                if (Scratch[b]) { gAutoByte = b; gAutoMask = Scratch[b]; break; }
        }
        UTSplit_Log(L"profiles: bAutoWeaponSwitch storage +0x%x mask 0x%02x (probed)", gAutoByte, gAutoMask);
    }
    gKeyRightX = NameOf(L"Gamepad_RightX");
    gKeyRightY = NameOf(L"Gamepad_RightY");
    UTSplit_Log(L"profiles: reflected offsets: UUTProfileSettings PlayerName 0x%x PlayerFOV 0x%x bAutoWeaponSwitch %p; "
                L"AUTPlayerController ConfigDefaultFOV 0x%x; APlayerController PlayerCameraManager 0x%x PlayerInput 0x%x "
                L"PlayerState 0x%x; APlayerCameraManager DefaultFOV 0x%x; UUTLocalPlayer CurrentProfileSettings 0x%x (REA said 0x5e0)",
                oPlayerName, oPlayerFOV, propAutoSwitch, oCfgFOV, oCam, oPI, oPS, oDefFOV, gOffCurProfile);
    gFieldsOk = oPlayerName > 0 && oPlayerFOV > 0 && propAutoSwitch && oCfgFOV > 0 && oCam > 0 && oPI > 0 && oPS > 0 && oDefFOV > 0;
    if (!gFieldsOk) UTSplit_Log(L"profiles: some fields missing; the missing parts are skipped");
    return gFieldsOk;
}

static bool IsExtraPlayer(void* LP) { return LP && pGetCid && pGetCid(LP) != 0; }

static int ReadAuto(void* Obj) { return (Obj && gAutoByte > 0) ? ((((uint8_t*)Obj)[gAutoByte] & gAutoMask) ? 1 : 0) : -1; }

// 0.0.0.19: Player 1 on a Guest / named profile: our auto weapon switch sits on UT's real profile object. Around every P1
// save UT's own value goes back in (Swap true), then ours again (Swap false), so user_profile_2.local never gets ours.
// A value that is neither ours nor UT's was set in UT's own menu: it becomes UT's own (ours comes back on the next check).
static void P1SaveSwap(void* LP, bool Before)
{
    if (gP1OurAuto < 0 || !gP1AutoObj || !propAutoSwitch || !LP || !gUTReady) return;
    void* Obj = *(void**)((uint8_t*)LP + gOffCurProfile);
    if (Obj != gP1AutoObj) return;
    if (Before)
    {
        int Cur = ReadAuto(Obj);
        if (Cur >= 0 && Cur != gP1OurAuto) gP1UTAuto = Cur;
        pBoolSet(propAutoSwitch, Obj, gP1UTAuto != 0, 0);
        UTSplit_Log(L"profiles: P1 save: UT's own auto weapon switch %d put back for the save (ours %d)", gP1UTAuto, gP1OurAuto);
    }
    else pBoolSet(propAutoSwitch, Obj, gP1OurAuto != 0, 0);
}

// UUTLocalPlayer::SaveProfileSettings / SaveLocalProfileSettings: one file (user_profile_2.local) for every local
// player, so only ControllerId 0 (P1) may save. Our own values persist in our text files.
static void HookSaveProfile(void* LP)
{
    if (IsExtraPlayer(LP))
    {
        if (gBlockedLogs < 20) { ++gBlockedLogs; UTSplit_Log(L"profiles: SaveProfileSettings blocked for ControllerId %d (user_profile_2 is P1's)", pGetCid(LP)); }
        return;
    }
    P1SaveSwap(LP, true);
    if (UTSplit_SlotNameOurs(1) && gBlockedLogs < 40)
    { ++gBlockedLogs; UTSplit_Log(L"profiles: P1 save: UT's own name \"%s\" goes into UT's profile (not ours)", UTSplit_P1UTName()); }
    UTSplit_P1Saving(true);   // UT sets PlayerName = GetNickname() first
    pOrigSaveProfile(LP);
    UTSplit_P1Saving(false);
    P1SaveSwap(LP, false);
}
static void HookSaveLocalProfile(void* LP)
{
    if (IsExtraPlayer(LP))
    {
        if (gBlockedLogs < 20) { ++gBlockedLogs; UTSplit_Log(L"profiles: SaveLocalProfileSettings blocked for ControllerId %d", pGetCid(LP)); }
        return;
    }
    P1SaveSwap(LP, true);
    UTSplit_P1Saving(true);
    pOrigSaveLocalProfile(LP);
    UTSplit_P1Saving(false);
    P1SaveSwap(LP, false);
}

// Test driver: utsplit.p1save -> UT's SaveProfileSettings on P1's local player, entered at the export (= through our hook).
bool Profiles_Exec(const wchar_t* Rest)
{
    if (_wcsicmp(Rest, L"p1save") != 0) return false;
    HMODULE UT = GetModuleHandleW(L"UE4-UnrealTournament-Win64-Shipping.dll");
    LPVoid_t Entry = UT ? (LPVoid_t)GetProcAddress(UT, "?SaveProfileSettings@UUTLocalPlayer@@UEAAXXZ") : nullptr;
    void* LP = Players_SlotLP(1);
    UTSplit_Log(L"profiles: utsplit.p1save: SaveProfileSettings(LP %p)%s", LP, Entry && LP ? L"" : L" not possible");
    if (Entry && LP) Entry(LP);
    return true;
}

int Profiles_PrepareHooks(funchook* Hooks)
{
    const wchar_t* Core = L"UE4-Core-Win64-Shipping.dll";
    const wchar_t* CUO = L"UE4-CoreUObject-Win64-Shipping.dll";
    const wchar_t* Eng = L"UE4-Engine-Win64-Shipping.dll";
    const wchar_t* UT = L"UE4-UnrealTournament-Win64-Shipping.dll";
    PPO_t PPOCur = nullptr;
    bool Ok = true;
    Ok &= Res(pOrigSaveProfile, UT, "?SaveProfileSettings@UUTLocalPlayer@@UEAAXXZ");
    Ok &= Res(pOrigSaveLocalProfile, UT, "?SaveLocalProfileSettings@UUTLocalPlayer@@MEAAXXZ");
    Ok &= Res(pGetCid, Eng, "?GetControllerId@ULocalPlayer@@QEBAHXZ");
    if (!Ok) { UTSplit_Log(L"profiles: save guards OFF (missing exports)"); return -1; }
    int R1 = funchook_prepare(Hooks, (void**)&pOrigSaveProfile, (void*)&HookSaveProfile);
    int R2 = funchook_prepare(Hooks, (void**)&pOrigSaveLocalProfile, (void*)&HookSaveLocalProfile);

    bool U = true;
    U &= Res(pGetProfile, UT, "?GetProfileSettings@UUTLocalPlayer@@UEAAPEAVUUTProfileSettings@@XZ");
    U &= Res(PPOCur, UT, "?__PPO__CurrentProfileSettings@UUTLocalPlayer@@SAIXZ");
    U &= Res(pFNameCtor, Core, "??0FName@@QEAA@PEB_WW4EFindName@@@Z");
    U &= Res(pMalloc, Core, "?Malloc@FMemory@@SAPEAX_KI@Z");
    U &= Res(pFree, Core, "?Free@FMemory@@SAXPEAX@Z");
    U &= Res(pFindProp, CUO, "?FindPropertyByName@UStruct@@QEBAPEAVUProperty@@VFName@@@Z");
    U &= Res(pPropOffset, CUO, "?GetOffset_ForInternal@UProperty@@QEBAHXZ");
    U &= Res(pBoolSet, CUO, "?SetPropertyValue_InContainer@UBoolProperty@@QEBAXPEAX_NH@Z");
    U &= Res(pIsChildOf, CUO, "?IsChildOf@UStruct@@QEBA_NPEBV1@@Z");
    U &= Res(pDup, CUO, "?StaticDuplicateObject@@YAPEAVUObject@@PEBV1@PEAV1@VFName@@W4EObjectFlags@@PEAVUClass@@W4Type@EDuplicateMode@@W4EInternalObjectFlags@@@Z");
    U &= Res(pTransient, CUO, "?GetTransientPackage@@YAPEAVUPackage@@XZ");
    U &= Res(pApplyAll, UT, "?ApplyAllSettings@UUTProfileSettings@@QEAAXPEAVUUTLocalPlayer@@@Z");
    U &= Res(pClsProfile, UT, "?StaticClass@UUTProfileSettings@@SAPEAVUClass@@XZ");
    U &= Res(pClsUTPC, UT, "?StaticClass@AUTPlayerController@@SAPEAVUClass@@XZ");
    U &= Res(pClsPC, Eng, "?StaticClass@APlayerController@@SAPEAVUClass@@XZ");
    U &= Res(pClsCam, Eng, "?StaticClass@APlayerCameraManager@@SAPEAVUClass@@XZ");
    U &= Res(pGetAxis, Eng, "?GetAxisProperties@UPlayerInput@@QEAA_NUFKey@@AEAUFInputAxisProperties@@@Z");
    U &= Res(pSetAxis, Eng, "?SetAxisProperties@UPlayerInput@@QEAAXUFKey@@AEBUFInputAxisProperties@@@Z");
    if (U)
    {
        gOffCurProfile = PPOCur();
        gUTReady = gOffCurProfile > 0x28 && gOffCurProfile < 0x4000;
    }
    UTSplit_Log(L"profiles: prepare SaveProfileSettings=%d SaveLocalProfileSettings=%d; UT apply %s (CurrentProfileSettings +0x%x)",
                R1, R2, gUTReady ? L"ready" : L"OFF", gOffCurProfile);
    return (R1 == 0 && R2 == 0) ? 0 : -2;
}

static void SetFStr(void* Obj, int Offset, const wchar_t* Text)
{
    FStringAbi& S = *(FStringAbi*)((uint8_t*)Obj + Offset);
    int N = (int)wcslen(Text) + 1;
    wchar_t* D = (wchar_t*)pMalloc(sizeof(wchar_t) * N, 0);
    memcpy(D, Text, sizeof(wchar_t) * N);
    if (S.Data) pFree(S.Data);
    S.Data = D; S.Num = S.Max = N;
}

struct FAxisBase { void* PI; float SensX, SensY; uint8_t InvY; bool HaveX, HaveY; float AppliedX; bool Applied; };
static FAxisBase gAxisBase[8];

static float CurSens(void* PI, uint64_t Key, bool* Have)
{
    FInputAxisProperties P = {};
    FKeyAbi K = { Key, nullptr, nullptr };
    *Have = pGetAxis(PI, &K, &P);
    return P.Sensitivity;
}

// Base = UT's own right-stick properties of this PlayerInput, read the first time we see it. An entry whose current
// value is not what we applied is a new object at a reused address: read it again.
static FAxisBase* AxisBase(void* PI)
{
    FAxisBase* B = nullptr;
    for (FAxisBase& X : gAxisBase) if (X.PI == PI) { B = &X; break; }
    if (B && B->Applied && B->HaveX)
    {
        bool H; float S = CurSens(PI, gKeyRightX, &H);
        if (H && fabsf(S - B->AppliedX) < 1e-4f) return B;
    }
    else if (B && !B->Applied) return B;
    if (!B) { static int Next = 0; B = &gAxisBase[Next++ % 8]; }
    *B = FAxisBase{};
    B->PI = PI;
    FInputAxisProperties P = {};
    FKeyAbi K1 = { gKeyRightX, nullptr, nullptr };
    if (pGetAxis(PI, &K1, &P)) { B->SensX = P.Sensitivity; B->HaveX = true; }
    FKeyAbi K2 = { gKeyRightY, nullptr, nullptr };
    if (pGetAxis(PI, &K2, &P)) { B->SensY = P.Sensitivity; B->InvY = P.bInvert & 1; B->HaveY = true; }
    UTSplit_Log(L"profiles: PlayerInput %p right stick base: X %s sens %.2f, Y %s sens %.2f invert %d", PI, B->HaveX ? L"ok" : L"(no axis config)",
                B->SensX, B->HaveY ? L"ok" : L"(no axis config)", B->SensY, B->InvY);
    return B;
}

static void SetAxis(void* PI, uint64_t Key, float Sens, int Invert)
{
    FInputAxisProperties P = {};
    FKeyAbi K = { Key, nullptr, nullptr };
    if (!pGetAxis(PI, &K, &P)) return;
    P.Sensitivity = Sens;
    if (Invert >= 0) P.bInvert = (uint8_t)((P.bInvert & ~1) | (Invert & 1));
    FKeyAbi K2 = { Key, nullptr, nullptr };
    pSetAxis(PI, &K2, &P);
}

// Our fields -> the player's UUTProfileSettings and PC (per player; nothing global, no SaveConfig).
static void ApplyFields(int Slot, void* LP, bool Name, const wchar_t* Why)
{
    if (!gUTReady || !LP) return;
    ResolveFields();
    FUTSProfile* D = Profiles_SlotData(Slot);
    const wchar_t* Nm = Profiles_SlotName(Slot);
    void* Obj = *(void**)((uint8_t*)LP + gOffCurProfile);
    bool ObjOk = Obj && IsA(Obj, pClsProfile);
    const bool P1 = Slot == 1;   // 0.0.0.19: UT's real profile: no PlayerFOV / PlayerName writes, auto switch under the save guard
    if (ObjOk && P1)
    {
        if (propAutoSwitch && gAutoByte > 0)
        {
            if (Obj != gP1AutoObj || gP1OurAuto < 0) { gP1AutoObj = Obj; gP1UTAuto = ReadAuto(Obj); }   // a new object: UT's own value
            else if (ReadAuto(Obj) != gP1OurAuto) gP1UTAuto = ReadAuto(Obj);                            // changed in UT's menu
            gP1OurAuto = D->AutoSwitch ? 1 : 0;
            pBoolSet(propAutoSwitch, Obj, gP1OurAuto != 0, 0);
        }
    }
    else if (ObjOk)
    {
        if (oPlayerFOV > 0) *(float*)((uint8_t*)Obj + oPlayerFOV) = D->Fov;
        if (propAutoSwitch) pBoolSet(propAutoSwitch, Obj, D->AutoSwitch != 0, 0);
        if (oPlayerName > 0) SetFStr(Obj, oPlayerName, Nm);
    }
    void* PC = *(void**)((uint8_t*)LP + OFF_UPlayer_PlayerController);
    bool UTPC = PC && IsA(PC, pClsUTPC);
    float CamFOV = -1.f, SX = -1.f, SY = -1.f;
    if (UTPC && oCfgFOV > 0) *(float*)((uint8_t*)PC + oCfgFOV) = D->Fov;
    void* Cam = (PC && oCam > 0) ? *(void**)((uint8_t*)PC + oCam) : nullptr;
    if (Cam && IsA(Cam, pClsCam) && oDefFOV > 0) { *(float*)((uint8_t*)Cam + oDefFOV) = D->Fov; CamFOV = D->Fov; }
    void* PI = (PC && oPI > 0) ? *(void**)((uint8_t*)PC + oPI) : nullptr;
    if (PI && gKeyRightX && gKeyRightY && !P1)   // P1: the pad's right stick is aim.cpp's; the mouse stays UT's own
    {
        FAxisBase* B = AxisBase(PI);
        if (B->HaveX) { SX = B->SensX * D->LookSens; SetAxis(PI, gKeyRightX, SX, -1); B->AppliedX = SX; B->Applied = true; }
        if (B->HaveY) { SY = B->SensY * D->LookSens; SetAxis(PI, gKeyRightY, SY, B->InvY ^ (D->InvertLook ? 1 : 0)); }
    }
    if (Name)
    {
        void* PS = (PC && oPS > 0) ? *(void**)((uint8_t*)PC + oPS) : nullptr;
        UTSplit_SetSlotName(Slot, Nm, PS);
    }
    UTSplit_Log(L"profiles: P%d applied (%s): \"%s\" profile obj %p%s; FOV %.0f (ConfigDefaultFOV %s, camera %s); invert look %d; "
                L"look sens %.2f (RightX %.2f RightY %.2f); auto weapon switch %d", Slot, Why, Nm, Obj, ObjOk ? L"" : L" (NOT a UUTProfileSettings)",
                D->Fov, UTPC ? L"set" : L"-", CamFOV > 0 ? L"set" : L"-", D->InvertLook, D->LookSens, SX, SY, D->AutoSwitch);
    Controls_Apply(Slot, LP, ObjOk ? Obj : nullptr, PC, PI, Why);   // M2: deadzone, crouch mode, pad bindings (this PC only)
}

static bool gCallersLogged = false;

// New LP: duplicate P1's UUTProfileSettings (keybinds, weapon priorities, HUD come along), set our fields, ApplyAllSettings.
static void Attach(int Slot, void* LP, void* LP0)
{
    if (!gUTReady) return;
    ResolveFields();
    void** Cur = (void**)((uint8_t*)LP + gOffCurProfile);
    void* Old = *Cur;
    void* P1Obj = LP0 ? *(void**)((uint8_t*)LP0 + gOffCurProfile) : nullptr;
    void* New = nullptr;
    if (P1Obj && IsA(P1Obj, pClsProfile))
    {
        // StaticDuplicateObject(Src, GetTransientPackage(), NAME_None, RF_AllFlags, nullptr, EDuplicateMode::Normal, EInternalObjectFlags::AllFlags)
        New = pDup(P1Obj, pTransient(), 0, 0x07ffffff, nullptr, 0, (int)0xFF800000u);
    }
    if (New && IsA(New, pClsProfile))
    {
        // CurrentProfileSettings is a UPROPERTY, so the GC keeps the duplicate alive through the LP.
        *Cur = New;
        // ApplyAllSettings calls SetNickname(PlayerName) and ApplyInputSettings: give it our name first.
        if (oPlayerName > 0) SetFStr(New, oPlayerName, Profiles_SlotName(Slot));
        if (oPlayerFOV > 0) *(float*)((uint8_t*)New + oPlayerFOV) = Profiles_SlotData(Slot)->Fov;
        pApplyAll(New, LP);
    }
    UTSplit_Log(L"profiles: P%d UUTProfileSettings: UT's own %p, P1's %p -> duplicate %p%s; GetProfileSettings() = %p", Slot, Old, P1Obj,
                New, New ? L" (ApplyAllSettings done)" : L" FAILED (kept UT's own)", pGetProfile(LP));
    ApplyFields(Slot, LP, true, L"join");
    if (!gCallersLogged && pGetProfile(LP))
    {
        gCallersLogged = true;
        UTSplit_Log(L"profiles: P%d has a non-null profile object, so the unchecked GetProfileSettings()-> callers "
                    L"(SUTPlayerInfoDialog.cpp:958, UTLocalPlayer.cpp:5857 chat, :7240 tutorial) are safe for it", Slot);
    }
}

static void* SlotPSOf(void* LP)
{
    if (!LP || !gUTReady) return nullptr;
    ResolveFields();
    void* PC = *(void**)((uint8_t*)LP + OFF_UPlayer_PlayerController);
    return (PC && oPS > 0) ? *(void**)((uint8_t*)PC + oPS) : nullptr;
}

// 0.0.0.19: back to UT's own: FOV from UT's profile (PlayerFOV), UT's auto switch, UT's name, UT's binds and deadzones.
static void RestoreP1(void* LP, const wchar_t* Why)
{
    ResolveFields();
    void* Obj = *(void**)((uint8_t*)LP + gOffCurProfile);
    bool ObjOk = Obj && IsA(Obj, pClsProfile);
    void* PC = *(void**)((uint8_t*)LP + OFF_UPlayer_PlayerController);
    float Fov = (ObjOk && oPlayerFOV > 0) ? *(float*)((uint8_t*)Obj + oPlayerFOV) : -1.f;
    if (Fov >= 60.f && Fov <= 170.f && PC)
    {
        if (IsA(PC, pClsUTPC) && oCfgFOV > 0) *(float*)((uint8_t*)PC + oCfgFOV) = Fov;
        void* Cam = oCam > 0 ? *(void**)((uint8_t*)PC + oCam) : nullptr;
        if (Cam && IsA(Cam, pClsCam) && oDefFOV > 0) *(float*)((uint8_t*)Cam + oDefFOV) = Fov;
    }
    if (gP1OurAuto >= 0 && gP1AutoObj == Obj && ObjOk && gP1UTAuto >= 0) pBoolSet(propAutoSwitch, Obj, gP1UTAuto != 0, 0);
    gP1OurAuto = -1; gP1AutoObj = nullptr; gP1FovLogged = -1.f;
    UTSplit_SetSlotName(1, nullptr, SlotPSOf(LP));
    void* PI = (PC && oPI > 0) ? *(void**)((uint8_t*)PC + oPI) : nullptr;
    Controls_P1Restore(LP, ObjOk ? Obj : nullptr, PC, PI);
    UTSplit_Log(L"profiles: P1 back to UT's own (%s): FOV %.0f (UT profile), auto weapon switch %d, name \"%s\", UT's binds", Why, Fov,
                gP1UTAuto, UTSplit_P1UTName());
}

// 0.0.0.19: once a second while P1 plays as Guest / named: UT re-applies its own settings now and then (ApplyAllSettings on
// login / its settings menu): put our FOV and auto switch back; controls.cpp re-checks the live bind table itself.
static void VerifyP1(void* LP)
{
    FUTSProfile* D = Profiles_SlotData(1);
    void* PC = *(void**)((uint8_t*)LP + OFF_UPlayer_PlayerController);
    if (!PC) return;
    bool Fix = false;
    if (IsA(PC, pClsUTPC) && oCfgFOV > 0 && fabsf(*(float*)((uint8_t*)PC + oCfgFOV) - D->Fov) > 0.01f) Fix = true;
    void* Obj = *(void**)((uint8_t*)LP + gOffCurProfile);
    if (gAutoByte > 0 && Obj && (Obj != gP1AutoObj || ReadAuto(Obj) != (D->AutoSwitch ? 1 : 0))) Fix = true;
    if (Fix)
    {
        if (gP1FovLogged != D->Fov)   // first time for this value: the full apply (logged); after that silent writes only
        {
            UTSplit_Log(L"profiles: P1: UT re-applied its own settings; ours again (FOV %.0f, auto switch %d)", D->Fov, D->AutoSwitch);
            gP1FovLogged = D->Fov;
            ApplyFields(1, LP, false, L"check");
            return;
        }
        if (IsA(PC, pClsUTPC) && oCfgFOV > 0) *(float*)((uint8_t*)PC + oCfgFOV) = D->Fov;
        void* Cam = oCam > 0 ? *(void**)((uint8_t*)PC + oCam) : nullptr;
        if (Cam && IsA(Cam, pClsCam) && oDefFOV > 0) *(float*)((uint8_t*)Cam + oDefFOV) = D->Fov;
        if (gAutoByte > 0 && Obj && IsA(Obj, pClsProfile))
        {
            if (Obj != gP1AutoObj || gP1OurAuto < 0) { gP1AutoObj = Obj; gP1UTAuto = ReadAuto(Obj); }
            else if (ReadAuto(Obj) != gP1OurAuto) gP1UTAuto = ReadAuto(Obj);
            gP1OurAuto = D->AutoSwitch ? 1 : 0;
            pBoolSet(propAutoSwitch, Obj, gP1OurAuto != 0, 0);
        }
    }
    void* PI = oPI > 0 ? *(void**)((uint8_t*)PC + oPI) : nullptr;
    Controls_Apply(1, LP, (Obj && IsA(Obj, pClsProfile)) ? Obj : nullptr, PC, PI, L"check");
}

static void WatchP1(void* LP, bool Force)
{
    FWatch& W = gWatch[1];
    void* PC = *(void**)((uint8_t*)LP + OFF_UPlayer_PlayerController);
    if (!PC) return;   // travel: wait for the new PC
    const bool Ours = !gP1UT;
    if (LP != W.LP || PC != W.PC || Force || Ours != gP1Ours)
    {
        const wchar_t* Why = Ours != gP1Ours ? L"profile switch" : LP != W.LP ? L"player 1" : PC != W.PC ? L"new PC (travel)" : L"profile switch";
        bool Was = gP1Ours;
        W.LP = LP; W.PC = PC; gP1Ours = Ours;
        if (Ours) ApplyFields(1, LP, true, Why);
        else if (Was) RestoreP1(LP, Why);
        gP1CheckMs = GetTickCount64();
        return;
    }
    ULONGLONG Now = GetTickCount64();
    if (Ours && Now - gP1CheckMs >= 1000) { gP1CheckMs = Now; VerifyP1(LP); }
}

void Profiles_Watch(int Slot, void* LP, void* LP0, bool Force)
{
    if (Slot == 1) { if (LP && gUTReady) WatchP1(LP, Force); return; }
    if (Slot < 2 || Slot > UTS_MAX_SLOTS || !LP || !gUTReady) return;
    FWatch& W = gWatch[Slot];
    void* PC = *(void**)((uint8_t*)LP + OFF_UPlayer_PlayerController);
    if (LP != W.LP)
    {
        W.LP = LP; W.PC = PC;
        Attach(Slot, LP, LP0);
        return;
    }
    if (Force) { W.PC = PC; ApplyFields(Slot, LP, true, L"profile switch"); return; }
    if (PC && PC != W.PC)
    {
        W.PC = PC;
        ApplyFields(Slot, LP, true, L"new PC (travel)");
    }
}

// Review fix: slot 1's watch is never freed (Profiles_SlotFreed skips it), so its LP may outlive the ULocalPlayer (game
// instance / world gone): it counts only while it is still the game instance's first player; otherwise the watch is reset
// (WatchP1 applies again to the next first player).
typedef void* (*GetPtr_t)(const void*);
static void* CurrentFirstLP()
{
    static GetPtr_t pVPGI = nullptr, pFirst = nullptr;
    static bool Tried = false;
    if (!Tried)
    {
        Tried = true;
        HMODULE Eng = GetModuleHandleW(L"UE4-Engine-Win64-Shipping.dll");
        pVPGI = Eng ? (GetPtr_t)GetProcAddress(Eng, "?GetGameInstance@UGameViewportClient@@QEBAPEAVUGameInstance@@XZ") : nullptr;
        pFirst = Eng ? (GetPtr_t)GetProcAddress(Eng, "?GetFirstGamePlayer@UGameInstance@@QEBAPEAVULocalPlayer@@XZ") : nullptr;
    }
    void* VC = UTSplit_ViewportClient();
    void* GI = (VC && pVPGI) ? pVPGI(VC) : nullptr;
    return (GI && pFirst) ? pFirst(GI) : nullptr;
}
static void* P1WatchLP()
{
    FWatch& W = gWatch[1];
    if (W.LP && W.LP != CurrentFirstLP()) W = FWatch{};
    return W.LP;
}
static void* LPForSlot(int Slot)
{
    if (Slot == 1) return P1WatchLP();
    return (Slot >= 2 && Slot <= UTS_MAX_SLOTS) ? gWatch[Slot].LP : nullptr;
}
void* Profiles_SlotLP(int Slot) { return LPForSlot(Slot); }
void* Profiles_SlotPS(int Slot) { return SlotPSOf(LPForSlot(Slot)); }

void Profiles_Edited(int Slot)
{
    FSlotProf& S = SP(Slot);
    if (Slot == 1 && gP1UT) { SaveP1Own(); return; }   // "UT's own": aim rows only (_p1.txt); nothing else of ours is applied
    if (Slot == 1 && S.Index < 0) SaveP1Guest();      // 0.0.0.19: Player 1's Guest settings are kept (_p1guest.txt)
    if (S.Index >= 0 && S.Index < gNumProf && !gProf[S.Index].DirtyMs) gProf[S.Index].DirtyMs = GetTickCount64();
    void* LP = LPForSlot(Slot);
    if (LP) ApplyFields(Slot, LP, false, L"edit");
}
