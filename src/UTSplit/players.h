// UTSplit M1 T2 — player slots P1..P4, join (hold A) / leave (hold Back+Start), re-add after travel, join hint.
#pragma once
#include <stdint.h>

// ---- Bridge: implemented in UTSplit.cpp ----
void  UTSplit_Log(const wchar_t* Fmt, ...);
void* UTSplit_AddPlayer(void* GameInstance, int ControllerId);     // CreateLocalPlayer(Id, Err, true) + pad mode
bool  UTSplit_RemovePlayer(void* GameInstance, int ControllerId);  // RemoveLocalPlayer (refuses the primary player)

// ---- Players module ----
enum { UTS_MAX_SLOTS = 4 };   // P1..P4

void Players_Init(const wchar_t* CmdLine, int WantPlayers, int PadOffset);
bool Players_Enabled();                                  // -utsplit=N (N >= 1) and not -utsplit_join=0
void Players_Tick(void* ViewportClient, void* GameInstance, void* World);
bool Players_Exec(const wchar_t* Rest);                  // "utsplit." already stripped; true = handled

// Called by the input hooks for every tracked gamepad key event (after the pad state was updated).
// Event: 0 pressed, 1 released, 2 repeat. Returns true if the event must be swallowed.
bool Players_OnPadKey(int Pad, int Key, int Event, bool Synthetic);
bool Players_ShouldSwallowPad(int Pad);                  // unowned pad in kbm mode (would otherwise drive P1)
int  Players_EffectiveControllerId(int Pad);             // the player ControllerId of raw pad Pad: Pad + 1 with the kbm offset,
                                                         // else the 0.0.0.17 slot map (P1's pad -> 0, see Players_P1PadSlot)
int  Players_EngineControllerId(int Pad);                // 0.0.0.17: the id our InputKey/InputAxis hooks hand the engine for raw pad
                                                         // Pad (kbm: unchanged, the engine adds its offset; pad mode: the slot map)
bool Players_P1PadMode();                                // 0.0.0.17: "Player 1 uses: Gamepad" (the old Players_EffectiveControllerId(0) == 0)
int  Players_P1PadSlot();                                // 0.0.0.17: XInput slot of Player 1's pad, -1 = none yet (first to press Start/A)
bool Players_OnPadPress(int Pad, int Key);               // 0.0.0.17: Start/A press on raw pad Pad: may make it Player 1's pad.
                                                         // 0.0.0.21: any press on a free pad may take over a player whose pad
                                                         // is lost; true = that press was the reclaim (swallow it)
void Players_PadConnection(int Pad, bool Connected);     // XInput poll: P1's pad gone -> the next Start/A takes over (0.0.0.17);
                                                         // P2..P4's pad gone >= 2 s -> lost, any free pad takes over (0.0.0.21)
void Players_SetLostPadRemove(bool Remove);              // 0.0.0.21: settings row "Lost pad": Wait (false) / Remove after 30 s
bool Players_PadLost(int Slot);                          // 0.0.0.21: P2..P4 waiting for a pad
void Players_SetP1PadChoice(int Choice);                 // 0.0.0.17: settings row "Player 1 pad": -1 first to press, 0..3 that slot
int  Players_OwnerSlot(int Pad);                         // 1..4, 0 = no player
int  Players_SlotForControllerId(int ControllerId);      // tracked/reserved slot, else the slot a new player would get
int  Players_SlotForLocalPlayer(void* LocalPlayer);      // 1..4 by LP / ControllerId (not by view cell), 0 = unknown
void Players_RequestLeave(int Slot);                     // deferred to the next Tick (never removes inside an input hook)
void Players_WireOverlay();
// Join picker (M1 T4): the slot whose picker this pad drives (reserved, no player yet), 0 = none
int  Players_ReservedSlot(int Pad);
void Players_PickerDone(int Slot, int ProfileIndex);     // -1 = Guest; the player is created on the next Tick
void Players_PickerCancel(int Slot, const wchar_t* Why); // nothing is created                              // install the overlay hooks (slot map, leave, join hint)

// M2 (settings.cpp): join options, live. JoinKey = EPadKey (input.h); HintMode 0 off | 1 when a pad is used | 2 10 s at start.
struct FUTSJoinOptions { int JoinKey; int JoinHoldMs; int HintMode; int MaxPlayers; int LeaveHoldMs; };
void Players_GetOptions(FUTSJoinOptions* Out);
void Players_SetOptions(const FUTSJoinOptions& In);
int  Players_HostSlot();                               // 0.0.0.10: 1, or the lowest joined pad player when P1 is keyboard+mouse
bool Players_InMenuWorld();                              // UT-Entry (main menu) world
bool Players_MatchUp();                                  // 0.0.0.19: a match world is up (joins allowed)
void* Players_SlotLP(int Slot);                          // M3: that slot's ULocalPlayer (P1 = first player), null = none
int   Players_SlotPad(int Slot);                         // M3: raw pad id of that slot (-1 = none, e.g. P1 on keyboard/mouse)

// ---- Overlay API (drawing is overlay.cpp's job) ----
void           UTSplit_Note(int Slot, const wchar_t* Text, float Seconds);  // a short note in that player's view
const wchar_t* UTSplit_NoteText(int Slot);                                  // current note or nullptr
const wchar_t* UTSplit_JoinHintText(int Pad);   // raw pad id; -1 = the level-start hint (mode 2). nullptr = none
