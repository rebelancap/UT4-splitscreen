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
// M3: aim assist marker for Slot's cell: 0 none, 1 Low (yellow +), 2 Standard (green +). Null = never.
extern int (*gUTSplitAssistMark)(int Slot);
// Join hint text to draw at the bottom of Slot's cell, or null (default: text set by `utsplit.hint`).
extern const wchar_t* (*gUTSplitJoinHintProvider)(int Slot);

void UTSplit_RequestLeave(int Slot);
void UTSplit_SetJoinHint(int Slot, const wchar_t* Text);   // dev stub text (utsplit.hint), used by the default provider

// ---------------------------------------------------------------------------
// M2: external pages (one API for every module: matchopts.cpp, settings.cpp, controls.cpp). A provider supplies the
// rows of page ids in [FirstPage, LastPage] (>= UTS_PAGE_EXT); the overlay owns the page stack, drawing, navigation
// and notes. Rows are rebuilt from Build every frame.
// ---------------------------------------------------------------------------
enum
{
    UTS_PAGE_EXT = 100,
    UTS_PAGE_MATCH = 100,             // 100..119 = match options (matchopts.cpp)
    UTS_PAGE_SETTINGS = 120,          // P1: Splitscreen settings (settings.cpp)
    UTS_PAGE_CONTROLS = 130,          // that player's Controls (controls.cpp)
    UTS_PAGE_CONTROLS_GUEST = 131,    // Guest defaults - Controls
    UTS_PAGE_BUTTONS = 132,           // that player's Buttons
    UTS_PAGE_BUTTONS_GUEST = 133,     // Guest defaults - Buttons
};
enum EUTSExtKind
{
    UTS_EXT_ACTION,       // A runs Accept; a non-empty Value is drawn in the right-hand column
    UTS_EXT_CHOICE,       // "<  Value  >"; left/right (and A) run Change(+-1). Bound form: Choices/NumChoices/ChoiceVal set
                          // -> the overlay steps *ChoiceVal itself and then calls Change
    UTS_EXT_CHOICEMENU,   // like CHOICE, but A runs Accept (e.g. opens a list page)
    UTS_EXT_SUBMENU,      // ">" on the right; A runs Accept
    UTS_EXT_DISABLED,     // greyed, Reason on the right, not selectable
    UTS_EXT_TEXT,         // plain text line, not selectable
    UTS_EXT_SLIDER,       // bound: SliderVal/Min/Max/Step/Fmt; the overlay steps *SliderVal and then calls Change
};
enum { UTS_EXT_MAX_ROWS = 64 };
struct FUTSExtRow
{
    int     Kind;          // EUTSExtKind
    int     Id;            // the provider's row id (passed back to Change/Accept)
    wchar_t Label[48];
    wchar_t Value[48];     // CHOICE / CHOICEMENU (unbound), ACTION (right column)
    wchar_t Reason[40];    // DISABLED
    wchar_t Help[96];      // one-line help when selected ("" = none)
    // bound CHOICE / SLIDER (pointers must outlive the frame: module globals or profile fields)
    const wchar_t* const* Choices; int NumChoices; int* ChoiceVal;
    float* SliderVal; float Min, Max, Step; const wchar_t* Fmt;
};
struct FUTSExtPage
{
    wchar_t    Title[64];
    FUTSExtRow Rows[UTS_EXT_MAX_ROWS];
    int        NumRows;
    wchar_t    Foot[96];   // 0.0.0.12: optional extra footer line (e.g. "Not in a game: they apply to the next one.")
};
struct FUTSExtProvider
{
    int FirstPage, LastPage;
    void (*Build)(int Slot, int Page, FUTSExtPage& Out);
    void (*Change)(int Slot, int Page, int RowId, int Dir);   // Dir -1 / +1 (bound rows: the value is already written)
    void (*Accept)(int Slot, int Page, int RowId);            // may call UTSplit_OverlayPush/Pop/Keyboard
    void (*Left)(int Slot, int Page);                         // the page was removed from the stack (B, Start, close)
    bool (*KbDone)(int Slot, int Page, const wchar_t* Text);  // keyboard "done" for a keyboard it opened; true = close it
    const wchar_t* (*EntryReason)(int Slot);                  // pause-page entry row: nullptr = enabled, else greyed reason
    bool (*Key)(int Slot, int Page, const wchar_t* Key, bool Pressed); // sees every key first while its page is on top; true = consumed
    bool (*Capturing)(int Slot);                              // true = stick navigation is swallowed (button capture)
};
void UTSplit_OverlayAddProvider(const FUTSExtProvider& Provider);   // call before the first frame (up to 8)
bool UTSplit_PageRegistered(int Page);
// Append a row (strings are copied, truncated); returns a scratch row when the page is full.
FUTSExtRow& UTSplit_ExtAdd(FUTSExtPage& P, int Kind, int Id, const wchar_t* Label, const wchar_t* Help = nullptr,
                           const wchar_t* Reason = nullptr, const wchar_t* Value = nullptr);
void UTSplit_OverlayPush(int Slot, int Page, int SelRow);
void UTSplit_OverlayPushProfile(int Slot);   // that slot's own profile page (Guest / profiles / UT's own for P1)
void UTSplit_OverlayPop(int Slot);
void UTSplit_OverlayKeyboard(int Slot, const wchar_t* Title);       // name keyboard; KbDone goes to the top page's provider
int  UTSplit_OverlayTopPage(int Slot);    // -1 = closed
// 0.0.0.12: player 1's "Splitscreen" page at the main menu (drawn by the viewport PostRender path, no AUTHUD there).
bool UTSplit_OverlayOpenMain(const wchar_t* Why);   // false = no main-menu draw path (the overlay stays closed)
bool UTSplit_OverlayMainMenuReady();               // the main-menu draw path is installed
