# UT4-splitscreen — implementation design (M1–M3)

Status: draft, 2026-10-17, written after S1 (two local players render) and
during S2 (pads, match start, P2 name). Maps `docs/REFERENCE-Q3E-UX.md`
(the Quake3e-splitscreen UX) onto Unreal Tournament 4 (UE 4.15, CL 3525360)
as a **header-free funchook plugin** (`src/UTSplit`, base = the S1 plugin).

Every claim marked **UNVERIFIED** has not been checked in the UT source
(`work/ut4-src/`, `release` branch CL 3436913, a little older than the
shipped CL 3525360) or in the shipped export tables
(`work/rea/engine-exports.txt`, `work/rea/ut-exports.txt`, regenerated with
the parser in `work/rea/tools/pe.py`). Everything else was read in the
source or found in the exports.

---------------------------------------------------------------------------
## 0. Scope and non-goals

In scope: 2–4 local players on one window, each with its own view, HUD,
gamepad, profile and pause menu; standalone (offline) matches with bots
first; LAN/listen games later (M3). UT's own menus stay player 1's.

Non-goals: online hubs/matchmaking/Epic login (dead anyway; UT4UU's
community master is P1-only), the reference's Independent mode (one window
per player), more than 4 players (the engine allows 6, the UX does not
need it), Slate/UMG widgets, rebuilding UT with its source.

**Naming (0.0.0.21):** the public name is **UT4-splitscreen** (GitHub `rebelancap/UT4-splitscreen`): plugin folder
`Plugins\UT4-splitscreen\`, `UT4-splitscreen.uplugin`, module `UT4-splitscreen` (DLL
`UE4-UT4-splitscreen-Win64-Shipping.dll`; the 4.15 loader takes the hyphen, `work/m9/SHOTS.txt`), per-user data
`Saved\UT4-splitscreen\`, log `Saved\Logs\UT4-splitscreen.log`, engine category `LogUT4Splitscreen`, release files
`UT4-splitscreen-<v>-*`. On startup the plugin copies an old `Saved\UTSplit\` once to `Saved\UT4-splitscreen\` when
the new dir is missing (via `UT4-splitscreen.migrating`, then a rename; the old dir is never deleted); `install.ps1` and
the setup exe remove an old `Plugins\UTSplit\`. **Internal names stay UTSplit**: the `-utsplit_*` switches, `utsplit.*`
console commands, `UTSplit_*` C++ identifiers, `src/UTSplit/`, and the `work/` history. Older sections below say
`Saved\UTSplit` / `UTSplit.log` where they describe the state at the time; read them as the new names.

---------------------------------------------------------------------------
## 1. Plugin architecture

### 1.1 Module
- `UnrealTournament\Plugins\UT4-splitscreen\` with `UT4-splitscreen.uplugin` (4.15.0,
  Runtime) and `Binaries\Win64\UE4-UT4-splitscreen-Win64-Shipping.dll` (until 0.0.0.20: `Plugins\UTSplit\`,
  `UE4-UTSplit-Win64-Shipping.dll`). The DLL
  exports `InitializeModule` returning an `IModuleInterface`-shaped object
  and carries the RCDATA id-191 module-API resource ("3525109"); both are
  required by the 4.15 module loader (S1).
- All engine/UT calls go through decorated exports resolved with
  `GetProcAddress` (`Resolve(...)` in UTSplit.cpp). Raw field offsets are
  the exception and each one is listed in §1.5 with how it was verified.
- funchook 1.1.1 (vendored, with license) for inline hooks. UT4UU hooks 59
  functions the same way; stacking two funchook hooks on one function is
  untested (STATUS open question) — our hook list avoids UT4UU's known
  targets (`UUTLocalPlayer::ShowMenu/OpenDialog`,
  `AUTPlayerController::SetupInputComponent`, `AUTHUD::DrawHUD`, GameMode
  login) where an alternative exists; see the table.

### 1.2 Hook table

| Hook (decorated export) | Why | Note |
|---|---|---|
| `?Tick@UUTGameViewportClient@@UEAAXM@Z` | per-frame state machine (S1) | already in |
| `?Exec@UUTGameEngine@@UEAA_NPEAVUWorld@@PEB_WAEAVFOutputDevice@@@Z` | our `utsplit.*` console commands (S1) | already in |
| `?InputKey@UGameViewportClient@@UEAA_NPEAVFViewport@@HUFKey@@W4EInputEvent@@M_N@Z` | every key with ControllerId before routing: join gesture, leave gesture, menu navigation, swallow while a player's menu is open | engine class; UT does not override it (export table has no `InputKey@UUTGameViewportClient`) |
| `?InputAxis@UGameViewportClient@@UEAA_NPEAVFViewport@@HUFKey@@MMH_N@Z` | stick axes per ControllerId: aim-feel rewrite (M3), menu cursor/repeat, phantom-pad detection | same |
| `?PostRender@AUTHUD@@UEAAXXZ` | draw our overlay on that player's canvas after UT's HUD | UT4UU hooks `DrawHUD`, not `PostRender`; `AHUD::PostRender` sets up `Canvas` then calls `DrawHUD` — our hook runs the original first, then draws on `this->Canvas` (field offset, §1.5) |
| `?PostRender@UUTGameViewportClient@@UEAAXPEAVUCanvas@@@Z` | 0.0.0.12: draw player 1's overlay at UT's main menu (no AUTHUD there) | after the original; menu world only, and only when AUTHUD::PostRender did not draw slot 1 that frame (§4.6) |
| `?UpdateActiveSplitscreenType@UUTGameViewportClient@@UEAAXXZ` | "Two players: top/bottom vs side by side"; 3-player favour top/bottom | after original, overwrite `ActiveSplitscreenType` (§8) |
| `?PlayerAdded@UUTLocalPlayer@@UEAAXPEAVUGameViewportClient@@H@Z` | give P2..P4 a profile object before anything reads it (§3.3) | UNVERIFIED that this is exported; else hook `?PlayerAdded@ULocalPlayer@@` in Engine and test `IsA(UUTLocalPlayer)` |
| `?GetProfileSettings@UUTLocalPlayer@@UEAAPEAVUUTProfileSettings@@XZ` | fallback only: return P1's profile when ours is null | virtual, exported; use only if §3.3 fails |
| `?ShowMenu@UUTLocalPlayer@@UEAAXAEBVFString@@@Z` | block UT's full-window menu for players ≠ P1 | UT4UU hooks this too — prefer swallowing the Esc/Start key for P2..P4 in `InputKey` and keep this hook off |

### 1.3 Per-player state (`SplitPlayer`, index = slot 1..4)

```
struct SplitPlayer {
  int   Slot;            // 1..4, sparse, never renumbered (ref §1.1)
  int   ControllerId;    // -1 = not joined; 0 = kb/m (+pad0 unless offset)
  void* LocalPlayer;     // ULocalPlayer* (null until CreateLocalPlayer)
  Profile* Profile;      // null = Guest (in-memory copy of guest defaults)
  MenuState Menu;        // page stack, row, note timer, keyboard state
  JoinState Join;        // hold start time, latch, picker open
  float Sticks[4]; bool Keys[32]; double LastRealInput; // for hint/heal
};
struct SplitState { SplitPlayer P[5]; SplitSettings Host; MatchOptions Srv; }
```

### 1.4 Flow per frame
1. `InputKey/InputAxis` hooks (event-driven, any thread? — no: Slate feeds
   them on the game thread) update `SplitPlayer` input state, run join /
   leave / menu state machines, and return `true` (consumed) when that
   player's menu or picker owns the input; otherwise call the original.
2. `Tick` hook: pending actions (create/remove player, `open` URL,
   screenshot, profile autosave debounce 1000 ms, join-hint timers).
3. `AUTHUD::PostRender` hook: find the `SplitPlayer` for `this->PlayerOwner`
   (`AHUD::PlayerOwner` → `APlayerController::Player` → compare with
   `LocalPlayer`) and draw its overlay inside its own canvas (the canvas is
   already the player's viewport rect, see §8).

### 1.5 Raw offsets (keep this list complete)

| Field | Offset | Verified by |
|---|---|---|
| `UPlayer::PlayerController` | +0x30 | S1 (Ghidra + run) |
| `UEngine` FExec sub-object for `Exec` | +0x28 | S1 (crash + Ghidra) |
| `UGameViewportClient::ActiveSplitscreenType` (1 byte) | +0x78 | M2: Ghidra, engine 0x1805673a0 + UT 0x1802b7910 (§8) |
| `UPlayerInput::ActionMappings` (TArray, not reflected) | +0x140 | M2: Ghidra `ForceRebuildingKeyMaps` 0x180a9f6a0 |
| `UStruct::PropertiesSize` / `MinAlignment` | +0x40 / +0x44 | M2: Class.h 4.15 (element stride of FKeyConfigurationInfo / FInputActionKeyMapping) |
| `UGameMapsSettings::bOffsetPlayerGamepadIds` | +0x5b (S1 note) | S2 verifies; the ini key is the fallback |
| `AHUD::Canvas`, `AHUD::PlayerOwner` | UNVERIFIED | Ghidra: `AHUD::PostRender` / `DrawText` use them |
| `UUTLocalPlayer::CurrentProfileSettings` | UNVERIFIED (REA said +0x5e0) | `?__PPO__CurrentProfileSettings@UUTLocalPlayer@@SAIXZ` is exported and returns the property offset — call it at startup instead of hard-coding |
| `UUTLocalPlayer::PlayerNickname`, `bPlayingOffline`, `LoginPhase` | via `__PPO__` exports if present, else Ghidra | needed for naming/offline |
| `APlayerController::PlayerInput` | reflection (0x490) | M1 T4 (FindPropertyByName) |
| `AUTHUD::bShowComsMenu / bShowWeaponWheel / bShowDropMenu` (bools, not UPROPERTY) | +0x9c1 / +0x9c2 / +0x9c3 | M3: Ghidra `ToggleComsMenu` @0x1802ddf70, `ToggleWeaponWheel` @0x1802de3c0 (drop = next bool in UTHUD.h); `work/rea-m3-aim.md` |
| `AUTPlayerState::Team` / `AUTTeamInfo::TeamIndex` (u8) | +0x440 / +0x390 | M1 (Ghidra `ServerSwitchTeam_Implementation`); M3 reads them from any PlayerState (targets) |
| M3 reflected (logged at startup): APlayerController InputYawScale/InputPitchScale/MyHUD/PlayerCameraManager, AController ControlRotation/PlayerState, APlayerCameraManager DefaultFOV, AGameStateBase PlayerArray, AActor Owner | 0x584 / 0x588 / 0x418 / 0x420, 0x3b8 / 0x3a8, 0x3a0, 0x3a0, 0x98 | FindPropertyByName at runtime (not hard-coded) |
| `AActor::Role` (uint8) | +0x118 | M3 LAN: Ghidra `UNetConnection::HandleClientPlayer` 0x1806d9520 + reflection at startup |
| `APlayerController::Player` / `NetPlayerIndex` (uint8) / `NetConnection` | +0x3f0 / +0x52c / +0x570 | M3 LAN: Ghidra `OnNetCleanup` 0x1808311b0, `OnActorChannelOpen` 0x180830f30 + reflection |
| `UNetConnection::PlayerController` / `Children` / `Driver` / `OwningActor` / `State` | +0x30 / +0x48 / +0x58 / +0x90 / +0x124 | M3 LAN: Ghidra `HandleClientPlayer`, `IsSplitscreenPlayer` 0x18082ce10 + reflection (State: Ghidra only) |
| `UChildConnection::Parent`, `UNetDriver::ServerConnection`, `UWorld::NetDriver` | +0x336a8, +0x70, +0x38 | M3 LAN: Ghidra `IsSplitscreenPlayer`, `OnActorChannelOpen`, `UWorld::GetNetMode` 0x1800a9c20 + reflection |
| vtable slot `HandleClientPlayer` | +0x268 | M3 LAN: `OnActorChannelOpen`; checked at startup against the exported `UNetConnection::HandleClientPlayer` |
| `UProperty::Offset_Internal` (shipping) / `UBoolProperty` FieldSize, ByteOffset, ByteMask, FieldMask (uint8 x4) | +0x50 / +0x78..+0x7B | 0.0.0.10-mo run1 dump (header says +0x4C); native bool `01 00 01 ff`, bitfield `01 00 01 01`; checked at startup per bool (`matchopts: bool ...`) |
| `FAssetData::TagsAndValues` TMap: data / Num / inline bits / heap bits / NumBits; element stride 0x20 (FName +0, FString +8) | +0x00 / +0x08 / +0x10 / +0x20 / +0x28 | 0.0.0.10-mo: 4.15 SparseArray/BitArray/Set.h; run1 table of 129 maps (§6.5) |
| 0.0.0.10 reflected (logged): AUTGameMode bAmmoIsLimited / DefaultInventory / bAllowOvertime (bit 0x01), AUTTeamGameMode MercyScore, AUTGameState SpawnProtectionTime / bWeaponStay (bit 0x01) / PlayerArray, AUTCharacter Owner / Controller / Health / HealthMax / bDamageHurtsHealth / MaxSpeedPctModifier, AUTPickupInventory InventoryType | 0x699 / 0x688 / 0x5c4, 0x95c, 0x460 / 0x450 / 0x3a0, 0x98 / 0x3c0 / 0x914 / 0x91c / 0x924 / 0xf08, 0x588 | FindPropertyByName at runtime (not hard-coded); runB applies each (§6.6) |

| 0.0.0.12: `AHUD::Canvas` is the only field `AHUD::DrawRect/DrawText/DrawLine/GetTextSize` read | +0x3d0 (`__PPO__Canvas`) | capstone over the exports @0x180587dd0 / 0x180587e80 / 0x180587800 / 0x18059eae0 + `IsCanvasValid_WarnIfNot` @0x1805a7770 (`work/rea-m5.md` §2): the main-menu path draws through a zeroed stand-in block with only +0x3d0 set |
| 0.0.0.12: `AUTHUD` font fields (read by `GetFontFromSizeIndex` @0x1802daa40, e.g. +0x508 = size 3) | called on the AUTHUD class default object | fonts set in AUTHUD's constructor (UTHUD.cpp:56-59) |
| 0.0.0.17: `FSlateApplication` FGenericApplicationMessageHandler sub-object (the `this` of the exported `OnControllerButtonPressed/Released` / `OnControllerAnalog` hooks; `utsplit.slatekey` calls them with `CurrentApplication.Object + 0xB8`) | +0xB8 | dumpbin /disasm of UE4-Slate `OnControllerButtonPressed` @0x18005c0b0 (`lea rcx,[r14-0B8h]` before `ProcessKeyDownEvent` @0x18006c910; same in `OnControllerAnalog` @0x18005bee0). Signatures: `(this, FName by value in rdx, int32 ControllerId, bool IsRepeat)` / `(…, float Value in xmm3)`: rdx goes straight into `FKey::FKey(FName)`, r8d = id, r9b / xmm3 kept |

Rule: prefer an exported getter; where only a field exists, prefer the
`__PPO__<Field>` export (UT builds export these for reflected properties);
Ghidra last.

---------------------------------------------------------------------------
## 2. Join and leave flow (reference §1)

### 2.1 Controller identity
- **On by default (M3, 0.0.0.8):** an installed plugin behaves as `-utsplit=1` (join by hold A, menus, aim feel) with no
  switch. `-utsplit=0` turns it off for one run; the Splitscreen settings row "Splitscreen: Disabled (next launch)"
  (`splitscreen "disabled"` in settings.txt) turns it off for every launch, and then only `-utsplit=N` turns it back on
  (the page is unreachable while it is off). Off = the hooks pass everything through (as before M3 without switches).
  With nothing pressed on a pad, a plain launch is vanilla: keyboard/mouse events are never ours (counted and logged as
  pass-through), there is no hint and nothing is swallowed. Once a pad is used during a match in keyboard+mouse mode,
  the hint appears and that unowned pad is swallowed (it would otherwise drive P1 with one local player) — a solo
  player who wants to play with a pad sets "Player 1 uses: Gamepad".
- **0.0.0.10: "Player 1 uses" defaults to Gamepad** (reference §1.3; Austin plays P1 on a pad): with no `p1_uses` in
  settings.txt (or a file from <= 0.0.0.9, which always wrote the old default `"kbm"`; migrated once, logged, file
  re-saved with `settings_version "2"`) pad 0 = P1 and keyboard + mouse drive P1 at the same time (engine: both are
  ControllerId 0). settings.txt is read in StartupModule before `ApplyPadMode("startup")` writes the
  `bOffsetPlayerGamepadIds` CDO byte, so the first launch after the upgrade already runs in pad mode. `-utsplit_p1=kbm|pad`
  still overrides; the row stays so a keyboard-only player can switch back (next launch).
- **0.0.0.10: host pages without a pad P1:** in keyboard+mouse mode P1 has no pad menu, so `Players_HostSlot()` = the
  lowest joined pad player (else 1); its pause page shows "Splitscreen settings (host)" and "Match options (host)"
  (the match page's entry check is asked for P1 on its behalf; matchopts.cpp itself is unchanged).
- **0.0.0.10: pad cursor in UT's own menus (`cursor.cpp`, reference §3.4/§6).** UT's Slate menus (main menu, lobby, Esc
  menu, end-of-match map vote = an `OpenDialogs` dialog) have no pad navigation, so while P1 is on a pad, the exported
  `UUTLocalPlayer::AreMenusOpen()` (P1's LP; called, not hooked: UT4UU hooks it; polled at 10 Hz because it walks the
  UMG widgets) is true, the Windows cursor is showing, our P1 overlay is closed and **the game window is the foreground
  window** (`GetForegroundWindow`, window found by `GetWindowThreadProcessId` + class `UnrealWindow`), P1's pad (read
  with `XInputGetState`; UE's ControllerId = XInput index) drives the cursor: right stick (radial deadzone 0.15 ->
  full at 0.95, power 1.6, ~1 window height per second x "Cursor speed" 50..200 %), A / RT = left button (held = held),
  LT = right button, B = Escape. Output: `SendInput` with **absolute** moves clamped to the client area (relative
  moves would get Windows pointer acceleration); `-utsplit_cursor=post` posts WM_MOUSEMOVE / WM_xBUTTONxx to the
  window instead, `-utsplit_cursor=0` turns it off. Buttons held when it turns on do not click; a held button is
  released when it turns off (0.0.0.11: always, in front or not, so a synthetic button-down never stays latched
  system-wide). A press is emitted only while the Windows cursor is inside the game window's client area and the point
  belongs to the game window (else the click is skipped and logged; its release is skipped too). No move or press is
  emitted while another window is in front.
- **0.0.0.17: dynamic Player 1 pad ("first pad to press a button is Player 1", reference §1.3/§1.4).** Austin's pad was
  XInput slot 2 (slot 0 = an idle pad, most likely Steam Input's virtual controller), so "pad 0 = P1" gave P1 to nobody.
  Pad mode only (`bOffsetPlayerGamepadIds` off, unchanged). players.cpp keeps a slot map raw XInput slot -> ControllerId
  (`gCidOfSlot`, identity at launch). Until a pad presses **Start or A** (main menu, poll; or in a match, hooks) no pad is
  P1: the slot that holds id 0 is treated as a pad without a player (owner none, swallowed in a match, no join). The first
  Start/A press on a slot without a player takes id 0 (P1); the slot that had 0 gets the presser's old id (ids of joined
  players never move). The InputKey/InputAxis hooks hand the engine the mapped id (`Players_EngineControllerId`; pad keys
  only, keyboard/mouse untouched), so the engine routes P1's pad to the first local player (id 0); `Input_ReleaseToGame`
  maps too. Our tables (`FPadState`, release tracking, join state, `Profiles_PadLast`) stay indexed by the raw slot;
  `Players_EffectiveControllerId(raw)` / `Players_OwnerSlot(raw)` / `Players_SlotPad(slot)` (inverse map; -1 for P1 with no
  pad) translate, so aim (`Players_SlotPad` -> that slot's axes), Controls_P1Tick, the cursor (P1's slot) and joins use
  the same ids. "P1 is on a pad" checks use `Players_P1PadMode()` (was `Players_EffectiveControllerId(0) == 0`). Log
  `P1 pad = XInput slot N (first to press Start)` + a 3 s note "Player 1: controller N+1"; the main-menu page footer says
  "Player 1: controller N+1" or "Player 1: press Start on your pad". While unassigned, the hint at the main menu (and for a
  touched pad in a match) is "Press Start to play as Player 1". Re-assignment: when the XInput poll sees P1's slot
  disconnect (logged, note "Player 1's pad is gone: press Start on a pad"), or by the Splitscreen settings row **Player 1
  pad** (First to press Start | Controller 1..4 = XInput slot 0..3, `p1_pad` in settings.txt; a fixed slot is assigned at
  launch and kept through disconnects; `-utsplit_p1pad=<0..3|first>` for one run). Keyboard + mouse drive P1 as before;
  other pads join by hold A (P2..P4 in press order). Host = P1 when it has a pad, else the lowest joined pad player.
  Kbm mode is unchanged (pad n -> n+1, the engine adds the offset). Force feedback still follows the engine id (P1's
  rumble goes to the slot that was mapped to 0 originally): not addressed.
- UE4's XInput device gives ControllerId 0..3 = XInput slot; no GUID, no
  device path. Pad identity = slot. "Replugged pad returns to its player"
  holds as long as Windows keeps the slot (it usually does); duplicate
  listings do not exist with XInput, so the reference's duplicate detection
  is dropped. A pad that nobody holds but reports input (phantom) is still
  filtered by the "real input in the last 10 s" rule.
- `bOffsetPlayerGamepadIds` (GameMapsSettings, config) decides the
  mapping: **on** (default, `-utsplit_p1=kbm`): keyboard/mouse = Controller
  0 = P1, pad n → ControllerId n+1; **off** (`-utsplit_p1=pad`): pad 0 and
  keyboard/mouse both = Controller 0 = P1. UT's menus and console stay with
  P1 either way. (Before 0.0.0.17 "first pad to press a button becomes P1"
  was not expressed; it is now the slot map above, pad mode only.)
- Verified: `UGameViewportClient::InputKey(FViewport*, int ControllerId,
  FKey, EInputEvent, float, bool bGamepad)` and `InputAxis(FViewport*, int
  ControllerId, FKey, float Delta, float DeltaTime, int NumSamples, bool
  bGamepad)` are exported and virtual. The engine routes to the player
  whose `ControllerId` matches, else drops the event — so a pad with no
  player is **only** visible in our hook. `FKey` = `FName` (8 bytes) +
  `TSharedPtr<FKeyDetails>` (16 bytes); compare by `FKey::GetFName()`
  (exported) against the exported `EKeys::Gamepad_*` constants
  (`?Gamepad_FaceButton_Bottom@EKeys@@2UFKey@@B` etc., 32 of them in
  InputCore).

### 2.2 Joining (hold A, 700 ms default)
- Preconditions: a non-menu world (`UUTLocalPlayer::IsMenuGame()` false),
  match not travelling, fewer than `Host.MaxPlayers` slots used, the
  controller has no player (`UGameInstance::FindLocalPlayerFromControllerId`
  returns null).
- Gesture: `Gamepad_FaceButton_Bottom` pressed → start timer; released or
  another key → reset (the `joinDone` latch as in the reference); after
  `Host.JoinHoldMs` → open the **profile picker** in a reserved slot (§4.4)
  without creating the player yet.
- Picker accept → `CreateLocalPlayer(ControllerId, Err, true)` (standalone/
  listen: spawns the PC at once; as a LAN client it sends a split-join —
  M3). Then apply the profile (§3.4) and set the name (§3.5). Cancel (B /
  Start / unplug) → drop the reservation, nothing else changes.
- Cell/layout: UE4 re-lays the viewport the frame the player is added; the
  picker for a reserved slot is drawn inside P1's canvas at the position the
  new cell will occupy (compute from the layout table in §8). This keeps
  the reference's "nothing restarts until the player connects" rule.
- Join hint (reference §1.2): same three modes; text "Player N: hold A to
  join"; drawn in P1's overlay in the empty cell (3 players) or bottom-right.
  First-launch hint at the main menu requires drawing while `IsMenuGame()`
  — UT's menu world has an `AUTHUD`? **UNVERIFIED**; if not, skip the
  first-launch hint (log a line instead).

### 2.3 Leaving
- **0.0.0.12 chord:** Back+Start (Start pressed while Back is held) opens that player's menu at once (an open menu stays
  open, no toggle) — P1 too (P1 cannot leave, so for P1 it is only the menu). P2..P4 keep holding it 2 s to leave; the
  menu shows the note "Keep holding Back+Start to leave (2 s)" (cleared on an early release). Logged as `chord: pad N (PN)
  Back+Start -> PN's menu ...`. **A release follows its press** (input.cpp): UT binds ShowMenu on IE_Released, so a
  swallowed Start press has its release swallowed too (0.0.0.11 passed it and UT's pause menu opened); a press that
  reached UT gets its release. Back alone = UT's ShowScores (passed); when Start joins it, UTSplit hands UT a Back
  release at once (`Input_ReleaseToGame`, the original InputKey) and swallows the real one. Keyboard Esc is never ours.
- Hold Back+Start (`Gamepad_Special_Left` + `Gamepad_Special_Right`) 2000 ms
  or pause row "Leave game" → confirm page → `RemoveLocalPlayer(LP)`
  (exported). The engine destroys the PC (the game mode sees a Logout) and
  re-lays the viewport. P1 cannot leave this way (reference: "End game" row
  only, which runs `open UT-Entry` via the Exec path, i.e. back to UT's
  menu). Slot numbers stay sparse.
- **Pad loss, players 2-4 (0.0.0.21, players.cpp; reference §1.4 auto-heal, AQtion `cl_splitPadGrace`).** Built on our
  own XInput poll (`Input_XTick`, §4.6), not `UEngine::SwapControllerId` (the 0.0.0.12 design; not needed: the slot map
  already decides which engine ControllerId a raw pad drives). Detection: a raw XInput slot that **was present while it
  belonged to P2..P4** and then reads empty starts a timer (`P%d pad (XInput slot %d) reads empty ...`); still empty after
  **2 s** (this box's 8BitDo receivers read idle slots as empty for moments) = lost (`P%d pad LOST: XInput slot %d empty
  for N ms ...`): `FSlotInfo::PadLost` (not `Missing`, which means "no local player" for travel re-add, `Players_SlotLP`
  and `HostSlot`; a lost-pad player keeps its local player, view and pawn), its overlay menu closes, and its view shows the
  persistent note **"Controller disconnected: press any button on a free pad"** (`UTSplit_NoteText` returns it whenever no
  timed note is up; with Remove after 30 s it counts down "(N s)"). Nothing else is swallowed. Players that never had a
  present XInput slot (synthetic `utsplit.hold` / `inject` players, `-utsplit=N`) are never "lost".
  **Recovery:** the first press (any button) on a pad with no player and no picker, lowest lost player first, is a
  reclaim, not a join: `ReclaimPad` swaps the slot map (`gCidOfSlot`, the `AssignP1` mechanism generalised to any id) so
  the new raw slot maps to the player's ControllerId and the old raw slot gets the new one's id; the press is swallowed
  (and its release); log `P%d pad: slot %d -> slot %d (reconnect)`, note "Player N: controller M". The player's own slot
  coming back (connect, or a press on it) clears it the same way (`slot L -> slot L`). While someone is lost, P1's view
  hint for a used free pad reads "Player N: press any button" (join hint mode != Off). **Lost pad** (Splitscreen settings,
  §7): Wait for a pad (default) / Remove after 30 s (`LeaveSlot`, "pad lost 30 s"; the 30 s restart when the host picks
  Remove). P1 keeps the 0.0.0.17 behaviour (pad mode: its pad gone -> the next Start / A claims P1; no debounce).
  **Slot map in kbm mode (0.0.0.21):** `gCidOfSlot` now serves both modes. kbm: raw pad n starts at player id n+1;
  `Players_EngineControllerId` = id - 1 there (the engine adds `bOffsetPlayerGamepadIds`' +1 itself with > 1 local
  player), so the identity map gives exactly the pre-0.0.0.21 ids; the map is reset at the main menu. Test driver:
  `utsplit.xdisconnect <slot> [ms]` (the slot reads empty, real and synthetic, for ms; 0 = back now; default 60000).

### 2.4 LAN / net modes (M3.3, branch m3-lan, verified 2026-10-31; details `work/rea-m3-lan.md`)
- Net mode = `UWorld::GetNetMode` (export) `& 0xFF`: 0 standalone, 1 dedicated, 2 listen server, 3 client. `net.cpp`
  keeps it per tick (`Net_Mode()`); aim assist and anything "host only" read the same value.
- **Listen host**: `CreateLocalPlayer(id, err, false)` + `ULocalPlayer::SpawnPlayActor("?VersionCheck=1")` (UT's
  `AUTGameSession::ApproveLogin` refuses a non-standalone login without VersionCheck; the engine path passes ""). Verified
  run1 (PC + pawn). Match options stay enabled; the apply travel is `UWorld::ServerTravel(url?listen, absolute)` so clients
  follow (verified run3/run4). UT's `?BotFill=N` sets `GameSession->MaxPlayers = N`: UTSplit keeps it >= 10 on a listen
  host (a full host refuses split-joins and that drops the whole client; seen run3).
- **Client**: `CreateLocalPlayer(.., true)` -> `SendSplitJoin` (URL `[DefaultPlayer]` VersionCheck=1 + `?Name=`). The LP
  has no PC until the server's child PC replicates. UTSplit sends P1's net id for split-joins (UT's casting guide does
  the same; `AUTGameMode::PreLogin` then takes the "already in game" path, which also avoids "NOTLOGGEDIN" on hosts
  without `-Lan`), pushes the profile name with `ServerChangeName` once the PC exists, does not send a StatsID for
  P2..P4, and uses the server RPC thunks for Suicide / Switch team / ready / restart. Verified run3/run4: P2 and P3 join
  over the LAN address, own views and pawns, suicide RPC, names, survive the host's travel (engine re-sends split-joins).
- **Client leave**: the engine never tells the server (4.15 has no split-leave). UTSplit sends `ServerMutate("utsplit.leave")`
  on the child PC, drops the client's child connection, then `RemoveLocalPlayer`. A UTSplit host does the engine's child
  teardown (`OnNetCleanup` + remove from `Parent->Children`); a stock host keeps an idle player until the next map, and
  the client allows at most 5 split joins per connection (the 6-per-connection cap would kick P1). Rejoin binds the new
  PC to the player without a PC (`UChildConnection::HandleClientPlayer` hook rewrites NetPlayerIndex when it does not
  fit). Verified run4: P2 leaves (server "removed ... children now 1", P3 kept), P2 rejoins (NetPlayerIndex 2), 5 min stable.
- Not verified: a host without UTSplit (PC B stock), a real second PC, a logged-in P1, a windowed listen host with
  remote clients (the headless test instance cannot be a UT match host with HUD/weapon screens: `-nullrhi` asserts in
  `Canvas.cpp:260` from `UCanvasRenderTarget2D` (scoreboard minimap, Link/Shock weapon screens); `-server` is not
  supported by the shipping exe). Test topology used: headless `-nullrhi` listen host with P1 as spectator, HUD hidden,
  rocket arena; windowed client.

---------------------------------------------------------------------------
## 3. Profiles

### 3.1 Two layers
1. **Our profile file** (the reference model): per person, text,
   `%USERPROFILE%\Documents\UnrealTournament\Saved\UT4-splitscreen\profiles\<key>.txt`
   (`keyword "value"` lines, tolerant reader, same name rules, max 64,
   Guest = in-memory copy of `profiles\_guest.txt`, pad memory
   `_padlast.txt` keyed by XInput slot — weaker than a GUID, see §2.1).
   Fields: `name`, the 16 feel settings (§9), `fov`, `invert`,
   `aimassist`, bindings (§5.3), and the UT identity fields below.
2. **UT's `UUTProfileSettings`** (the object UT code reads): each local
   player must own one, or `GetProfileSettings()` returns null and the
   three unchecked callers crash (`SUTPlayerInfoDialog.cpp:958`,
   `UTLocalPlayer.cpp:5602` matchmaking, `:5857` chat widget — the last
   two are guarded in the `release` source we have; **UNVERIFIED** for
   the shipped CL, treat as live risk). We write our profile's values into
   it and let UT apply them.
   **T4 finding (0.0.0.5 run):** the "returns null" premise was wrong:
   UT already gives every `CreateLocalPlayer` player its *own*
   `UUTProfileSettings`, loaded from the same `user_profile_2.local`
   (0.0.0.4 logs: P2's pointer is non-null and differs from P1's). So the
   real risk was P2 *saving* over P1's file, not a null crash. T4 still
   replaces it with a duplicate of P1's live object (below) and blocks
   P2..P4 saves.

### 3.2 How UT fills it for P1 (verified in UTLocalPlayer.cpp)
- `PlayerAdded` → `InitializeOnlineSubsystem()`; with `-playoffline`
  sets `LoginPhase=Offline, bPlayingOffline=true`; otherwise `AutoLogin`.
- `LoadProfileSettings()` only does cloud work when `IsLoggedIn()`.
- `LoadLocalProfileSettings()` (exported, protected-virtual): if
  `CurrentProfileSettings == NULL` it `NewObject<UUTProfileSettings>`s one,
  loads `Saved/user_profile_2.local` if present (else `ResetProfile(All)`),
  then `ApplyAllSettings(this)`. `SaveLocalProfileSettings()` writes the
  same file. **One file for all players** (`GetProfileFilename()` returns
  the constant `"user_profile_2"`), so P2 must never call
  `SaveLocalProfileSettings` or it overwrites P1's.
- Who calls `LoadLocalProfileSettings` for P1 in the offline flow —
  UNVERIFIED (grep showed the login-complete path; the S1 log of P1 should
  show whether a `.local` exists in Austin's Saved dir).

### 3.3 Design for P2..P4
Right after `CreateLocalPlayer` returns (same tick, before UT's next
`Tick`), the plugin:
1. Builds a fresh `UUTProfileSettings` via exported
   `StaticConstructObject_Internal(UUTProfileSettings::StaticClass(),
   GetTransientPackage(), NAME_None, RF_Transient, ...)` (both exported), or
   `StaticDuplicateObject(P1->CurrentProfileSettings, GetTransientPackage())`
   to inherit P1's HUD/weapon settings — duplicate is preferred so keybinds
   (`GameActions`) and weapon priorities come along.
2. Stores it in `CurrentProfileSettings` (offset from `__PPO__`), and sets
   `PlayerName` from our profile.
3. Calls `ApplyAllSettings(LP)` (exported). UNVERIFIED side effects on a
   second player: `ApplyInputSettings` rewrites `PlayerInput` bindings for
   that PC (good: binds are per player), HUD/crosshair settings are per PC.
   Anything that touches `GEngine->GameUserSettings` (video) is global —
   acceptable.
4. Never calls `SaveProfileSettings`/`SaveLocalProfileSettings` on P2..P4;
   marks `bNeedProfileWriteOnLevelChange=false`. Our own values persist in
   our text file.
Fallback if (1) is unstable: hook the virtual `GetProfileSettings` to
return P1's object for players whose own is null (shared settings, no
crash).

**As built (T4, verified run1):** `StaticDuplicateObject` (CoreUObject
export, outer `GetTransientPackage()`), stored at
`__PPO__CurrentProfileSettings` (= 0x5e0, REA was right); our name/FOV
written first, then `ApplyAllSettings(LP)`. Member offsets come from UE
reflection (`UStruct::FindPropertyByName` + `UProperty::GetOffset_ForInternal`,
`UBoolProperty::SetPropertyValue_InContainer`), not Ghidra: PlayerName
0x40, PlayerFOV 0x108, ConfigDefaultFOV 0x9a0, PlayerCameraManager 0x420,
PlayerInput 0x490, PlayerState 0x3a8, camera DefaultFOV 0x3a0. Saves:
`UUTLocalPlayer::SaveProfileSettings` and `SaveLocalProfileSettings` are
hooked and return early for ControllerId != 0. `PlayerAdded` was not
needed. FOV is applied by writing `ConfigDefaultFOV` + camera
`DefaultFOV` (UT's `FOV` exec would `SaveConfig` the GlobalConfig value
to Game.ini); invert and look sensitivity via the per-PlayerInput
`Get/SetAxisProperties` on Gamepad_RightX/RightY (UT's
`SetGamepadSensitivityRight` also writes Input.ini and saves the profile,
so it is not used). UT's name path: `AUTBasePlayerController::SetName` is
an empty stub, so names go through GetNickname + the SetPlayerName hook.

### 3.4 Field mapping (our profile → UT)

| Ours (reference §2.2) | UT field / call | Scope |
|---|---|---|
| name | `UUTProfileSettings::PlayerName`; `APlayerController::SetName` / `ServerChangeName` (exported) | per player |
| fov (80..130, def 90? UT default 100) | `PlayerFOV`; UT's `FOV` exec on the PC | per player; default follows UT (100) |
| invert look | `bInvertMouse` applies to mouse only — gamepad invert = `AxisProperties.bInvert` on `Gamepad_RightY` via `UPlayerInput::SetAxisProperties` (UT does this in `SetGamepadSensitivityRight`) | per PC |
| look speed H/V, curve, boost, deadzones, smoothing, zoom sens | **ours**, in the InputAxis hook (§9); UT only has one `Sensitivity`/`DeadZone 0.25`/`Exponent` per axis | per player |
| auto weapon switch | `bAutoWeaponSwitch` (P1: save-guarded, §3.6) | per player |
| weapon hand (0.0.0.21) `weapon_hand "right\|left\|center\|hidden"` | `UUTProfileSettings::WeaponHand` (EWeaponHand uint8); then exported `AUTPlayerController::SetWeaponHand(EWeaponHand)` (only re-places the held weapon; `GetWeaponHand` reads the profile) | per player (profile object) |
| HUD size `hud_scale "50..150"` | `HUDWidgetScaleOverride` (float; UT's menu 25..150 %) | per player: `AUTHUD::VerifyProfileSettings` re-reads the owner LP's profile every DrawHUD |
| HUD opacity `hud_opacity "10..100"` | `HUDWidgetOpacity` (float 0..1) | as above |
| crosshair `crosshair "<tag>"`, `crosshair_scale "0.5..2.0"`, `crosshair_color "<name>"` | `bCustomWeaponCrosshairs` = `bSingleCustomWeaponCrosshair` = 1 and `SingleCustomWeaponCrosshair.{CrosshairTag, CrosshairScaleOverride, CrosshairColorOverride}` (FWeaponCustomizationInfo offsets via its exported `StaticStruct()`); UT's `GetWeaponCustomization` then gives every weapon that crosshair. Tags: the stock `BP_Crosshair_*` CrosshairTag values (CrossDot, CrossDefault, CrossCross1-6, CrossCircle1-5, CrossBracket1-5, CrossTriad1-3, CrossPointer) | per player |
| character `character "<class path>"` | exported `AUTPlayerState::ServerSetCharacter(const FString&)` on the player's PlayerState, each new PlayerState; the 24 stock `AUTCharacterContent` class paths (`work/rea-m9-hud.md`). P2..P4: never `UUTLocalPlayer::SetCharacterPath` (it writes the shared DefaultURL option) | per player (PlayerState) |
| hat / eyewear / taunts | `HatPath`, `EyewearPath`, `TauntPath`; `ServerReceiveHatClass` etc. — not built | — |
| bindings | `GameActions` (`FKeyConfigurationInfo`, `FindGameAction` exported) — M2 §5.3 | per PC |
| handicap, model (Q3) | no UT equivalent | dropped |

**0.0.0.21 rows and keys.** Profile page (after Auto weapon switch; hidden for P1 on UT's own) and Guest defaults page:
Weapon hand, HUD size, HUD opacity, Crosshair, Crosshair size, Crosshair colour (both greyed until a crosshair is picked),
Character. Every list starts with "UT's" = the key is absent from the file and the player keeps the value UT's profile
object has (P2..P4: the duplicate of P1's, with P1's UT-own values under any P1 override). Profiles from 0.0.0.20 (no keys)
load as UT's. Apply = `ApplyFields` -> `ApplyHud`: per slot the object, UT's value under each of ours ("base") and ours; a
field back on "UT's" gets its base back; a value that is neither (UT's Esc menu) becomes the new base. P1: the
`SaveProfileSettings` / `SaveLocalProfileSettings` guards put the bases in around every save (`HudSwap`), back to UT's own
restores them, and the 1 s check re-applies. Character: `CharTick` each watch tick pushes ours onto every new
PlayerState (travel, join), or UT's own path (P1's profile `CharacterPath`) when the row goes back to "UT's". Log lines:
`profiles: P<n> HUD (<why>): hand ..., HUD size ..., opacity ..., crosshair <tag> size <n%> colour <c>; <k> field(s) written`
and `profiles: P<n> character (ours|UT's own): ServerSetCharacter("<path>") on PlayerState ...`.

**Rename (0.0.0.21):** Profile page "Rename..." (named only) -> keyboard "Rename profile" prefilled; `Profiles_Rename`
cleans the name like a new profile, keeps the key if only the case changed, a clash with another profile becomes
"Name 2" / "Name 3" (names cannot contain brackets), refuses a profile another slot plays as; writes `<newkey>.txt` then
deletes the old file, rewrites matching `pad` lines and the `p1` line of `_padlast.txt`, and re-applies the name in game
(`ApplyFields(..., Name = true, "rename")`). Picker order updates at the next launch.

### 3.5 Names
`CreateLocalPlayer` has no name parameter in 4.15; the login URL comes from
`ULocalPlayer::GetGameLoginOptions()` (UT returns the nickname? UNVERIFIED)
so simplest is: after creation call `SetName(FString)` (exported, virtual)
on the PC, which in standalone updates the PlayerState and the HUD
scoreboard at once. S2 is testing this; fall back to `ServerChangeName`.
Guest = "Player N". With no login every local player has an "invalid" net
id — fine offline; LAN identity is an M3 problem (UT4UU's fix covers P1).

### 3.6 Player 1's profile (0.0.0.19)
Austin: P1 defaults to a Guest profile like the others, or picks a named one. P1's Profile row (pause menu, and "Player 1
profile" on the main-menu Splitscreen page) opens the same Profile page; P1's picker lists Guest, the saved profiles,
**"UT's own (<UT login name>)"** (the pre-0.0.0.19 behaviour: UT's name, UT profile and binds, aim rows from `_p1.txt`)
and New profile.
- **Choice:** the `p1 "<key>|guest|ut"` line of `profiles\_padlast.txt` (written on every switch; missing = guest; a
  deleted key = guest). Kept in profiles.cpp next to the pad memory, not in settings.txt.
- **Guest for P1** = name "Player 1"; unlike other Guests its settings persist in `profiles\_p1guest.txt`. The first
  launch without that file copies `_p1.txt` into it once (log `profiles: MIGRATED _p1.txt -> _p1guest.txt ...`), so the
  aim settings made with 0.0.0.18 and earlier carry over. `_p1.txt` stays the store of the "UT's own" aim rows.
- **UT side, live state only.** P1's `CurrentProfileSettings` is UT's real profile (saved to `user_profile_2.local`),
  so for P1 we never write PlayerFOV, PlayerName or (persistently) GameActions: FOV = `ConfigDefaultFOV` + camera
  `DefaultFOV`; name = GetNickname hook for ControllerId 0 + the SetPlayerName/ValidatePlayerName fix (`gNames[0]`,
  standalone / listen host only; on a LAN client P1 keeps UT's own name, the server owns it); pad table = written into
  GameActions only for the one `ApplyInputSettings(LP)` call that rebuilds P1's PlayerInput, then the original 24-byte
  FKeys are put back (found again by action tag); crouch toggle + deadzones on the PlayerInput. Auto weapon switch has
  no PC-side field, so it is set on the profile object and the `SaveProfileSettings` / `SaveLocalProfileSettings`
  guards put UT's own value back around every P1 save (the bool's byte/mask is probed header-free by calling the
  exported `UBoolProperty::SetPropertyValue_InContainer` on a zeroed scratch buffer). Once a second
  (`Profiles_Watch(1)` from `Controls_P1Tick`) FOV, auto switch and the live mapping signature are checked, since UT
  re-applies its own settings now and then (ApplyAllSettings, its Esc settings menu). Known leak: UT's `FOV` exec /
  settings menu `SaveConfig`s the PC, which would store our `ConfigDefaultFOV` in Game.ini; UT re-derives it from the
  profile's PlayerFOV at login, so the effect is cosmetic.
- Switching P1 back to "UT's own" restores UT's FOV (profile PlayerFOV), auto switch, name and binds
  (`ApplyInputSettings` with UT's untouched GameActions) and the deadzones UT had before.

---------------------------------------------------------------------------
## 4. Overlay UI (menu engine)

### 4.1 Drawing primitives (all exported from UE4-Engine)
- Fonts: `UEngine::GetTinyFont/GetSmallFont/GetMediumFont/GetLargeFont()`
  (static). UT's own HUD fonts via `AUTHUD::GetFontFromSizeIndex(int)`
  (virtual, exported; -1 chat, 0 tiny, 1 small, 2 medium, 3 large) — use
  these so the overlay matches UT's look.
- Text: `UCanvas::DrawText(const UFont*, const FString&, float X, float Y,
  float XScale, float YScale, const FFontRenderInfo&)` (returns height);
  size: `UCanvas::TextSize(const UFont*, const FString&, float& W, float& H,
  float XScale, float YScale)` and `StrLen(...)`; `UFont::GetMaxCharHeight`.
  `FFontRenderInfo` is a small POD (bClipText, bEnableShadow, …) —
  UNVERIFIED layout; construct zeroed with `bEnableShadow=1`, check in
  Ghidra once.
- Rects/plates: `UCanvas::DrawTile(UTexture*, X, Y, W, H, U, V, UL, VL,
  EBlendMode)` with the engine's white texture — getting a `UTexture*`
  header-free: `UCanvas::DrawTile` with `nullptr` texture draws nothing in
  4.15 (UNVERIFIED); alternative `AHUD::DrawRect(FLinearColor, X, Y, W, H)`
  (exported, uses `GWhiteTexture`) — **use `AHUD::DrawRect` and
  `AHUD::DrawText(FString, FLinearColor, X, Y, UFont*, Scale, bool)`** from
  the HUD hook; they need the HUD `this`, which we have. Colour via
  `UCanvas::SetDrawColor(uint8 r,g,b,a)`.
- Lines/boxes: `FCanvasLineItem`/`FCanvasBoxItem` + `UCanvas::DrawItem`
  (exported ctors) for the keyboard grid.
- Clipping: `UCanvas::SetClip(X, Y)`; `ClipX/ClipY` = the player's viewport
  size (UT's HUD scales everything by `ClipX/1920`, same here).

### 4.2 Menu model
Pages of rows; row kinds: Action, Choice (cycles left/right), Slider,
Submenu, Text, Separator; each row: label, help line, enabled flag with
reason text. Page stack per player. Footer "A select  B back  <> change".
Transient note replaces the footer for 3 s. Repeat: 400 ms then 100 ms.
Text scale = cell height / 1080 × `Host.MenuSize`. Panel: 60 % black plate,
accent colour UT yellow (`FLinearColor(1,0.8,0)`), title bar.

### 4.3 Navigation (reference §3.4), in the InputKey/InputAxis hooks
Left stick/D-pad up-down rows; left-right change; A accept; B back (top
level closes); Start closes; RT = click? (no cursor in M1: dropped, the
reference's right-stick cursor targets mod menus which do not exist here).
Keyboard for P1 in kbm mode: arrows/Enter/Esc go to the same engine.
While a player's menu is open, **all** its keys/axes are swallowed (return
true before the original) except the Guide button; its pawn therefore
stops receiving input (matches the reference: no simulation pause).

### 4.4 Profile picker and on-screen keyboard
Same pages as reference §2.5 (Guest / saved profiles with "(you)" and
"(player N)" greyed / New profile… / later Switch, Rename, Save as,
Delete). Keyboard 5×10 grid, A type, X delete, Y space, L3 shift, Start
done, B cancel, max 20 chars, drawn with `DrawRect` cells and `DrawText`.

### 4.5 Placement
Everything draws in the owning player's canvas (per-viewport canvas is
set by the engine before `PostRender`), so cell maths are only needed for
the reserved-slot picker and the join hint (both drawn by P1's HUD).

### 4.6 Second draw path: the main menu (0.0.0.12)
UT-Entry runs `AUTMenuGameMode` with the engine AHUD, so the AUTHUD hook never draws there. `UGameViewportClient::Draw`
calls the virtual `PostRender(DebugCanvasObject)` once per frame after the HUD loop (GameViewportClient.cpp:1293), with
the whole-window canvas; UT overrides it (`UUTGameViewportClient::PostRender`, exported). UTSplit hooks that override,
runs the original, and in the menu world (and only if AUTHUD did not draw slot 1 that frame) draws player 1's overlay
(`DrawSlot(…, 1)`: menu, notes, join hint) with the same AHUD primitives through a zeroed stand-in "HUD" block whose
Canvas slot (+0x3d0) is set to that canvas for the call (§1.5: those four functions read nothing else) and UT's
SmallFont from the AUTHUD class default object. Our drawing goes into the game viewport, so UT's Slate menus are drawn
on top of it where they overlap. `-utsplit_menu=1` opens the page ~2 s after the menu is up (test driver);
`utsplit.menu` opens it from the console.

**0.0.0.17 input path at the main menu.** Austin's third test (2026-12-02) showed that at UT's main menu no pad event
reaches `UGameViewportClient::InputKey/InputAxis`: UT's focused Slate widgets consume them first, so Start never opened
the page. Two pieces:
1. **XInput poll** (`Input_XTick`, input.cpp, from Players_Tick every frame): `XInputGetState` on slots 0..3 (an empty slot
   is probed once a second). In the menu world the press/release edges of the 14 buttons + LT/RT (threshold 30) and the
   left stick (deadzone 0.24, sent on a change > 0.04) go into the same `HandleKey` / `HandleAxis` as the hooks (raw slot
   = pad id), so Start / Back+Start open the page, d-pad and stick navigate it (the overlay's own 400 ms / 100 ms repeat),
   A / B act, and the first Start/A press claims P1 (§2.1). Feeding starts with the buttons held at that moment (no
   edges) and, on leaving the menu world, releases what it pressed. Real pads count only while the game window (or a
   window it owns) is the foreground window (agent runs while someone plays another game stay clean); synthetic state
   from `utsplit.xkey <slot> <button> <0|1|2=tap|ms>` / `utsplit.xaxis <slot> <LX|LY|RX|RY> <v> [ms]` / `utsplit.xclear`
   always counts. In a match the poll does not feed the handler (UE's XInput reader -> hooks does); synthetic XInput is
   then sent through the engine path (`Input_SyntheticKey(...,ViaEngine)` / `Input_InjectPadAxis`, `utsplit.injectaxis`).
   The poll also reports (dis)connection (P1 re-assignment) and is the pad cursor's source (`Input_XPad`, P1's slot).
   In the menu world a real (non-injected) pad event that still reaches the viewport hooks is not handled again (except
   the release of a key pressed in a match) and is swallowed while our page is open.
2. **Slate gate** (input.cpp): hooks on the exported `FSlateApplication::OnControllerButtonPressed / Released /
   OnControllerAnalog` (UE's XInput reader calls them for every pad event before any widget; §1.5 for `this`). In the
   menu world, for ids 0..3: a button press is kept from UT while our page is open, and the Start press that opens it is
   kept from UT too (so UT's focused button does not also act on A/B/d-pad); a release is kept iff its press was;
   analog events are kept while the page is open. Everything else goes to UT unchanged. Logged ("slate: pad N … -> UT /
   kept from UT"), so Austin's log shows whether the hook sees his pad. `utsplit.slatekey <id> <button> <0|1>` calls the
   real entry (through the hook) for tests.

---------------------------------------------------------------------------
## 5. Pause menu (reference §3, pruned)

Open: Start (`Gamepad_Special_Right`) on that player's pad; P1 keyboard Esc
keeps UT's own menu. Page "Player N" rows, in order:

1. (team games, player on a team) **Switch team** — `AUTPlayerController::
   ServerSwitchTeam()` (server RPC; in standalone the local call runs the
   `_Implementation` directly: call the exported
   `?ServerSwitchTeam_Implementation@AUTPlayerController@@...`? UNVERIFIED
   that the `_Implementation` is exported; the base `ServerSwitchTeam`
   thunk is the safe call); it picks the next team index. Reference's
   "Join red/blue/auto" collapses to this plus "Spectate" (not in M1).
2. **Resume**
3. ~~**Game menu**~~ (dropped in 0.0.0.17: it was a greyed "Player 1 uses Esc" row; UT's own menu is keyboard Esc).
4. **Player Settings >** (M2 "Controls"; renamed in 0.0.0.19; M1 shows FOV and Invert only)
5. **Profile: <name> >** (switch / rename / save as / delete; M1: switch; 0.0.0.19: P1 too, §3.6)
6. (P1) **Splitscreen settings >** (§7)
7. (P1, standalone) **Match options >** (§6); greyed "host only" on a LAN
   client (M3). 0.0.0.17: absent (not greyed) on non-host players' pages, like Quick match and Splitscreen settings.
8. **Suicide** — `AUTPlayerController::Suicide()` exec (exported?
   UNVERIFIED — else Exec string `Suicide` through the PC's `ConsoleCommand`
   (exported `APlayerController::ConsoleCommand(FString, bool)`), which
   runs per player).
9. P1: **End game >** (confirm → `open UT-Entry`); others: **Leave game >**
   (confirm → `RemoveLocalPlayer`).

### 5.2 Main-menu "Splitscreen" page (0.0.0.12, reference §3.4 "Start at the main menu", §4, §5)
Start (or Back+Start) on any pad at UT's main menu (read by the XInput poll since 0.0.0.17, §4.6; the first pad to press
Start or A becomes player 1's, §2.1) opens player 1's page in a centred panel (Menu size applies); Start / B / "Close" close it; while it is open the
pad is swallowed (press and release) and the pad cursor is off (cursor.cpp: our P1 overlay open). Rows:
Quick match (random map) (`MatchOpts_Quick`, small maps), Start match (value = the pending "<map>, <game type>"; one travel
with the pending options: the Match options page's pending set, else `matchopts.txt`, else defaults; a map that does not
fit the game type falls back to its first map), Match options > (the §6 page in "next match" mode: first line and an
extra footer "Not in a game: they apply to the next one.", Restart becomes "Start match", nothing applies now, leaving it
saves matchopts.txt; the extras go into force with the travel), Splitscreen settings >, Player 1 settings > (0.0.0.19: P1 on Guest / named, or a pad P1 on "UT's own"),
Player 1 profile: <name> > (0.0.0.19, §3.6),
Profiles > (list + New profile… (keyboard; from the Guest defaults) + Delete a profile…), Close. The page closes itself
when the world leaves the main menu. Join at the main menu stays impossible (§2.2): a pad touched there gets the hint
"Player N: joins in the match (hold A when the game starts)" (join hint mode != Off).

**F1 (0.0.0.21, AQtion's key):** at UT's main menu F1 opens player 1's Splitscreen page and F1 closes it (with or without
a pad; P1 pad mode or keyboard + mouse); while the page is open the arrows, Enter (= A) and Escape / BackSpace (= B) drive
it and are kept from UT's menu (press and release); other keys stay UT's. Seen first in `FSlateApplication::OnKeyDown` /
`OnKeyUp` (exported `?OnKeyDown@FSlateApplication@@UEAA_NHI_N@Z`, VK codes, same message-handler `this` as the pad events;
UT's Slate menu has keyboard focus at the main menu and could take a key before the viewport), and also in the viewport
`InputKey` hook's keyboard branch (`utsplit.kinject F1 1`, or no Slate hook). UT's own F1: the shipped config binds F1 only
in `DebugExecBindings` (Engine `viewmode wireframe`, UT `Shift+F1 ShowMouseCursor`; pak string scan 2026-12-14), which
shipping builds never execute, and only in a match world anyway; nothing is lost at the main menu. In a match F1 is not
ours. The main-menu hint gains F1 when no pad is connected: "Press Start to play as Player 1, or press F1 for
Splitscreen" (pad mode, no P1 pad), "Splitscreen: connect pads, or press F1" (keyboard + mouse P1). Test drivers:
`utsplit.slatevk 112 1` / `0` (F1 through Slate), `utsplit.kinject F1 1` / `0` (engine InputKey).

### 5.3 Controls / Buttons pages (M2)
Rows per reference §3.2 with the feel settings from §9; Buttons page: one
row per UT action (Jump, Crouch/ToggleCrouch, Slide, StartFire,
StartAltFire, NextWeapon, PrevWeapon, ThrowWeapon, ShowScores, PlayTaunt,
PlayTaunt2, ToggleWeaponWheel, ActivateSpecial, DropCarriedObject,
ToggleComMenu — the names UT binds in `SetupInputComponent`), stored in
our profile as `bind Gamepad_X "Jump"` and applied by rewriting that
player's `GameActions` (`FKeyConfigurationInfo.GamepadKey`) and calling
`ApplyInputSettings(LP)` (exported). Default gamepad layout = UT's shipped
DefaultInput.ini gamepad entries (UNVERIFIED that UT ships a full gamepad
action set; DefaultInput.ini has `TurnRate/LookUpRate` on the right stick
and the four axis configs with DeadZone 0.25 — buttons may be only in
`GameActions` defaults: check `GetDefaultGameActions`, exported).

**As built (M2 T3, controls.cpp):** the pad layout lives only in
`GameActions[i].GamepadKey` (`GetDefaultGameActions`: A Jump, L3 Crouch,
DPad-Down SingleTapDodge *and* GroupTaunt, RT Fire, LT AltFire, LB NextWeapon,
RB PrevWeapon, DPad-Up weapon wheel, DPad-L/R Taunt1/2, Back ShowScores, Start
ShowMenu, B ComsMenu, Y RequestRally). Action tags are UT's (`Fire`, `AltFire`,
`ToggleWepaonWheel` with UT's typo), not the `SetupInputComponent` names above.
`ApplyInputSettings(LP)` rebuilds only `LP->PlayerController->PlayerInput`
(per PC); its global side effects are `UInputSettings` mouse smoothing +
`SaveConfig()` and the console keys — written with the values of the player's
duplicate of P1's profile, i.e. unchanged. There is no crouch-toggle setting in
UT; `ToggleCrouch` is bound by the PC but used by no GameAction, so Crouch:
Toggle renames that PlayerInput's pad "Crouch" mappings to "ToggleCrouch".
Per-player inner deadzone = `FInputAxisProperties.DeadZone` on the 4 stick axes
(axial, rescaled); UE 4.15 has **no outer deadzone** — row dropped. **M3:** the right stick no longer goes through
UPlayerInput for pads (§9 as built), so the inner deadzone is radial there and the outer deadzone row is back (right
stick only); the left stick keeps UE's axial deadzone. New profiles start at 0.15 (saved 0.25 values stay). The M3
Controls page order is reference §3.2: Look speed horizontal / vertical, Invert, Aim curve, Custom exponent (greyed
unless Custom), Turn boost, Turn boost ramp, Zoom sensitivity, Aim smoothing, Aim assist, Inner / Outer deadzone,
Crouch, Field of view, Auto weapon switch, Button bindings >, Reset. The Profile page's "Look sensitivity" multiplier
became "Look speed horizontal / vertical" (same fields as Controls).
`UPlayerInput::ActionMappings` is not a UPROPERTY: +0x140 from the shipped
`ForceRebuildingKeyMaps` @0x180a9f6a0. 0.0.0.19: the page is called **Player Settings** in every menu (internal ids
`UTS_PAGE_CONTROLS`, controls.cpp, `controls:` log lines unchanged); P1 on a Guest / named profile gets the full page and
the Buttons page (§3.6); only P1 on "UT's own" keeps the aim-only page.

**0.0.0.10 shoulders:** UT's stock layout has NextWeapon on **LB** and PrevWeapon on **RB** (UTProfileSettings.cpp
`GetDefaultGameActions`; logged at startup). Our default pad layout swaps exactly that pair (RB = next, LB = previous,
reference): players with no own `bind` table get it written into their GameActions on apply ("default (UT's, shoulders
swapped: RB next)" in the log), "Reset buttons" resets to it, and a saved table is used as is. P1 on a pad keeps UT's
GameActions (they are saved into P1's UT profile) but its live `UPlayerInput::ActionMappings` get the same swap (the two
pad entries exchange their ActionName, then `ForceRebuildingKeyMaps(false)`), re-checked once a second; a custom
(non-stock) P1 layout is left alone. 0.0.0.19: this live swap is for P1 on "UT's own" only; on Guest / named the
whole table (with the swapped shoulders as default) is applied live (§3.6).

### 5.4 Overlay page API (M2 integration, 0.0.0.7)
One mechanism for every module page: `FUTSExtProvider` (overlay.h) owns page ids [FirstPage, LastPage] (match 100..119,
Splitscreen settings 120, Controls/Buttons 130..133) with Build (every frame), Change(row, dir), Accept, Left (page left the
stack), KbDone (name keyboard), EntryReason (pause-page row greyed), Key (raw keys first, button capture) and Capturing
(stick navigation swallowed). Rows are `FUTSExtRow` (copied strings); a CHOICE/SLIDER row may be bound to a module
variable (Choices/ChoiceVal, SliderVal/Min/Max/Step/Fmt) and the overlay steps it before calling Change.

---------------------------------------------------------------------------
## 6. Match options page (P1, standalone)

Row order (0.0.0.10-mo): On leaving line, Quick match (random map), Restart match, Change map, Game type, Time limit, Goal,
Bots, Bot skill, Instagib, Weapons, Player weapons at spawn, Infinite ammo, Player health, Self-damage, Falling damage, God
mode, Force respawn, Respawn wait, Spawn protection, Start with armor, Power-ups, Weapon stay, Low gravity, Player speed,
Game speed, Big head, Balance teams, Team damage, Mercy rule, Overtime, Reset, Select / Save / Delete match settings.
P1's pause page has "Quick match (random map)" as its first row (the menu opens on the row below it).

### 6.1 Game modes (built in M2 T1, `src/UTSplit/matchopts.cpp`; class paths = `/Script/UnrealTournament.<Class>`)
| Row value | Class | Map prefix | Notes |
|---|---|---|---|
| Deathmatch | UTDMGameMode | DM- | |
| Team Deathmatch | UTTeamDMGameMode | DM- | `?Game=TDM` alias exists (DefaultEngine.ini `GameModeClassAliases`) |
| Capture the Flag | UTCTFGameMode | CTF- | `?TimeLimit` is the whole match; InitGame halves it per half |
| Duel | UTDuelGame | DM- | |
| Duel Showdown | UTShowdownGame | DM- | (DESIGN said "Duel Showdown / Showdown" the other way round) |
| Showdown | UTTeamShowdownGame | DM- | round-based |
| Blitz | UTFlagRunGame | **FR-** | round-based (DESIGN omitted the FR prefix) |
There is no C++ Elimination mode (only community blueprint mutators/HUDs mention it); not listed.

### 6.2 URL options parsed by `AUTGameMode::InitGame` (verified)
`TimeLimit` (minutes), `GoalScore`, `BotFill` (**humans count toward it**; `BotFill` 0 or absent = UT fills a
standalone match itself, so "no bots" needs `ForceNoBots=1`) / `Bots` (= BotFill N+1, assumes one human),
`Difficulty` (0..7: Novice, Average, Experienced, Skilled, Adept, Masterful, Inhuman, Godlike — `GetBotSkillName`),
`ForceRespawn`, `RespawnWait` (int s), `StartArmor` (**bool**, not an amount), `MaxPlayerWait`, `ForceNoBots`, `VSAI`,
`Mutator=a,b` (short names resolve to blueprint asset `Mutator_<a>` or native `UTMutator_<a>`); team modes
`BalanceTeams`, `NumTeams`, `BotTeam`, `MercyScore`; CTF `HalftimeDuration`; Showdown `XRayBreaker`, `PowerupBreaker`.
Not a URL option: team damage (`AUTTeamGameMode::TeamDamagePct`, a reflected field — the plugin writes it after its
own travel).

### 6.3 Rows (as built)
On leaving line ("On leaving: nothing changes / restart on <map> / restart as <mode> / with the new settings"), Restart
match (now: one travel with the shown settings), Change map (<> cycles the mode's maps, A opens the list; "(now)" /
"(next)"), Game type (time limit and goal reset to the new mode's class defaults), Time limit (None, 1-5, 10..60),
Goal score / Frag / Capture limit / Rounds to win (None, 1..100), Bots (Auto, Off, 1..15), Bot skill, Force respawn,
Respawn wait (0..10 s), Start with armor, Balance teams + Team damage (Off/50%/100%) greyed "team games only", Instagib
(`Mutator=Instagib`, blueprint Mutator_Instagib), Weapons (0.0.0.10: Default / Random / "<X> only"; was Weapon arena: `Mutator=WeaponArena?ArenaWeaponPath=<weapon class
path>`, greyed "(instagib)" when Instagib is on; all 12 weapon paths were found in the asset registry), Game speed
(`Mutator=GameSpeed?GameSpeed=<f>`, UT clamps 0.5-2.0), Big head (`Mutator=BigHead`, ships), Reset to defaults (every row
to the mode's class default object; map and game type stay), Select / Save... / Delete match settings.
Values on entry are read from the **running** game mode by UE reflection (not from our file), so "(now)" is honest.
Shipped mutator assets seen in the scan (for later rows): AddImpactHammer, AddTrans, AllowBehindView, BigHead,
FriendlyFire, Instagib, LowGrav, WeaponsStayOff/On, LeapFrag, LetsBounce (+ UT4UU/community ones on Austin's install).

### 6.4 Apply semantics (verified run1, `work/m2/t1/`)
Leaving the page (B, Start, or closing the menu) with any difference from the live game → exactly one
`open <Map>?Game=<class>?TimeLimit=..?GoalScore=..?BotFill=..|ForceNoBots=1?Difficulty=..?ForceRespawn=..?RespawnWait=..
?StartArmor=..[?BalanceTeams=..][?Mutator=..][?ArenaWeaponPath=..][?GameSpeed=..]` through `UUTGameEngine::Exec`, on the
next tick, after P1's menu closes. **Local players survive `open` travel** (DESIGN's "the plugin must re-add P2..P4"
was wrong; players.cpp's re-add path is only a fallback). `-utsplit_start=1` re-arms after every travel.
"Now" rows — exported setters exist (DESIGN said none): Time limit and Goal score in DM/TDM/Duel
(`AUTGameState::SetTimeLimit` + `SetRemainingTime` keeping the elapsed time, `SetGoalScore`, plus the game mode's
reflected `TimeLimit`/`GoalScore`), Bots (`AUTGameMode::SetBotCount`, BotFillCount = NumPlayers + n) — only while the
pending game type is the running one. **0.0.0.20:** Bot skill, Force respawn, Respawn wait, Start with armor and (team
games) Balance teams / Team damage are written on the running authority game mode too (table in §6.6). Everything else
(Map, Game type, Instagib, Weapons, Game speed, Big head, Power-ups) is on exit. Last used options:
`Saved\UT4-splitscreen\matchopts.txt`; `-utsplit_map=last` opens them. Saved sets: `Saved\UT4-splitscreen\matchsets\<key>.txt`.

### 6.5 Map list and map sizes (0.0.0.10-mo, verified run1)
`GetAllAssetData(UWorld::StaticClass(), Arr, false)` works header-free; FAssetData (4.15 shipping) is 0x58 bytes: six
FNames (ObjectPath, PackageName, PackagePath, GroupNames, AssetName, AssetClass), TSharedMapView (16), ChunkIDs
TArray, PackageFlags. One scan per process (the array is leaked on purpose: no FAssetData destructor header-free).
Austin's install lists 129 maps (stock + community).

**Size tags.** `UUTLevelSummary` (UTLevelSummary.h) has `AssetRegistrySearchable` `OptimalPlayerCount` (default 6) and
`OptimalTeamPlayerCount` (default 10); UT itself reads them from the world asset's tags (`UTGameState.cpp`
`NAME_MapInfo_OptimalPlayerCount` = "OptimalPlayerCount"). There is no Min/MaxPlayers tag. Header-free read of
`FAssetData::TagsAndValues`: `TagsObj` (+0x30, the TSharedRef's object pointer) is the `TMap<FName, FString>`: +0x00
element data, +0x08 Num, +0x0C Max, +0x10 inline allocation bits (uint32[4]), +0x20 heap bits pointer (used when not
null), +0x28 NumBits; element stride 0x20 = FName key +0x00 (8 bytes, compared with `FName(L"...", FNAME_Find)`),
FString value +0x08 (data, num, max). Elements whose allocation bit is clear are skipped. Source: 4.15 SparseArray.h,
BitArray.h, Set.h, ContainerAllocationPolicies.h; verified by the logged table (every map has both tags).

**Categories** (one per map, the same in every mode; `MapCat` in matchopts.cpp): most maps carry exactly the default
pair 6 / 10, i.e. the author never set them (no information), so 6 / 10 -> **Other** - except Epic's Duel playlist maps
(DefaultGame.ini `Playlist` "Duel": DM-ASDF, DM-Solo, DM-Lea, DM-DeckTest) -> Small. Rated maps: **Small** = FFA <= 4, or
FFA <= 6 with team <= 8; **Large** = FFA >= 12, or FFA >= 10 with team >= 16; else **Medium**. Austin's 129: small 35,
medium 24, large 2 (FR-Ashes01, FR-MeltDown2025a), other 68; the full table is logged at the first scan as
`matchopts: map sizes: <map>(<ffa>/<team> S|M|L|O)` (run1 `UTSplit.log`).
**List page:** grouped under non-selectable text rows "- Small maps (n) -", "- Medium maps (n) -", "- Large maps (n) -",
"- Other maps (no size set) (n) -" (alphabetical inside), current map "(now)", pending "(next)"; the list opens on the
pending map. A page holds 64 rows: when a mode has more maps than fit, a "<n> more: <> on Change map" line ends it (<>
on the Change map row cycles every map in the same grouped order).

### 6.6 Parity rows (0.0.0.10-mo) and the plugin-held "extras"
Rows UT has no URL option for are held by the plugin (`gForce`) and applied to **every** match world once something
put them in force (a travel from the page, a quick match, `-utsplit_map=last`, or a "now" edit); a fresh process plays
vanilla until then. **0.0.0.11:** they stay in force across our own travels and UT's own map changes, but stop when
the game is back in the main menu (UT-Entry) other than on the way of our travel (`-utsplit_map=last` keeps them through
the one menu it passes): a match started later from UT's own UI (Instant Action, Create game) is vanilla. Each world remembers the original value on first change, so Default / Off puts the game's value
back. Authority only (standalone or listen host); a LAN client never applies them. They are saved in matchopts.txt and
the sets (`mercy`, `spawnweapons`, `infiniteammo`, `selfdamage`, `falldamage`, `godmode`, `health`, `gravity`, `powerups`,
`playerspeed`, `spawnprotection`, `weaponstay`, `overtime`; `arena "random"`).

| Row | Values (default) | Lever (verified offset at runtime, `matchopts: reflected (0.0.0.10)` line) | Applies |
|---|---|---|---|
| Bot skill (0.0.0.20) | Novice..Godlike, **Mixed** (`skill "mixed"`; URL `?Difficulty=3`) | `AUTGameMode::GameDifficulty` + exported `AUTBot::InitializeSkill(float)` (only AUTBot implements it; writes `AUTBot::Skill` +0x4c0, `work/rea-m8.md`) on every bot of `PlayerArray` (PS Owner IsA AUTBot): level + the bot's own character adjust (Skill - GameDifficulty at first sight). Mixed: a random level 0..7 per bot controller, stable for the world; new bots get one on the next poll (30 ticks), kept over our travels / UT's map changes, off in the main menu | now (same game type) / on exit |
| Force respawn (0.0.0.20) | Off, On | `AUTGameMode::bForceRespawn` (native bool; DefaultTimer reads it) | now (same game type) / on exit |
| Respawn wait (0.0.0.20) | 0..10 s | `AUTGameMode::RespawnWaitTime` + exported `AUTGameState::SetRespawnWaitTime` (UT copies it at InitGameState; clients read the game state's) | now (same game type) / on exit |
| Start with armor (0.0.0.20) | Off, On | `AUTGameMode::bPlayersStartWithArmor` (read at each spawn) | next spawn (same game type) / on exit |
| Balance teams (0.0.0.20, team) | Off, On | `AUTTeamGameMode::bBalanceTeams` | now (same team game type) / on exit |
| Team damage (0.0.0.20, team) | Off, 50 %, 100 % | `AUTTeamGameMode::TeamDamagePct` (no URL option: also written after our travel; DefaultTimer sets bTeamProjHits) | now (same team game type) / after travel |
| Map, Game type, Instagib, Weapons, Game speed, Big head | | URL / mutators: need a new match | on exit |
| Quick match (random map) | action | random map of the pending/current game type; Small maps when 2+ local players or from the menu; never the current map | now (one travel) |
| Weapons | Default, Random, "<X> only" x12 | `Mutator=WeaponArena?ArenaWeaponPath=` (built M2); Random = a new X (not hammer / redeemer) at each of our travels | on exit |
| Player weapons at spawn | Default, All weapons | append 9 weapon classes (DM's own DefaultInventory is empty: the Enforcer comes from the character) (`StaticLoadClass`) to `AUTGameMode::DefaultInventory` (TArray, grown with `FMemory::Realloc`); Default = original count; greyed with Instagib / a Weapons choice | next spawn |
| Infinite ammo | Off | `AUTGameMode::bAmmoIsLimited` = false (UTWeapon.cpp: no ammo cost when false and Ammo > 9) | now |
| Player health | Default (100), 10, 25, 50, 75, 125, 150, 199 | `AUTCharacter::Health` = `HealthMax` = N on each new pawn (PlayerArray -> PS Owner -> `AController::GetPawn`), players and bots | each spawn (current pawns on change) |
| Self-damage | On | hook `AUTGameMode::ModifyDamage_Implementation`: damage 0 when InstigatedBy == the injured pawn's Controller (momentum kept) | now |
| Falling damage | On | same hook: damage 0 when DamageType == `UUTDmgType_Fell` | now |
| God mode | Off, All players, Player 1..4 | `AUTCharacter::bDamageHurtsHealth` = false on that local player's pawn (UT's own `God` cheat field) every tick; true again when off | now |
| Spawn protection | Default, Off, 1..5, 10 s | `AUTGameState::SpawnProtectionTime` | now |
| Power-ups | On, Off | hook `AUTGameMode::CheckRelevance_Implementation`: false for `AUTPickupInventory` whose `InventoryType` is a `AUTTimedPowerup` (UDamage, Berserk, Invisibility) or `AUTJumpBoots` (destroyed at BeginPlay) | on exit (map load) |
| Weapon stay | Default, Off, On | `AUTGameState::bWeaponStay` (bitfield; UTPickupWeapon.cpp reads it at pickup) | now |
| Low gravity | Off, Low 75 %, Medium 50 %, High 25 % of the map's gravity | exported `AUTGameMode::SetWorldGravity(float)`, original from `AWorldSettings::GetGravityZ` | now |
| Player speed | 50..200 % by 10 (100) | `AUTCharacter::MaxSpeedPctModifier` on every pawn every tick (overrides UT's speed boosts while not 100 %) | now |
| Mercy rule (team) | **Default** (0.0.0.11: no `?MercyScore` sent, UT's own value; the row shows the mode's CDO value, CTF 5, else 0 = off), Off, 3, 5, 8, 10, 15, 20, 25, 50 | `?MercyScore=` (only when not Default) + `AUTTeamGameMode::MercyScore` write; read back from the running game | now (same game type) / on exit |
| Overtime | Default, Off, On | `AUTGameMode::bAllowOvertime` (bitfield; UTGameMode.cpp: a tie at the time limit goes to overtime) | now |

Bitfield / native bools header-free: `UBoolProperty` has FieldSize, ByteOffset, ByteMask, FieldMask (uint8 each) at
**+0x78**, and the shipping `Offset_Internal` is at **+0x50** (not the header's +0x4C; run1 dump, confirmed in runA-C); a native bool reads
`01 00 01 ff`, a bitfield `01 00 01 01`. The plugin finds Offset_Internal by value and checks the four bytes before
using a bool (`matchopts: bool <name>: offset ... mask ...`), else the row is greyed "not available".

**Parity audit** (reference §4.2 = Quake3e; AQtion = `aqtion-splitscreen/docs/SPLITSCREEN-DESIGN.md` server options):

| Reference / AQtion row | UT4 | Status |
|---|---|---|
| Q3 1 Restart round | Restart match | built (M2) |
| Q3 2 Change map / AQ Next map | Change map, grouped by size | built (sizes new) |
| Q3 3 Game type | 7 C++ modes | built (M2) |
| Q3 4 Time limit, 5 Frag / Capture limit | Time limit, Goal score | built (M2; now in DM/TDM/Duel) |
| Q3 6 Instagib | Instagib mutator | built (M2) |
| Q3 7 Weapons Default / Random / X only; AQ Weapons presets | Weapons | built (Random new) |
| Q3 8 Player weapons at spawn; AQ All weapons | Default / All weapons | built (new). "Gauntlet only" ~ Weapons "Impact hammer only" |
| Q3 9 / AQ Infinite ammo | Infinite ammo | built (new) |
| Q3 10 / AQ Bots | Bots Auto / Off / 1..15 | built (M2) |
| Q3 11 / AQ Bot difficulty | Bot skill (8 levels + Mixed) | built; Mixed (random per bot) via `AUTBot::InitializeSkill` (0.0.0.20) |
| Q3 12 / AQ Friendly fire | Team damage | built (M2) |
| Q3 13 Self-damage | Self-damage | built (new, hook) |
| AQ Falling damage | Falling damage | built (new, hook) |
| Q3 14 God mode | God mode | built (new) |
| Q3 15 Player health | Player health | built (new) |
| Q3 16 Low gravity | Low gravity | built (new) |
| Q3 17 Power-ups, 18 Quad damage | Power-ups (UDamage is UT's quad) | built (new); no separate UDamage row |
| Q3 19 Player speed | Player speed (+ Game speed mutator) | built (new) |
| Q3 20 Weapon respawn; AQ Item / Weapon respawn | Weapon stay | built (new). Respawn *time* is per pickup actor (`AUTPickup::RespawnTime`): no game-wide lever |
| Q3 21 Respawn time; AQ Respawn delay | Respawn wait, Force respawn | built (M2) |
| Q3 22 Wave respawns | - | no lever (UT has none outside Blitz's own rounds) |
| Q3 23 Round time, 24 Max rounds | Time limit (per round in Showdown), Rounds to win | built (M2) via the Time / Goal rows |
| Q3 25 Sudden death | Overtime | built (new) |
| Q3 26 Swap roles | - | not applicable (Blitz swaps sides itself) |
| Q3 27 / AQ Spawn protection | Spawn protection | built (new) |
| Q3 28 Warmup | - | not built: UT's warmup is the online ready-up (`bRequireReady` / `?ForceWarmup`); a local match has nothing to shorten (`-utsplit_start` readies everyone) |
| Q3 29 Game volume | - | not built: UT's own Esc > Settings > Audio; the lever (`UUTGameUserSettings::SetSoundClassVolume`) would change P1's saved UT audio settings |
| Q3 30-33 Reset, Select / Save / Delete settings; AQ Saved settings | same | built (M2; new rows included) |
| AQ Quick Local Match | Quick match: pause page, Match options, `utsplit.quick`, `-utsplit_quick=1` | built (new) |
| AQ Weapon bans / Item bans | - | no lever built: per-weapon removal needs `AUTMutator_WeaponReplacement`'s config array (not a URL option); Weapons "X only" and Power-ups Off cover the common cases |
| AQ Bot chat, joke / humor sounds, announcements, time / frag warnings | - | no verified lever (UT's announcer / taunts are per-player UT settings) |
| AQ Weapon choice in DM, Weapons / Items carried, Team grenades, Darkmatch, Spectating dead players | - | not applicable (Action Quake rules) |
| Aim assist | per-player Controls row + host switch (M3) | built, not duplicated here |

---------------------------------------------------------------------------
## 7. Splitscreen settings page (P1; at the main menu from the Splitscreen page, §5.2)

**0.0.0.20: no Max players row** (as Quake3e: fixed): UE 4.15's XInput reader handles exactly 4 pads, so the local cap is
`UTS_MAX_SLOTS` = 4. A `max_players` line in an old settings.txt is ignored (logged once) and dropped at the next save;
`-utsplit_max=<1..4>` stays as a hidden test switch. A pad beyond the cap: no hint, `join refused (pad N): all 4 players
are in`. The LAN host's player cap for split-joins (net.cpp) is unrelated.

| Row | Values | Default | Mechanism |
|---|---|---|---|
| Game volume | 0..150 % in steps of 10 (100 % = UT's own) | **50 %** | ours (0.0.0.14, reworked 0.0.0.16, `game_volume`): writes `FApp::VolumeMultiplier` = Game volume x (game window in front ? 1.0 : `FApp::GetUnfocusedVolumeMultiplier()`) every frame from the viewport Tick and after every `FWindowsPlatformMisc::PumpMessages` (which writes 1.0 / unfocused on each main-loop call); never reads it back, so nothing compounds. Engine (`FActiveSound::UpdateWaveInstances`) and XAudio2 read it, so every sound follows; UT's saved audio settings are not touched (`work/rea-m5.md` §4). Off with Splitscreen Disabled (no hook, no write) |
| Auto-start match | 5 s, 10 s, Off | **5 s** | ours (0.0.0.17, `auto_start "5"|"10"|"off"`): every match this PC hosts (standalone or listen; never on a LAN client, where the server decides) starts by itself: once the match world is up (game state, not in progress, 120 ticks after the first match world) a note "Match starts in N..." in every view counts down, UT's pre-match menu is closed (HideMenu, ClearPause if still paused) so the game never sits paused, and when it reaches 0 every local player is readied (`ServerToggleWarmup`, as `-utsplit_start=1` always did); late joiners with no pawn are spawned. Re-armed per match world (page Quick match / Start match, UT's own "Start LAN match", our match-options travels). `-utsplit_start=0` = off for a run, `-utsplit_start=1` = immediate (agent runs) |
| Two players | Top / bottom, Side by side | Top / bottom | §8 |
| Three players | Wide view on top / on bottom | bottom (engine FavorTop = 2 up, 1 wide below) | §8 |
| View borders | Off, Thin, Thick | **Thin** | ours (0.0.0.21, `view_borders "off"|"thin"|"thick"`; AQtion `cl_splitBorder`): §8 |
| Menu size | 0.50x, 0.75x, 1.00x, 1.25x, 1.50x | 1.00x | ours (M3: scales every overlay page, notes and the hint; it is the overlay's layout unit) |
| Join button | A, B, X, Y, LB, RB, Back, Start | A | ours |
| Join by | Press, Hold 0.3/0.5/0.7/1/1.5 s | Hold 0.7 s | ours |
| Join hint | Off, When a pad is used, 10 s at start | When a pad is used | ours |
| Lost pad | Wait for a pad, Remove after 30 s | **Wait for a pad** | ours (0.0.0.21, `lost_pad "wait"|"remove_30s"`; players 2-4, §2.3), live |
| Player 1 uses | Keyboard + mouse, Gamepad | **Gamepad** (0.0.0.10; was Keyboard + mouse) | `bOffsetPlayerGamepadIds` CDO byte at module load (next launch after a change); §2.1 |
| Player 1 pad (Gamepad only) | First to press Start, Controller 1..4 | First to press Start | ours (0.0.0.17, `p1_pad "first"|"0".."3"`): slot map, live; a fixed controller is P1's at once and from launch; First to press keeps the current P1 pad until it disconnects; §2.1 |
| Cursor speed | 50, 75, 100, 125, 150, 175, 200 % | 100 % | ours (0.0.0.10, `cursor_speed`; P1's pad cursor in UT's menus, §2.1) |
| Allow aim assist (local games) | Off/On | On | ours (M3; `-utsplit_aimassist=0` forces Off for a run) |
| Splitscreen | Enabled / Disabled (next launch) | Enabled | ours (M3, §2.1) |
| Player 1 profile: <name> (0.0.0.20) | submenu: Guest / profiles / UT's own | Guest (pad P1) | same page as the main-menu Splitscreen page's row; greyed "UT's own (keyboard + mouse)" when the host pad player opened the page, "(LAN client)" on a client |
| Guest defaults > | controls/buttons template | | ours |
| Player 1 profile > | | | ours |

Who sees it: P1, or with a keyboard+mouse P1 the lowest joined pad player ("Splitscreen settings (host)", §2.1).
0.0.0.17: non-host players' pause pages no longer list the host rows (Quick match, Match options, Splitscreen settings)
at all (Match options was a greyed "host only" row); P1's greyed "Game menu … Player 1 uses Esc" row is dropped.
Stored in `Saved\UT4-splitscreen\settings.txt` (`settings_version "2"` since 0.0.0.10). Dropped: Fill screen vs Equal
grid, wide-view player, HUD shape, session mode (no engine equivalents).

---------------------------------------------------------------------------
## 8. Layouts

Engine 4.15 `ESplitScreenType` (UNVERIFIED exact numbering in this build;
UT's `7 + (NumPlayers-4)` → 8 for 5 and 9 for 6 implies entries 0..7 exist:
None, TwoPlayer_Horizontal, TwoPlayer_Vertical, ThreePlayer_FavorTop,
ThreePlayer_FavorBottom, FourPlayer_Grid, FourPlayer_Vertical,
FourPlayer_Horizontal — confirm with Ghidra on the engine's
`UpdateActiveSplitscreenType` switch). UT's constructor sets
`MaxSplitscreenPlayers = 6` and hijacks `SplitscreenInfo[8..9]` (verified).

The engine's `UpdateActiveSplitscreenType` picks horizontal / favour-top /
grid from `GameMapsSettings` (`TwoPlayerSplitscreenLayout`,
`ThreePlayerSplitscreenLayout`, config keys). Two ways to honour our rows:
(a) write those GameMapsSettings fields (config CDO, offsets UNVERIFIED) —
clean, engine does the rest; (b) hook `UUTGameViewportClient::
UpdateActiveSplitscreenType`, call the original, then overwrite
`ActiveSplitscreenType` from our settings. (b) needs one byte offset and
works live; choose (b), verify with a screenshot in M2.

**M2 T2 finding (verified in the 4.15 headers and Ghidra):** the enum is
`None 0, TwoPlayer_Horizontal 1, TwoPlayer_Vertical 2, ThreePlayer_FavorTop 3,
ThreePlayer_FavorBottom 4, FourPlayer 5, SplitTypeCount 6` (there is no
FourPlayer_Vertical/Horizontal; UT's 7+(N-4) skips 6 and 7).
`ActiveSplitscreenType` is the byte at **UGameViewportClient+0x78** (the shipped
engine `UpdateActiveSplitscreenType` @0x1805673a0 and UT's @0x1802b7910 both
write `[this+0x78]`; GameMapsSettings TwoPlayer/ThreePlayer layout bytes are
+0x59/+0x5a). FavorTop = player 1 wide on top, players 2+3 below; FavorBottom =
players 1+2 on top, player 3 wide below (the line above had it backwards). The
engine calls `LayoutPlayers` only when a player is added/removed, so a live
change calls the exported `UGameViewportClient::LayoutPlayers` itself. Built as
option (b). UT's menu world uses `AUTMenuGameMode` (no HUDClass set = engine
`AHUD`), so the overlay never draws at the main menu: no menu-world Start page.

**View borders (0.0.0.21, overlay.cpp `DrawBorders`).** Drawn in the whole-window `UUTGameViewportClient::PostRender`
hook (after every view and HUD) in a match world: the cells are read from the engine's own table,
`UGameViewportClient::SplitscreenInfo` (TArray<FSplitscreenData> at **+0x60**, UT resizes it to 10) at index
`ActiveSplitscreenType` (+0x78), each a TArray<FPerPlayerSplitscreenData {SizeX, SizeY, OriginX, OriginY}> in 0..1 (what
`LayoutPlayers` copies into each ULocalPlayer's Origin/Size), so top/bottom, side by side, wide-on-top / wide-on-bottom
and the 2x2 grid all follow whatever the engine laid out. Every cell edge inside the window gets a near-black line
centred on it: Thin = max(2, round(height/540)) px (2 px at 720p/1080p), Thick = twice that. One log line per split type /
style change: `overlay: view borders thin; split type N, M cells [P1 x,y wxh] ...` then `overlay: view borders drawn T px`.
Entry layout (field order, +0x60) is from the 4.15 headers + the UT constructor decompile; UNVERIFIED in a run until the
first log line shows the cells.

HUD: `AUTHUD` scales by `Canvas->ClipX/1920` and `SizeY/1080` and places
the minimap at `SizeX - MapSize` — i.e. per-viewport, no splitscreen
special-casing found in `UTHUD.cpp` (grep: no `IsSplitScreen`/`SafeZone`
use). Two stacked 1600×450 views looked right in S1. No "4:3 centered"
equivalent needed; a per-player HUD scale override already exists
(`HUDWidgetScaleOverride` in the profile) if small cells need it.

---------------------------------------------------------------------------
## 9. Input and aim feel (M3 polish; M1 uses UT's stock gamepad path)

Verified UT path: DefaultInput.ini maps `Gamepad_RightX → TurnRate`,
`Gamepad_RightY → LookUpRate` (scale 1), axis properties DeadZone 0.25,
Exponent 1, Sensitivity 1; `AUTPlayerController::TurnAtRate(Rate)` does
`AddYawInput(Rate * BaseTurnRate(45) * DeltaSeconds)` — i.e. 45 °/s at
full stick, with the engine's dead-zone/exponent applied in
`UPlayerInput` before. That is slow and linear; the reference wants 320/200
°/s with curves, turn boost, zoom sensitivity and radial deadzones.

Design (M3): in the `InputAxis` hook, for `Gamepad_RightX/RightY` of a
joined pad: read the raw delta (-1..1, pre-deadzone — UE4 XInput passes
raw values; the deadzone is applied later in `UPlayerInput`, UNVERIFIED
for 4.15), run the reference model (radial inner/outer deadzone, curve,
boost, zoom factor from the PC's FOV, smoothing), then **swallow** the
event (return true) and call exported `APlayerController::AddYawInput/
AddPitchInput(float)` on that player's PC with `deg = speed × curve ×
DeltaTime`. `UPlayerInput` then never sees the right stick, so UT's own
sensitivity rows have no effect for pads (documented). Left stick, triggers
and buttons stay with UT's bindings. `UTPlayerController::InputAxis` first
offers the axis to `MyUTHUD->ProcessInputAxis` (radial/weapon-wheel menus)
— our hook sits above the viewport client, so UT's weapon wheel still gets
the right stick while it is open only if we pass through when the wheel is
up (UNVERIFIED how to detect; M3 detail).

Aim assist (M3, local matches only, default Off): targets = alive
non-teammate `AUTCharacter`s visible from the player's camera, slowdown bubble and rotational follow with the
reference's numbers, applied after the curve inside the same model; gated on net mode and the host switch.

**As built (M3 part A, 0.0.0.8, `src/UTSplit/aim.cpp`; evidence `work/m3/aim/`):**
- Still UNVERIFIED with a real pad: that the engine hands the viewport raw (pre-deadzone) XInput values (the agent
  runs inject synthetic values into the same state; Austin's pad pass checks the feel).
- **Pitch sign (0.0.0.10):** `FSceneViewport::OnAnalogValueChanged` (4.15) passes `Gamepad_RightY` to `InputAxis`
  **negated** (`Key == EKeys::Gamepad_RightY ? -Value : Value`; XInput itself reports stick up as +), so at the viewport
  stick up < 0. 0.0.0.9 used that value as "+ = up" and pad players looked inverted with Invert off (Austin's first pad
  test). The model now takes `-Axis[RightY]` as the stick (up = +1 = UE pitch up); `utsplit.aimtest <slot> <rx> <ry>`
  takes the physical stick (+ry = up) and injects it negated like the engine.
- **Per-frame, not per-event:** XInput/Slate deliver an axis event only when the value changes, so a held stick sends
  nothing. The InputAxis hook therefore only routes: for Gamepad_RightX/Y of a pad player it keeps the raw value
  (`FPadState::Axis`) and hands the engine **a centred value** (not `return true`), so UPlayerInput's stored right-stick
  value is always 0 and UT's TurnAtRate never turns the pad player, even after a swallow/pass switch. Every frame the
  viewport `Tick` hook runs the model per player and calls `AddYawInput(deg / InputYawScale)` /
  `AddPitchInput(deg / InputPitchScale)` with deg = rate x the Tick's DeltaSeconds (real frame time; equal to
  `UWorld::GetDeltaSeconds` at 100 % game speed, logged). RotationInput is applied at the PC's next PlayerTick
  (one frame later), so look speed is exact (applied 101.25 deg / control rotation +100.41 in a 1 s test; the last
  frame is still pending when the test reads it).
- Model: radial inner deadzone with rescale and outer deadzone (`deadzone`, `deadzone_outer`); curve on the magnitude
  (linear m, standard m^2, dynamic smoothstep m^2(3-2m), custom m^e); turn boost on yaw, `1 + (boost-1) x ramp` while
  m > 0.9, ramp over `turn_boost_ms`, reset below; zoom factor `z^zoom_sens`, z = tan(GetFOVAngle/2) /
  tan(camera DefaultFOV/2) clamped 0.02..1; optional smoothing (50 ms time constant); yaw/pitch speeds; invert.
- Who: slots 2..4 always; P1 only with "Player 1 uses: Gamepad" (pad 0), with the settings of its profile (§3.6:
  Guest / named; on "UT's own" `profiles\_p1.txt` and the aim rows only, crouch/FOV/buttons UT's own). Off in the menu world, while
  the world is paused, while that player's overlay menu is open, and while UT's radial menu is open
  (`AUTHUD` bShowComsMenu/bShowWeaponWheel/bShowDropMenu, §1.5): then the raw stick goes to UT (the wheel works) and
  we do not turn.
- Aim assist: targets from `AGameStateBase::PlayerArray` -> `PlayerState.Owner` (controller) -> `GetPawn`, must be an
  alive (`AUTCharacter::IsDead`) non-teammate (team via PlayerState+0x440/+0x390; FFA = everyone) within 1500 UU of the
  camera (`GetPlayerViewPoint`), off-axis angle inside the bubble atan(72/dist) capped at 12 deg; line of sight with
  the exported `AUTPlayerController::LineOfSightTo` (a real trace, body then head; cached 100 ms per target).
  Weight 1 inside 40 % of the bubble, linear to 0 at its edge, faded at 1/0.1 s. Slowdown x0.64 / x0.45 on the
  player's own look rate; follow = 0.375 / 0.6 x the target's angular velocity seen from the camera (only with
  stick input), capped 120 deg/s. A look rate > 300 deg/s (note: full stick at the default 320 deg/s yaw counts) turns
  both off for 150 ms. Gate: `UWorld::GetNetMode` 0/2 (standalone/listen) and the host switch; otherwise the Controls
  row reads "Aim assist - local games only" / "Aim assist - host: not allowed" (never greyed on Guest defaults).
  Marker (0.0.0.19): " +" after the shown name (GetNickname / SetPlayerName path) for every player whose name we set
  (P2..P4; P1 on Guest / named, standalone / listen host), as in Quake3e: the name is where the other players look
  (scoreboard, kill feed), and one marker is enough. The corner glyph (green Standard / yellow Low "+", top right of the
  player's cell) stays only for a player whose name we cannot mark: P1 on "UT's own" or on a LAN client
  (`UTSplit_SlotNameOurs`). The profile name is never changed. **0.0.0.20:** the level shows (UT names carry no colour):
  Low = " +", Standard = " ++" (base name cut to 18 / 17 characters: UT clamps names at 20); the corner glyph draws one
  yellow "+" (Low) or two green "++" (Standard). `UTSplit_SetSlotMark(Slot, Level 0..2, PS)`.
- UT's own right-stick rows (sensitivity, invert in UT's menu) no longer affect pad players; the old `look_sens` profile
  key is read once and migrated to yaw = 320 x look_sens, pitch = 200 x look_sens (then dropped on save).

---------------------------------------------------------------------------
## 10. Milestones

### M1 — join, profiles (minimal), pause menu, leave (after S2)
Executor tasks (each a windowed-run-verified round, 0.0.0.N):
1. **Input hooks** (`InputKey`/`InputAxis` on the viewport client): log
   every gamepad event with ControllerId; prove a pad with no player is
   seen. Scripted check: none possible without a pad — Austin checklist +
   log evidence from `-utsplit_cmds` synthetic injection: add a
   `utsplit.key <id> <keyname> <pressed>` console command that calls our
   hook handler directly, so join/menu logic is testable headless.
2. **Join/leave state machine + reserved-slot picker (Guest only)** with
   `CreateLocalPlayer`/`RemoveLocalPlayer`; re-add after travel.
3. **Overlay renderer** (`AUTHUD::PostRender` hook, DrawRect/DrawText,
   fonts): pause page with Resume / Switch team / Suicide / Leave / End
   game, navigation, confirm pages, notes; screenshots per state via
   `utsplit.shot`.
4. **Profiles v1**: text files, Guest, New profile… with the on-screen
   keyboard, picker at join, `UUTProfileSettings` duplicate for P2..P4,
   name via `SetName`; Profile page: switch.
5. **Austin pad pass**: 2–3 pads, join by hold-A, menus on every pad,
   leave, rejoin, 10-minute DM with bots, no crash; checklist in STATUS.
Verification per task: build, install, windowed run via schtasks with
`-utsplit_cmds` driving the synthetic keys, log + screenshots in
`work/m1/<task>/`.

### M2 — match options, splitscreen settings, controls/buttons pages
1. `GetAllAssetData` map list + mutator list; URL builder; one-travel apply;
   saved sets.
2. Splitscreen settings page incl. the `UpdateActiveSplitscreenType` hook
   (side-by-side screenshot as evidence).
3. Controls page (FOV, invert, UT sensitivity rows) and Buttons page
   rewriting `GameActions` + `ApplyInputSettings`.
4. Guest defaults, profile rename/save-as/delete, pad→last-profile memory.

### M3 — aim feel, aim assist, LAN
1. Right-stick rewrite in `InputAxis` (reference curves/boost/zoom).
2. Aim assist with the local-only gate and the name marker.
3. LAN: joining a LAN listen server with extra local players
   (`SendSplitJoin` path; `MaxSplitscreensPerConnection=6` in the shipped
   DefaultGame.ini; invalid net ids for P2..P4 — expect UT4UU interplay).

---------------------------------------------------------------------------
## 11. Open questions for Austin (default if unanswered)

1. **Player 1 input default**: keyboard+mouse (pads start at P2) — matches
   how Austin plays Q3e? *Default: kbm.*
2. **Keep UT4UU installed while developing** (two hook stacks on some
   functions)? *Default: keep; our hook list avoids its targets.*
3. **Keep UT's own in-game menu for P1 only** (Esc) and give P2..P4 only
   our overlay? *Default: yes.*
4. **Drop the reference rows with no UT lever** (god mode, infinite ammo,
   gravity, power-ups off, HUD shape, fill/grid)? *Default: dropped, listed
   in §6.3/§7.*
5. **Aim feel replaces UT's gamepad sensitivity for pads** (answered by M3: yes, built in 0.0.0.8) (UT's own rows
   then do nothing for the right stick)? *Default: yes, in M3; M1/M2 keep
   UT's stock 45 °/s path with a sensitivity multiplier row.*
