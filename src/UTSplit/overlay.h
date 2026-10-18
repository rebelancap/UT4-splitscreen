// UTSplit overlay: per-player menu renderer (AUTHUD::PostRender hook) and pause menu (M1 T3).
// Header-free like UTSplit.cpp: everything UE is resolved by decorated export name in overlay.cpp.
#pragma once
#include <stdint.h>
#include <stddef.h>

struct funchook;

// Host services provided by UTSplit.cpp (set once in StartupModule before Overlay_Prepare).
struct FOverlayHost
{
    void (*Log)(const wchar_t* Fmt, ...);
    void* (*GetGameInstance)();     // current UGameInstance* (null before the first viewport tick)
};

// Resolve exports and funchook_prepare the PostRender hook. Call before funchook_install.
// Returns funchook's result (0 = ok); non-zero leaves the overlay disabled.
int  Overlay_Prepare(funchook* Hooks, const FOverlayHost& Host);

// Console commands after "utsplit." (Rest = text after the prefix). Returns true if handled:
//   okey <slot> <FKeyName> <0|1|2>   synthetic key into that player's overlay (2 = tap)
//   opage <slot> dev                 dev page with Choice/Slider/Text/Disabled rows
//   oaxis <slot> <FKeyName> <value>  synthetic axis (Gamepad_LeftY/LeftX), threshold 0.5
//   note <slot> <seconds> <text>     transient note
//   hint <slot> [text]               stub join-hint text in that slot's cell (empty = clear)
bool Overlay_Exec(const wchar_t* Rest);

// ---------------------------------------------------------------------------
// Entry points for the input/join code (m1-join). Slot = player number 1..4.
// ---------------------------------------------------------------------------
// Returns true when the overlay consumed the key (menu open, or Start that toggles it):
// the caller should then swallow the event (not pass it to the game).
bool UTSplit_OverlayKey(int Slot, const wchar_t* Key, bool Pressed);
// Stick axis (Gamepad_LeftY up/down rows, Gamepad_LeftX change). Same return rule.
bool UTSplit_OverlayAxis(int Slot, const wchar_t* Key, float Value);
bool UTSplit_OverlayIsOpen(int Slot);
// M1 T4: open the join picker for a reserved slot (no player yet; drawn in P1's view). Preselect = profile index or -1.
// Accept -> Players_PickerDone, B/Start -> Players_PickerCancel. False if the overlay is off.
bool UTSplit_OverlayOpenPicker(int Slot, int PreselectProfile);
void UTSplit_OverlayClose(int Slot);
// Notes are stored by players.cpp (UTSplit_Note / UTSplit_NoteText); the overlay draws them (footer, or its own plate
// if no menu is open).
void UTSplit_Note(int Slot, const wchar_t* Text, float Seconds);
const wchar_t* UTSplit_NoteText(int Slot);

// Hooks the join code installs (null = built-in stub):
// slot for a ULocalPlayer* (default: ControllerId + 1).
extern int (*gUTSplitSlotForLocalPlayer)(void* LocalPlayer);
// "Leave game" confirmed for Slot (default: log stub). Called on the game thread.
extern void (*gUTSplitLeaveHandler)(int Slot);
// Join hint text to draw at the bottom of Slot's cell, or null (default: text set by `utsplit.hint`).
extern const wchar_t* (*gUTSplitJoinHintProvider)(int Slot);

void UTSplit_RequestLeave(int Slot);
void UTSplit_SetJoinHint(int Slot, const wchar_t* Text);   // dev stub text (utsplit.hint), used by the default provider

// ---------------------------------------------------------------------------
// M2: pages provided by other modules (settings.cpp, controls.cpp, ...). Page ids >= 100. The overlay owns navigation,
// drawing, the page stack and notes; the module builds the rows (every frame) and handles accept / change / raw keys.
// ---------------------------------------------------------------------------
enum EUTSRowKind { UTS_RK_Action, UTS_RK_Choice, UTS_RK_Slider, UTS_RK_Submenu, UTS_RK_Disabled, UTS_RK_Text };   // = overlay ERowKind
enum
{
    UTS_PAGE_EXT_FIRST = 100,
    UTS_PAGE_SETTINGS = 100,          // P1: Splitscreen settings (settings.cpp)
    UTS_PAGE_CONTROLS = 110,          // that player's Controls (controls.cpp)
    UTS_PAGE_CONTROLS_GUEST = 111,    // Guest defaults - Controls
    UTS_PAGE_BUTTONS = 112,           // that player's Buttons
    UTS_PAGE_BUTTONS_GUEST = 113,     // Guest defaults - Buttons
    UTS_EXT_MAX_ROWS = 48,
};
struct FUTSRow
{
    int Kind; const wchar_t* Label; const wchar_t* Help; const wchar_t* Reason; int Action; int Arg;
    const wchar_t* const* Choices; int NumChoices; int* ChoiceVal;   // Choice
    float* SliderVal; float Min, Max, Step; const wchar_t* Fmt;       // Slider
};
struct FUTSPageOut
{
    wchar_t Title[64];
    FUTSRow Rows[UTS_EXT_MAX_ROWS];
    int     NumRows;
    wchar_t Buf[UTS_EXT_MAX_ROWS][64];
    int     NumBuf;
    const wchar_t* Use(const wchar_t* Fmt, ...);   // a label buffer that lives as long as this page build
    FUTSRow& Add(int Kind, const wchar_t* Label, int Action, const wchar_t* Help = nullptr, const wchar_t* Reason = nullptr, int Arg = 0);
};
struct FUTSPageOps
{
    void (*Build)(int Slot, int Page, FUTSPageOut& Out);
    void (*Action)(int Slot, int Page, const FUTSRow& Row);            // Action / Submenu row accepted
    void (*Changed)(int Slot, int Page, const FUTSRow& Row);           // Choice / Slider value changed (already written)
    bool (*Key)(int Slot, int Page, const wchar_t* Key, bool Pressed); // sees every key first while the page is on top; true = consumed
    bool (*Capturing)(int Slot);                                       // true = stick navigation is swallowed (button capture)
};
bool UTSplit_RegisterPages(int FirstPage, int NumPages, const FUTSPageOps* Ops);
bool UTSplit_PageRegistered(int Page);
void UTSplit_OverlayPush(int Slot, int Page, int SelRow);
void UTSplit_OverlayPop(int Slot);
int  UTSplit_OverlayTopPage(int Slot);    // -1 = closed
