// UTSplit M2 T1 — match options page (DESIGN.md §6, reference §4): game type, map, URL options, mutators, saved sets.
//
// P1's pause page -> "Match options" (standalone only). Every "on exit" row is applied by exactly one
// `open <Map>?Game=<class>?...?Mutator=<list>` when the page is left with changes; Time limit, Goal score (DM, TDM, Duel)
// and Bots apply now through the exported AUTGameState::SetTimeLimit/SetGoalScore and AUTGameMode::SetBotCount.
// Files: Documents\UnrealTournament\Saved\UTSplit\matchopts.txt (last used) and matchsets\<key>.txt (saved sets).
#pragma once
#include <stddef.h>

// ---- Bridge: implemented in UTSplit.cpp ----
bool UTSplit_EngineExec(const wchar_t* Cmd);   // UUTGameEngine::Exec on the current world (e.g. "open DM-Chill?Game=DM")

// ---- Module ----
void MatchOpts_Init();                          // resolve exports, register the overlay pages (after Overlay_Prepare)
void MatchOpts_Tick(void* GameInstance, void* World);   // deferred apply (travel) + post-travel field writes
bool MatchOpts_Exec(const wchar_t* Rest);       // "utsplit.mo ..." (dump | maps | url); Rest has "utsplit." stripped
bool MatchOpts_LastUrl(wchar_t* Out, size_t Count);     // URL of the last used options (-utsplit_map=last); false = none
// 0.0.0.10
struct funchook;
int  MatchOpts_PrepareHooks(funchook* Hooks);   // ModifyDamage (self / falling damage), CheckRelevance (power-ups); after Init
bool MatchOpts_Quick(int Slot);                 // quick match: random map (small first with 2+ players), current options, now
const wchar_t* MatchOpts_QuickReason(int Slot); // nullptr = the pause-page row is enabled, else the greyed reason
// 0.0.0.12 (main-menu Splitscreen page)
bool MatchOpts_StartPending(int Slot);                  // start a match now with the pending options (matchopts.txt / page)
void MatchOpts_PendingText(wchar_t* Out, size_t Count); // "DM-Chill, Deathmatch" for the Start match row
