// UT4-splitscreen setup (UT4-splitscreen-<version>-setup.exe): installs the embedded plugin folder into
// <UT4>\UnrealTournament\Plugins\UT4-splitscreen\ (and removes it again). The only other folder it touches is our own
// pre-0.0.0.21 Plugins\UTSplit\ (same plugin, old name), removed on install / update / remove. No game file is touched.
// Switches: /quiet (no dialogs), /uninstall, /dir=<UT4 folder> (skip detection),
//           /detect=<file> (test: write what detection finds, install nothing),
//           /epicdir=<dir> (test: read Epic launcher manifests from <dir>).
// Exit code 0 = done, 1 = error / cancelled.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <commctrl.h>
#include <tlhelp32.h>
#include <bcrypt.h>
#include <string>
#include "version.h"

struct Payload { int id; const wchar_t* rel; };
static const Payload kFiles[] = {
    {201, L"UT4-splitscreen.uplugin"},
    {202, L"BUILD-INFO.txt"},
    {203, L"Binaries\\Win64\\UE4-UT4-splitscreen-Win64-Shipping.dll"},
};
static const wchar_t kGameDll[] = L"UnrealTournament\\Binaries\\Win64\\UE4-UnrealTournament-Win64-Shipping.dll";
static const wchar_t kTitle[] = L"UT4-splitscreen " UTSPLIT_VERSION_W L" setup";
static const wchar_t kPluginDir[] = L"\\UnrealTournament\\Plugins\\UT4-splitscreen";
static const wchar_t kOldPluginDir[] = L"\\UnrealTournament\\Plugins\\UTSplit";   // name before 0.0.0.21

static bool gQuiet = false;

static void Msg(const std::wstring& text, UINT icon = MB_ICONINFORMATION) {
    if (!gQuiet) MessageBoxW(nullptr, text.c_str(), kTitle, MB_OK | icon);
}
static bool IsFile(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
static bool IsDir(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
static std::wstring Parent(const std::wstring& p) {
    size_t s = p.find_last_of(L"\\/");
    return s == std::wstring::npos || s < 3 ? std::wstring() : p.substr(0, s);
}
static std::wstring Widen(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}
static std::string Narrow(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

// A UT4 folder has UnrealTournament\Binaries\Win64\<game dll>. Accept the inner UnrealTournament folder too.
static bool GameRoot(std::wstring& d) {
    while (d.size() > 3 && (d.back() == L'\\' || d.back() == L'/')) d.pop_back();
    if (d.empty()) return false;
    if (IsFile(d + L"\\" + kGameDll)) return true;
    std::wstring up = Parent(d);
    if (!up.empty() && IsFile(up + L"\\" + kGameDll)) { d = up; return true; }
    return false;
}

static std::string ReadText(const std::wstring& path) {
    std::string s;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return s;
    DWORD size = GetFileSize(h, nullptr), got = 0;
    if (size != INVALID_FILE_SIZE && size < (16u << 20)) {
        s.resize(size);
        if (!ReadFile(h, &s[0], size, &got, nullptr)) got = 0;
        s.resize(got);
    }
    CloseHandle(h);
    return s;
}

// Minimal JSON string lookup: value of "key" within s[from, to). Handles \\ \" \/ escapes.
static std::string JsonStr(const std::string& s, size_t from, size_t to, const char* key) {
    std::string k = std::string("\"") + key + "\"";
    size_t p = s.find(k, from);
    if (p == std::string::npos || p >= to) return {};
    p = s.find(':', p + k.size());
    if (p == std::string::npos || p >= to) return {};
    p = s.find('"', p);
    if (p == std::string::npos || p >= to) return {};
    std::string v;
    for (++p; p < to && s[p] != '"'; ++p) {
        if (s[p] == '\\' && p + 1 < to) ++p;
        v += s[p];
    }
    return v;
}

// One JSON object (s[from,to)) from an Epic manifest: UT4 if AppName mentions UnrealTournament.
static bool EpicEntry(const std::string& s, size_t from, size_t to, std::wstring& out) {
    if (JsonStr(s, from, to, "AppName").find("UnrealTournament") == std::string::npos) return false;
    std::wstring d = Widen(JsonStr(s, from, to, "InstallLocation"));
    if (!GameRoot(d)) return false;
    out = d;
    return true;
}

static std::wstring ProgramData() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"ProgramData", buf, MAX_PATH);
    return n && n < MAX_PATH ? std::wstring(buf) : std::wstring(L"C:\\ProgramData");
}

// 1) Epic Games Launcher: Manifests\*.item, then UnrealEngineLauncher\LauncherInstalled.dat.
static bool FromEpic(const std::wstring& manifestDir, std::wstring& out) {
    WIN32_FIND_DATAW fd;
    HANDLE f = FindFirstFileW((manifestDir + L"\\*.item").c_str(), &fd);
    if (f != INVALID_HANDLE_VALUE) {
        bool hit = false;
        do {
            std::string s = ReadText(manifestDir + L"\\" + fd.cFileName);
            hit = EpicEntry(s, 0, s.size(), out);
        } while (!hit && FindNextFileW(f, &fd));
        FindClose(f);
        if (hit) return true;
    }
    std::string s = ReadText(ProgramData() + L"\\Epic\\UnrealEngineLauncher\\LauncherInstalled.dat");
    for (size_t from = 0; from < s.size();) {
        size_t to = s.find('}', from);
        if (to == std::string::npos) to = s.size();
        if (EpicEntry(s, from, to, out)) return true;
        from = to + 1;
    }
    return false;
}

// 2) Next to this exe or in any parent folder.
static bool FromExeDir(std::wstring& out) {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    if (!n || n >= MAX_PATH * 2) return false;
    for (std::wstring d = Parent(buf); !d.empty(); d = Parent(d)) {
        if (IsFile(d + L"\\" + kGameDll)) { out = d; return true; }
    }
    return false;
}

// 3) Ask.
static bool PickFolder(std::wstring& out) {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return false;
    bool ok = false;
    DWORD opt = 0;
    dlg->GetOptions(&opt);
    dlg->SetOptions(opt | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dlg->SetTitle(L"Pick your UnrealTournament folder (the one with Engine and UnrealTournament inside)");
    if (SUCCEEDED(dlg->Show(nullptr))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) { out = p; ok = true; CoTaskMemFree(p); }
            item->Release();
        }
    }
    dlg->Release();
    return ok;
}

static bool GameRunning() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe = {sizeof(pe)};
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &pe); ok && !found; ok = Process32NextW(snap, &pe))
        found = _wcsicmp(pe.szExeFile, L"UE4-Win64-Shipping.exe") == 0;
    CloseHandle(snap);
    return found;
}

static bool Elevated() {
    HANDLE tok = nullptr;
    TOKEN_ELEVATION e = {};
    DWORD n = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    bool r = GetTokenInformation(tok, TokenElevation, &e, sizeof(e), &n) && e.TokenIsElevated;
    CloseHandle(tok);
    return r;
}

static std::string Sha256(const void* data, DWORD len) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    unsigned char h[32] = {};
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return "?";
    BCryptHash(alg, nullptr, 0, (PUCHAR)data, len, h, sizeof(h));
    BCryptCloseAlgorithmProvider(alg, 0);
    static const char hex[] = "0123456789abcdef";
    std::string s;
    for (unsigned char c : h) { s += hex[c >> 4]; s += hex[c & 15]; }
    return s;
}

static bool WriteAll(const std::wstring& path, const void* data, DWORD len) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    bool ok = WriteFile(h, data, len, &put, nullptr) && put == len;
    DWORD err = GetLastError();
    CloseHandle(h);
    if (!ok) SetLastError(err ? err : ERROR_WRITE_FAULT);
    return ok;
}

static bool MakeDir(const std::wstring& d) {
    return CreateDirectoryW(d.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
}

// Writes the three embedded files to dest, then INSTALL-LOG.txt. Returns false with GetLastError set.
static bool Install(const std::wstring& dest) {
    if (!MakeDir(Parent(dest)) || !MakeDir(dest) || !MakeDir(dest + L"\\Binaries") || !MakeDir(dest + L"\\Binaries\\Win64"))
        return false;
    SYSTEMTIME t;
    GetLocalTime(&t);
    char when[64];
    wsprintfA(when, "%04d-%02d-%02d %02d:%02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    std::string log = std::string("UT4-splitscreen ") + UTSPLIT_VERSION_A + " installed " + when + " by UT4-splitscreen setup\r\n" +
                      "to " + Narrow(dest) + "\r\nfiles written (sha256, bytes, path):\r\n";
    for (const Payload& p : kFiles) {
        HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(p.id), MAKEINTRESOURCEW(10)); // RT_RCDATA
        HGLOBAL g = r ? LoadResource(nullptr, r) : nullptr;
        const void* data = g ? LockResource(g) : nullptr;
        DWORD len = r ? SizeofResource(nullptr, r) : 0;
        if (!data) { SetLastError(ERROR_RESOURCE_DATA_NOT_FOUND); return false; }
        if (!WriteAll(dest + L"\\" + p.rel, data, len)) return false;
        char line[64];
        wsprintfA(line, "  %lu  ", len);
        log += "  " + Sha256(data, len) + line + Narrow(p.rel) + "\r\n";
    }
    log += "Remove: run the UT4-splitscreen setup again (Remove) or with /uninstall, or delete this UT4-splitscreen folder.\r\n";
    return WriteAll(dest + L"\\INSTALL-LOG.txt", log.data(), (DWORD)log.size());
}

// Deletes a folder tree. Only ever called with ...\Plugins\UT4-splitscreen or our old ...\Plugins\UTSplit.
static bool RemoveTree(const std::wstring& dir) {
    WIN32_FIND_DATAW fd;
    HANDLE f = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    bool ok = true;
    if (f != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            std::wstring p = dir + L"\\" + fd.cFileName;
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                ok = RemoveTree(p) && ok;
            } else {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL);
                ok = ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(p.c_str()) : DeleteFileW(p.c_str())) && ok;
            }
        } while (FindNextFileW(f, &fd));
        FindClose(f);
    }
    DWORD err = GetLastError();
    if (ok && !RemoveDirectoryW(dir.c_str())) return false;
    if (!ok) SetLastError(err);
    return ok;
}

static std::wstring InstalledVersion(const std::wstring& dest) {
    std::string s = ReadText(dest + L"\\BUILD-INFO.txt");
    size_t n = s.compare(0, 16, "UT4-splitscreen ") == 0 ? 16 : s.compare(0, 8, "UTSplit ") == 0 ? 8 : 0;   // UTSplit = before 0.0.0.21
    if (!n) return L"unknown";
    size_t e = s.find_first_of("\r\n");
    return Widen(s.substr(n, e == std::string::npos ? std::string::npos : e - n));
}

enum Choice { kUpdate = 100, kRemove, kCancel };
static int AskUpdate(const std::wstring& ver) {
    std::wstring head = L"UT4-splitscreen is already installed (version " + ver + L").";
    TASKDIALOG_BUTTON b[] = {{kUpdate, L"Update"}, {kRemove, L"Remove"}, {kCancel, L"Cancel"}};
    TASKDIALOGCONFIG c = {sizeof(c)};
    c.pszWindowTitle = kTitle;
    c.pszMainInstruction = head.c_str();
    c.pszContent = L"Update installs UT4-splitscreen " UTSPLIT_VERSION_W L". Remove deletes the UT4-splitscreen plugin folder.";
    c.pButtons = b;
    c.cButtons = 3;
    c.nDefaultButton = kUpdate;
    c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
    int pick = kCancel;
    if (FAILED(TaskDialogIndirect(&c, &pick, nullptr, nullptr))) {
        int r = MessageBoxW(nullptr, (head + L"\n\nYes = Update, No = Remove, Cancel = do nothing.").c_str(), kTitle,
                            MB_YESNOCANCEL | MB_ICONQUESTION);
        pick = r == IDYES ? kUpdate : r == IDNO ? kRemove : kCancel;
    }
    return pick == IDCANCEL ? kCancel : pick;
}

// Writing into Program Files needs admin: run ourselves again elevated for the same folder and action.
static int RunElevated(const std::wstring& root, bool remove) {
    wchar_t exe[MAX_PATH * 2];
    GetModuleFileNameW(nullptr, exe, MAX_PATH * 2);
    std::wstring args = L"/elevated /dir=\"" + root + L"\"";
    if (remove) args += L" /uninstall";
    if (gQuiet) args += L" /quiet";
    SHELLEXECUTEINFOW se = {sizeof(se)};
    se.fMask = SEE_MASK_NOCLOSEPROCESS;
    se.lpVerb = L"runas";
    se.lpFile = exe;
    se.lpParameters = args.c_str();
    se.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&se) || !se.hProcess) {
        Msg(L"Windows needs administrator rights to change " + root + L", and they were not given. Nothing was changed.",
            MB_ICONERROR);
        return 1;
    }
    WaitForSingleObject(se.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(se.hProcess, &code);
    CloseHandle(se.hProcess);
    return (int)code;
}

static std::wstring ErrText(DWORD err) {
    wchar_t* buf = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, err, 0,
                   (LPWSTR)&buf, 0, nullptr);
    std::wstring s = buf ? buf : L"error " + std::to_wstring(err);
    if (buf) LocalFree(buf);
    return s;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    bool remove = false, elevated = false;
    std::wstring dir, detect, epicDir = ProgramData() + L"\\Epic\\EpicGamesLauncher\\Data\\Manifests";
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; argv && i < argc; ++i) {
        std::wstring a = argv[i];
        if (a.size() > 1 && a[0] == L'-') a[0] = L'/';
        if (!_wcsicmp(a.c_str(), L"/quiet") || !_wcsicmp(a.c_str(), L"/q") || !_wcsicmp(a.c_str(), L"/s")) gQuiet = true;
        else if (!_wcsicmp(a.c_str(), L"/uninstall") || !_wcsicmp(a.c_str(), L"/remove")) remove = true;
        else if (!_wcsicmp(a.c_str(), L"/elevated")) elevated = true;
        else if (!_wcsnicmp(a.c_str(), L"/dir=", 5)) dir = a.substr(5);
        else if (!_wcsnicmp(a.c_str(), L"/detect=", 8)) detect = a.substr(8);
        else if (!_wcsnicmp(a.c_str(), L"/epicdir=", 9)) epicDir = a.substr(9);
    }
    if (argv) LocalFree(argv);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    if (!detect.empty()) {  // test hook: report each detection source, change nothing
        std::wstring e, x;
        std::string r = "epic: " + (FromEpic(epicDir, e) ? Narrow(e) : std::string("(none)")) + "\r\n";
        r += "exedir: " + (FromExeDir(x) ? Narrow(x) : std::string("(none)")) + "\r\n";
        return WriteAll(detect, r.data(), (DWORD)r.size()) ? 0 : 1;
    }

    std::wstring root;
    if (!dir.empty()) {
        root = dir;
        if (!GameRoot(root)) { Msg(L"Not an Unreal Tournament folder (no " + std::wstring(kGameDll) + L"):\n" + dir, MB_ICONERROR); return 1; }
    } else if (!FromEpic(epicDir, root) && !FromExeDir(root)) {
        if (gQuiet) return 1;
        for (;;) {
            if (!PickFolder(root)) return 1;
            if (GameRoot(root)) break;
            Msg(L"That folder is not Unreal Tournament: it has no " + std::wstring(kGameDll) +
                L".\n\nPick the folder with Engine and UnrealTournament inside.", MB_ICONWARNING);
        }
    }

    if (GameRunning()) { Msg(L"Unreal Tournament is running. Close it, then run setup again.", MB_ICONWARNING); return 1; }

    std::wstring dest = root + kPluginDir, old = root + kOldPluginDir;
    if (!remove && !gQuiet && !elevated && (IsDir(dest) || IsDir(old))) {
        int c = AskUpdate(InstalledVersion(IsDir(dest) ? dest : old));
        if (c == kCancel) return 1;
        remove = c == kRemove;
    }

    if (remove) {
        if (!IsDir(dest) && !IsDir(old)) { Msg(L"UT4-splitscreen is not installed in " + root + L"."); return 0; }
        std::wstring gone;
        for (const std::wstring& d : {dest, old}) {
            if (!IsDir(d)) continue;
            if (!RemoveTree(d)) {
                DWORD err = GetLastError();
                if (err == ERROR_ACCESS_DENIED && !Elevated() && !elevated) return RunElevated(root, true);
                Msg(L"Could not remove " + d + L":\n" + ErrText(err), MB_ICONERROR);
                return 1;
            }
            gone += (gone.empty() ? L"" : L"\nand ") + d;
        }
        Msg(L"UT4-splitscreen removed from " + gone + L".");
        return 0;
    }

    if (!Install(dest)) {
        DWORD err = GetLastError();
        if (err == ERROR_ACCESS_DENIED && !Elevated() && !elevated) return RunElevated(root, false);
        Msg(L"Could not install to " + dest + L":\n" + ErrText(err), MB_ICONERROR);
        return 1;
    }
    std::wstring note;
    if (IsDir(old)) {   // the same plugin under its pre-0.0.0.21 name: two copies would load the hooks twice
        if (RemoveTree(old)) {
            note = L"\n\nThe old UTSplit plugin folder (" + old + L") was removed; your settings and profiles are kept.";
            std::string line = "old plugin folder " + Narrow(old) + " (UTSplit, the name before 0.0.0.21) removed\r\n";
            HANDLE h = CreateFileW((dest + L"\\INSTALL-LOG.txt").c_str(), FILE_APPEND_DATA, 0, nullptr, OPEN_EXISTING,
                                   FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h != INVALID_HANDLE_VALUE) { DWORD put = 0; WriteFile(h, line.data(), (DWORD)line.size(), &put, nullptr); CloseHandle(h); }
        } else {
            Msg(L"Installed, but the old UTSplit plugin folder could not be removed:\n" + old + L"\n" + ErrText(GetLastError()) +
                L"\nDelete it by hand before you play (both would load).", MB_ICONWARNING);
            return 1;
        }
    }
    Msg(L"UT4-splitscreen " UTSPLIT_VERSION_W L" installed to " + dest + L"." + note + L"\n\nLaunch Unreal Tournament as usual.");
    return 0;
}
