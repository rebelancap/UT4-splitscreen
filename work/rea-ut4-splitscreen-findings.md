# UT4 local splitscreen: static RE findings (REA / Ghidra)

Date: 2026-10-17. Analyst: Claude (Opus executor). Method: REA MCP 6.4.0 with Ghidra 12.1.4
(headless, default auto-analysis), plus a small PE export/import parser
(`work/rea/tools/pe.py`) that maps caller addresses to export names and dumps plugin
imports. All of this is static analysis of shipped binaries. Nothing was executed, and
the game folder was only read.

Targets (SHA-256):
- `UE4-UnrealTournament-Win64-Shipping.dll`: `a775de34b347437db7a5913a2ff35863df7838f7c596b3b51de35271ef056485`
- `UE4-Engine-Win64-Shipping.dll`: `c6a93784426f9ff6da821531326adf80ab9dc0ec91ba8f8b6561b061115ebf29`

Addresses use the Ghidra default image base 0x180000000 (VA = base + RVA).
Struct offsets are inferred from the decompiled code. They are marked with names only where the
context makes the field obvious.

## Reopening the analysis

- REA snapshots: `work/rea/ut-game-dll.rea-snapshot` and `work/rea/engine-dll.rea-snapshot`.
  Pass one to `open_binary` as `snapshot_path` with the same target path and `provider_id: "ghidra"`.
  The Ghidra project itself is ephemeral: REA deletes it on close, so a reopen
  re-runs auto-analysis. That took about 1-2 minutes per DLL on this box.
- Evidence bundles holding every decompile and xref result cited here:
  `work/rea/ut-game-dll-evidence.json` and `work/rea/engine-dll-evidence.json`.
- Helper: `python -I work/rea/tools/pe.py name <dll> 0xADDR...` names
  caller addresses from the export table. Use `exports` or `imports` to dump a DLL's tables.

---

## Q1. UUTGameViewportClient: split-layout chooser and other overrides

**Answer:** UT does **not** force a single view. `UpdateActiveSplitscreenType` uses the stock
engine logic for 1-4 players and adds two custom layouts for 5 and 6 players. The UT
constructor raises `MaxSplitscreenPlayers` to **6** and adds SplitscreenInfo entries for
layout indices 8 and 9. UT does **not** override `CreatePlayer`, `RemovePlayer`,
`NotifyPlayerAdded`, `LayoutPlayers`, `InputKey` or `InputAxis` (searched by name; none
exist in the UT dll). The overrides it does have are multi-player-aware, apart from two minor
`ControllerId 0` uses.

`UUTGameViewportClient::UpdateActiveSplitscreenType` @ 0x1802b7910
```c
pWorld = this->GetWorld();
n = UEngine::GetNumGamePlayers(GEngine, pWorld);
if (n < 5) { UGameViewportClient::UpdateActiveSplitscreenType(this); return; } // engine path
this->ActiveSplitscreenType /* +0x78 */ = (char)n + 3;   // 5 -> 8, 6 -> 9 (UT custom layouts)
```

Engine base `UGameViewportClient::UpdateActiveSplitscreenType` @ 0x1805673a0 (engine dll):
```c
n = GEngine->GetNumGamePlayers(GetWorld());
Settings = GetDefault<UGameMapsSettings>();
type = None;
if (Settings->bUseSplitscreen /*+0x58*/ && !this->bDisableSplitScreenOverride /*+0x4f0*/) {
  if (n < 2) type = None;
  else if (n == 2) type = Settings->TwoPlayerSplitscreenLayout /*+0x59*/ ? TwoPlayer_Vertical(2) : TwoPlayer_Horizontal(1);
  else if (n == 3) type = Settings->ThreePlayerSplitscreenLayout /*+0x5a*/ ? FavorBottom(4) : FavorTop(3);
  else { ensure(n == 4); type = FourPlayer(5); }
}
this->ActiveSplitscreenType = type;
```
`SetDisableSplitscreenOverride` @ 0x18055cf70 sets `+0x4f0` and calls the vtable+0x298
updater, which is presumably UpdateActiveSplitscreenType. A string scan of the 17.8 GB pak finds the ini values
`bUseSplitscreen=True`, `TwoPlayerSplitscreenLayout=Horizontal` and
`ThreePlayerSplitscreenLayout=FavorTop`. That scan found one occurrence of each. Which ini file
holds each value was not established; they are probably in BaseEngine.ini and not overridden. Nothing in the user's
`Documents\UnrealTournament\Saved\Config\WindowsNoEditor` overrides them.

`UUTGameViewportClient::UUTGameViewportClient` @ 0x1802ad5a0 (summary of the long body):
- `*(int*)(this+0x70) = 6;`, i.e. **MaxSplitscreenPlayers = 6**. The engine default is 4. This value
  is the cap that `UGameInstance::CreateLocalPlayer` enforces (see Q3).
- `SplitscreenInfo` (TArray at +0x60) is resized to 10 (`FUN_1802b7670(this+0x60,10,1)`).
  Index 8 gets 5 `FPerPlayerSplitscreenData` entries: four 0.33x0.5 tiles plus one 0.33x1.0 column at
  X=0.66. Index 9 gets six 0.333x0.5 tiles (a 3x2 grid).
- Inference: this exists for the **Casting Guide** spectator feature (Q4/Q5), which
  creates up to MaxSplitscreenPlayers local spectator players. Splitscreen rendering was
  therefore exercised in shipping UT, at least on clients.

Other overrides (all decompiled):
| Function | Addr | Multi-player behaviour |
|---|---|---|
| `SetupInitialLocalPlayer` | 0x1802b7700 | Creates the console and calls the base. Only affects player 0 creation. Harmless. |
| `SetActiveLocalPlayerControllers` | 0x1802b74b0 | Loops over **all** `GetLocalPlayers()` and binds each `LP->PlayerController (+0x30)` to the world PC whose `Player (+0x3f0) == LP`. Multi-player-safe. |
| `FinalizeViews` | 0x1802b1c50 | Calls the base, then reads only `LocalPlayers[0]`'s PC (+0xa10 flag) to clear some view-family show flags. Applies family-wide. Cosmetic. |
| `Draw` | 0x1802b1150 | Iterates **every** local player (`GetLocalPlayerIterator`). For each AUTPlayerController/AUTCharacter with a weapon it panini-projects the 1P meshes for that player's view, calls the base Draw, then restores the transforms. Multi-player-aware. |
| `PostRender` | 0x1802b64e0 | Copies the LP list and drops entries with no PC or whose `PC->Player` is null. Calls the base PostRender if any remain, else draws "Waiting for server to respond...". Multi-player-safe. |
| `Tick` | 0x1802b77c0 | `GetLocalPlayerFromControllerId(this, 0)`: toggles a GEngine viewport flag and drives `UUTLocalPlayer::Reconnect` for ControllerId 0 only. Player-0-only but benign. |
| `ReceivedFocus` | 0x1802b6cd0 | `GetLocalPlayerFromControllerId(...,0)` then calls PC vtable+0xfd0 (mouse/cursor-state style). ControllerId 0 only. Cosmetic. |
| Network/redirect handlers (`PeekNetworkFailureMessages`, `PeekTravelFailureMessages`, `NetworkFailureDialogResult`, `LoginFailureDialogResult`, `ConnectPasswordResult`, `CloudRedirectResult`, `DownloadRedirect`, `UpdateRedirects`, `VerifyFilesToDownloadAndReconnect`, `ReconnectAfterDownloadingContent`, `ClientConnectedToServer`, `HttpRequestProgress`) | 0x1802b0540..0x1802b89a0 | All call `GetLocalPlayerFromControllerId` (xref list for EXTERNAL `UEngine::GetLocalPlayerFromControllerId` #0x1328). They route error and download dialogs to player 0. Fine for local play. |

## Q2. UUTLocalPlayer: what a second player hits

**Answer:** Nothing found hard-codes "I am player 0". The risks are online/profile state and
global (whole-viewport) Slate menus. Details:

- `UUTLocalPlayer::PlayerAdded` @ 0x1803a64b0: initialises Slate styles and calls `ULocalPlayer::PlayerAdded`,
  then sends SystemInfo analytics (first time only, global flag). Unless PIE or a CDO, it calls
  `InitializeOnlineSubsystem` (vtable+0x3f8). Then:
  ```c
  if (FParse::Param(FCommandLine::Get(), L"playoffline")) { this[0xd45]=1; this[0xd41]=1; }  // offline mode
  else if (OnlineIdentity /*+0x490*/) {
     if (Identity->vfunc_0x90(GetControllerId()))   // identity call keyed by ControllerId (AutoLogin/GetLoginStatus-like; slot not resolved)
        { this[0xd45]=3; goto done; }
  }
  this[0x2fc]=0;
  done: BlueprintContext registry ->Register(this)  // per-LP, removed in PlayerRemoved @0x1803a6ca0
  ```
- `InitializeOnlineSubsystem` @ 0x180398520 caches IOnlineSubsystem interfaces (Identity, Friends, User
  Cloud, Sessions, Presence, Voice and others) per LP. It binds login-status/login-complete
  delegates with **`GetControllerId()`** as the local user number. Each extra LP therefore
  registers its own delegates for its own LocalUserNum. With the Epic MCP subsystem, a second
  LocalUserNum will almost certainly never log in. Inference: player 2 stays "not logged
  in". That is fine offline, but anything that requires login (cloud profile, progression, ranked)
  will be missing for player 2.
- `GetProfileSettings` @ 0x180078d80 returns `*(this+0x5e0)`, a per-LP pointer. It is filled
  by `LoadProfileSettings` (0x18039d5e0, not decompiled) from cloud/local storage. **Uncertain:**
  whether it stays null for a never-logged-in LP, and whether every caller null-checks it.
  This is the most likely crash source for player 2 and should be verified at runtime.
- `PostInitProperties` @ 0x1803a6cf0: non-CDO calls vtable+0x728, which looks like a config/profile init,
  and creates the per-LP MCP profile manager (+0xbc0). This is per-instance and not shared-state.
- `ShowMenu` @ 0x1803b9c30: builds SUTMainMenu (menu game) or SUTReplayMenu, or asks the GameMode
  class's CDO for its in-game menu. It wraps the result in an SWeakWidget and adds it via
  `GEngine->GameViewport->AddViewportWidgetContent(widget, ZOrder 2)` (vtable+0x228 on
  `GEngine+0x5d8`). Menus are **full-screen viewport overlays, not per-player**. The widget pointer
  is stored per LP (+0x220), so two LPs could open two overlapping menus. Input focus and cursor
  handling also flow through `this->PlayerController` (+0x30).
- `IsMenuGame` @ 0x18039a900 is per-LP and standalone-safe.
- `AUTBasePlayerController::InitInputSystem` @ 0x18011b7d0 forces an MCP profile query for logged-in
  LPs, and calls `UUTGameViewportClient::ClientConnectedToServer` when NM_Client. Harmless.

## Q3. UUTGameInstance / UUTGameEngine: player creation and limits

**Answer:** UT does **not** override `CreateLocalPlayer`, `AddLocalPlayer` or `RemoveLocalPlayer`,
and has no "max local players" logic of its own. Overrides found: `UUTGameInstance::Init`,
`StartGameInstance`, `DeferredStartGameInstance`; `UUTGameEngine::Init`, `Browse`, `LoadMap`,
`Tick`, `Exec`, `PreExit`, `InitializeObjectReferences`. The effective cap is the viewport's
`MaxSplitscreenPlayers = 6`. `UUTGameInstance` bodies were not decompiled. Their only
local-player touch points are `GetFirstGamePlayer` calls in BeginLevelLoading,
DeferredStartGameInstance, HandleDemoPlaybackFailure, HandleOpenCommand,
OnMoviePlaybackFinished and OnReadTitleFileComplete, all of which are boot, movie or travel UI
for player 0.

Engine `UGameInstance::CreateLocalPlayer(int ControllerId, FString& OutError, bool bSpawnActor)` @ 0x1804e20a0:
```c
check(GetEngine()->LocalPlayerClass);              // UT: UUTLocalPlayer
Max = (ViewportClient && ViewportClient->...) ? ViewportClient->MaxSplitscreenPlayers /*+0x70*/ : 1;
for (LP in LocalPlayers) if (LP->ControllerId /*+0xe0*/ == ControllerId)
    { OutError = "A local player already exists for controller ID %d,"; return null; }
if (LocalPlayers.Num() >= Max) { OutError = "Maximum number of players (%d) already created..."; return null; }
if (ControllerId < 0) { pick first free id < Max; check(ControllerId < MaxSplitscreenPlayers); }
NewPlayer = NewObject<ULocalPlayer>(GetEngine(), LocalPlayerClass);
if (AddLocalPlayer(NewPlayer, ControllerId) != -1 && bSpawnActor && GetWorld()) {
    if (GetWorld()->GetNetMode() == NM_Client) NewPlayer->SendSplitJoin();     // vtable+0x230
    else if (!NewPlayer->SpawnPlayActor(URL="", OutError, GetWorld()))         // vtable+0x228
         { RemoveLocalPlayer(NewPlayer); NewPlayer = null; }
}
```
**Important:** `UGameInstance::DebugCreatePlayer`, `DebugRemovePlayer` and
`UGameViewportClient::SSSwapControllers` are **stubbed out in this shipping build**. All three exports
resolve to `0x180787570`, an identical-code-folded empty function shared with 475 exports.
`execDebugCreatePlayer` @ 0x1800bba10 only calls that empty virtual. The console commands
therefore do nothing, and a plugin must call `UGameInstance::CreateLocalPlayer`
(`?CreateLocalPlayer@UGameInstance@@QEAAPEAVULocalPlayer@@HAEAVFString@@_N@Z`, exported) itself.

The engine `check()` macros are live in this shipping build: there are `FDebug::AssertFailed` calls throughout.

## Q4. HUD / input: player-0 assumptions survey

**Input path (engine, not overridden by UT):** `UGameViewportClient::InputKey` @ 0x18054d220:
```c
if (NumLocalPlayers > 1 && Key.IsGamepadKey() && GetDefault<UGameMapsSettings>()->bOffsetPlayerGamepadIds /*+0x5b*/)
    ControllerId++;                                    // optional: pad 0 -> player 1
if (ViewportConsole && ViewportConsole->InputKey(ControllerId, ...)) return true;
LP = GEngine->GetLocalPlayerFromControllerId(this, ControllerId);
if (LP && LP->PlayerController) handled = LP->PlayerController->InputKey(Key, Event, Amount, bGamepad); // vtable+0xb38
```
On Windows, keyboard and mouse always arrive as ControllerId 0, and XInput pads as 0..3. Without the
offset flag, pad 0 and keyboard both drive player 0, and pad 1 drives player 1. With
`bOffsetPlayerGamepadIds=True` (GameMapsSettings ini), pad N drives player N+1, so keyboard/mouse
is P1 and pad 0 is P2. The pak string scan did not include `bOffsetPlayerGamepadIds`, so its shipped
value is unknown; the engine default is False.

UT input overrides are per-PC, with no global-player lookups:
- `AUTPlayerController::InputKey` @ 0x1803fd350 handles a per-PC widget handler (+0x7f8), spectator mouse
  and the Enter/warmup key, forwards to its own `UUTPlayerInput` (+0x490), then calls `APlayerController::InputKey`.
- `AUTPlayerController::InputAxis` @ 0x1803fd280 is the same pattern.
- `AUTPlayerController::InitInputSystem` @ 0x1803fd0c0 creates a per-PC `UUTPlayerInput` and announcer.
- `AUTBasePlayerController::GetUTLocalPlayer` @ 0x18011b3c0 returns `Cast<UUTLocalPlayer>(this->Player)`, which is per-PC.
- UUTPlayerInput overrides only `ExecuteCustomBind`, `PostInitProperties` and `UTForceRebuildingKeyMaps`.
  Key bindings come from the per-LP profile (`UUTProfileSettings::ApplyInputSettings(UUTLocalPlayer*)`).
  Bindings for an LP without a profile are uncertain: probably ini defaults.

**AUTHUD:** `AUTHUD::DrawHUD` (0x1802d2890) and `PostRender` (0x1802dd0b0) are **not** among
the callers of any first-player API (see the table below). The HUD is per-PC and draws into the canvas
the engine sizes per split view. Two kill-feed widgets do use the first local PC.

**Xref survey: callers inside the UT dll, by containing function**
(Ghidra resolved direct calls; computed or indirect calls are not covered.)

| Engine API | Callers in UT dll |
|---|---|
| `UEngine::GetFirstLocalPlayerController` (27) | AUTBaseGameMode::GetCloudID, AUTBaseGameMode::PostLogin, AUTCharacter::BeginPlay, AUTCharacter::Destroyed, AUTCharacter::UTUpdateSimulatedPosition, AUTCTFFlagBase::PostInitializeComponents, UUTCTFMajorMessage::GetEmphasisText, AUTDroppedLife::PostInitializeComponents, AUTFlagRunGame::EndTeamGame, AUTFlagRunGame::PlayerWonChallenge, AUTGameMode::AddBot, AUTGameMode::EndMatch, AUTGameMode::TravelToNextMap_Implementation, UUTGameplayStatics::AssignTeamAdjustmentValue, UUTHUDWidgetAnnouncements::DrawDeathMessage, UUTHUDWidgetMessage_KillIconMessages::DrawMessage, AUTPickupInventory::InventoryTypeUpdated_Implementation, UUTPickupMessage::ResolveMessage_Implementation, AUTProjectile::BeginFakeProjectileSynch, AUTProjectile::BeginPlay, AUTProjectile::PostNetReceiveLocationAndRotation, AUTProj_Rocket::Destroyed, AUTProj_Rocket::OnRep_TargetActor, AUTRepulsorBubble::BeginPlay, AUTTeamGameMode::PlayerWonChallenge, AUTTimeDemoGameMode::ExecuteStart/StopTimeDemoCommands |
| `UWorld::GetFirstPlayerController` (11) | AUTGameMode::EndMatch, InitGame, StartMatch; AUTGameState::StopFPSCharts; (fn after UUTKillcamPlayback::GetKillcamSpectatorController, unexported); AUTMenuGameMode::OnLoadingMovieEnd; AUTPickupToken::PickedUp; AUTPlayerState::OnRepSpecialPlayer; AUTWeapon::TickZoom; UUTInputVisualizer::ShowInputAction/ShowInputAxis |
| `UEngine::GetFirstGamePlayer` (6) | UUTConsole::FakeGotoState, UUTProgressionStorage::TokensCommit, AUTWorldSettings::BeginPlay, UUTMatchmakingSingleSession::Init, UUTSearchPass::ChooseBestSession, UUTSearchPass::JoinReservedSession |
| `UGameInstance::GetFirstGamePlayer` (9) | UUTGameInstance::BeginLevelLoading, DeferredStartGameInstance, HandleDemoPlaybackFailure, HandleOpenCommand, OnMoviePlaybackFinished, OnReadTitleFileComplete; 3 unexported Slate helpers |
| `UGameplayStatics::GetPlayerController` (10) | UUTDemoNetDriver::ShouldSaveCheckpoint, UUTGameInstance::ClientTravelToSession, UUTGameplayStatics::{GetBestTime, HasTokenBeenPickedUpBefore, HowManyTokensHaveBeenPickedUpBefore, SetBestTime, TokenPickedUp, TokenRevoke, TokensCommit, TokensReset} (index 0 in all; challenge/token progression) |
| `UEngine::GetLocalPlayerFromControllerId` (#0x1221, 6) | UUTGameEngine::Browse, HandleReconnectCommand, Tick; AUTPlayerState::OnRep_UniqueId; UUTMatchmaking::GetOwningController; UUTMatchmakingSingleSession::JoinSessionInternal |
| same (#0x1328, 14) | UUTGameViewportClient handlers listed in Q1 |
| `UEngine::GetGamePlayers` (1) | AUTWorldSettings::EffectIsRelevant, which loops over all local players, so it is correct for splitscreen |
| `UGameInstance::AddLocalPlayer` (1) | **AUTPlayerController::OnRep_CastingGuide**, see below |

Reading of these callers. Inferred from function names and engine conventions; the bodies were not decompiled:
- **Cosmetic or "local-viewer" effects keyed to player 0:** AUTCharacter BeginPlay/Destroyed/UTUpdateSimulatedPosition,
  projectile fake-sync and BeginPlay, AUTWeapon::TickZoom, AUTRepulsorBubble, the pickup and kill messages,
  and AssignTeamAdjustmentValue (team-colour audio). With two players, team colouring, "is this my
  projectile" and zoom logic will be judged from player 1's perspective. Expect visual or audio
  oddities, not crashes. `AUTProjectile` fake-projectile sync only matters on net clients.
- **Match flow:** AUTGameMode::InitGame, StartMatch and EndMatch, AddBot, TravelToNextMap, plus PlayerWonChallenge
  (challenge-star awarding) and `UUTGameplayStatics` token/progression statics. These target the first PC
  for single-player progression. Progression is credited to player 1 only.

**Casting Guide precedent:** `AUTPlayerController::OnRep_CastingGuide` @ 0x1803ff4b0 is UT's own
multi-local-player feature:
```c
if (GetNetMode()==NM_Client && bCastingGuide /*+0xa10*/ && PlayerState && (LP = this->Player)) {
  while (LP->GetGameInstance()->GetNumLocalPlayers() < LP->ViewportClient->MaxSplitscreenPlayers /*6*/) {
     NewLP = NewObject<ULocalPlayer>(GEngine, GEngine->LocalPlayerClass);
     if (GameInstance->AddLocalPlayer(NewLP, /*ControllerId*/ 7) == -1) return;
     URL.LoadURLConfig("DefaultPlayer", GGameIni);
     URL.AddOption("Name=<PlayerName>_Spec%i"); URL.AddOption("CastingView=1"); URL.AddOption("SpectatorOnly=1");
     // send split join on World->NetDriver->ServerConnection (+0x38,+0x70) with the primary LP's UniqueNetId
     FUN_1804035b0(ServerConnection, URL.ToString(), PreferredUniqueNetId);
     NewLP->flags(+0x88) |= 1;   // sent-split-join flag (inferred)
  }
}
```
This proves that UT's code, renderer, HUD (`AUTHUD_CastingGuide`) and network stack handle 5-6 local
players in one process, though only as network-joined spectators.

## Q5. Login / session checks

**Answer:** UT overrides `AUTGameSession::ApproveLogin` and several `PreLogin`/`Login` methods. None
of them rejects splitscreen. The only splitscreen gate is the engine's `SplitscreenCount`
vs `MaxSplitscreensPerConnection` test, which applies only to network split-joins (the
`SplitscreenCount` URL option is added by `SendSplitJoin`). Local standalone/listen players go
through `SpawnPlayActor`, which does not use that path for the host connection.

`AUTGameSession::ApproveLogin` @ 0x1802805e0:
```c
if (!GameMode) goto base;
if (!HasOption(Options,"VersionCheck") && NetMode != NM_Standalone && !PIE) return "You must update...";
if (HasOption(Options, "CastingView")) return "";          // casting-guide splits bypass everything, including the base
bSpectator = ParseOption(Options,"SpectatorOnly") == "1";
if (UTGameMode && GameMode->bRankLocked /*+0x8d1*/ && !bSpectator &&
    !AUTPlayerState::CheckRank(GetIntOption(Options,"RankCheck",0), GameMode->RankCheck /*+0x8d4*/)) return "TOOSTRONG";
if (NetMode != NM_Standalone && !PIE && GameMode->ServerPassword.Len() > 1 /*+0x458*/ && Password != ServerPassword) return "NEEDPASS";
base: return AGameSession::ApproveLogin(Options);
```
Engine `AGameSession::ApproveLogin` @ 0x1805267c0:
```c
if (AtCapacity(GetIntOption(Options,"SpectatorOnly",0)==1)) return "Server full.";      // vtable+0x5f8
if (GetIntOption(Options,"SplitscreenCount",0) > MaxSplitscreensPerConnection /*byte +0x394*/)
   { log "ApproveLogin: A maximum of %i splitscreen players are allowed"; return "Maximum splitscreen players"; }
return "";
```
- The pak contains both `MaxSplitscreensPerConnection=4` and `=6`. Inference: the engine base is 4 and UT's game
  ini sets 6, matching MaxSplitscreenPlayers. Which value wins was not verified.
- `AUTBaseGameMode::PreLogin` @ 0x1801132c0 calls the base PreLogin (which calls ApproveLogin),
  then GameSession vtable+0x6c0 (ban/validation style), then, for a valid UniqueId, an MCP profile query.
  It does nothing splitscreen-specific. PreLogin only runs for remote connections (NMT_Login), not local LPs.
- Standalone/listen local players: `CreateLocalPlayer` -> `ULocalPlayer::SpawnPlayActor`
  (engine 0x1806537d0) -> `UWorld::SpawnPlayActor` -> `GameMode->Login`, which calls
  `GameSession->ApproveLogin`; this last step is standard UE 4.15 behaviour and was not decompiled here. In standalone the UT checks skip version and password. RankCheck
  only applies if the mode is rank-locked. Capacity (MaxPlayers) applies, and bots may need room.
  `AUTBaseGameMode::Login` (0x1801124a0), `AUTGameMode::Login` (0x180267d70), `AUTTeamGameMode::Login`
  and `AUTDMGameMode::Login` were **not decompiled**. **Uncertain:** whether they assume a single local
  human, for example by keying team or "local player" logic off `GetFirstLocalPlayerController`, as
  `AUTBaseGameMode::PostLogin` does.

## Q6. UT4UU plugin precedent (native-plugin route)

Files: `Plugins/UT4UU/UT4UU.uplugin` (VersionName 10.1.6, EngineVersion 4.15.0, by timiimit) declares three
Runtime modules: `UT4UUHelper` (LoadingPhase PreDefault), `UT4UU` (None) and `Funchook` (None).

- **UT4UUHelper** (97 KB) imports only Core plus `UWorld::GetGameViewport`. It registers a `uuhelper
  <load|unload|reload>` console command and loads, unloads or hot-reloads the `UT4UU` module through
  FModuleManager. Its version resource says `ProductVersion ++UT+Main-CL-3525109`, so it was built from the UT source
  release (CL 3525109) against the 3525360 shipped binaries.
- **UT4UU** (1.3 MB) links by name against the game's internal C++. Import counts: 128 from
  `UE4-UnrealTournament-Win64-Shipping.dll` (for example `UUTLocalPlayer::ShowDLCWarning`,
  `AUTHUD::DrawString`, `UUTProfileSettings::ApplyInputSettings`, `AUTBaseGameMode::PreLogin`,
  `SUTDialogBase` methods, `StaticClass` for many UT classes, `UUTGameViewportClient::StaticClass`),
  107 from Engine (including `UEngine::GetLocalPlayerFromControllerId`, `ULocalPlayer::GetControllerId`,
  `UGameInstance::GetGameViewportClient`, `UWorld::GetPlayerControllerIterator`), and more from Core,
  CoreUObject, Slate, SlateCore, InputCore, Json and OnlineSubsystem. It exports `InitializeModule` plus
  its own UClasses (UUULibrary, UUULocalMessage). This confirms that **a plugin can call internal
  UT/engine C++ directly** by linking against the export names; an import .lib can be generated from
  the export tables.
- **Hooking mechanism:** UT4UU imports `funchook_create/prepare/install/uninstall/destroy` from
  UE4-Funchook, plus `FWindowsPlatformProcess::GetDllHandle/GetDllExport/FreeDllHandle` and kernel32
  `GetProcAddress/GetModuleHandleW`. Its UTF-16 string table holds 59 mangled target names that are
  resolved at runtime with GetDllExport. Its source path is `...\UT4UU\Private\PatchManager\Components\HookTypeless.cpp`,
  and its log strings include `Hook %s @ 0x%p | %s (%d)` and `Unhook %s @ 0x%p`. Hook targets relevant to us
  (string evidence): `UUTLocalPlayer::ShowMenu`, `OpenDialog`, `CloseDialog`, `AreMenusOpen`, `FinalizeLogin`,
  `ShowAuth`; `AUTPlayerController::SetupInputComponent`, `UpdateWeaponGroupKeys`; `AUTHUD::DrawHUD`,
  `AHUD::DrawHUD`; `AUTBaseGameMode::Login/PreLogin`, `AUTGameMode::PreLogin/PostLogin/Logout/InitGame/
  SetMatchState/CheckBotCount`; `UUTGameViewportClient::DownloadRedirect/UpdateRedirects/...`;
  `FSceneViewport::SetMouse`; `UConsole::PostRender_*`; `UUTPlayerInput::ExecuteCustomBind`;
  `AUTCharacter::ApplyCharacterData/UpdateOutline`; `UUTGameEngine::GetMaxTickRate/IndexExpansionContent`,
  and others.
- **Verdict:** the native-plugin route is proven viable on this exact build: a UE 4.15 plugin module
  plus Funchook, resolving targets by mangled export name. **Compatibility note:** if Austin keeps
  UT4UU installed, our hooks may target the same functions (ShowMenu, SetupInputComponent, DrawHUD,
  Login/PostLogin). Double-hooking with funchook usually works, because the second hook relocates the first
  hook's `jmp`, but it needs testing. Hooking different functions avoids the question entirely.

---

## Implications for enabling splitscreen

**Probably works as-is (static evidence):**
1. Player creation and limits: `UGameInstance::CreateLocalPlayer(ControllerId, Err, true)` allows up to 6
   local players (UT's MaxSplitscreenPlayers=6). It spawns a PC via SpawnPlayActor in standalone/listen and
   sends SplitJoin as a client.
2. Layout: the engine picks Horizontal (2P) / FavorTop (3P) / Grid (4P) because `bUseSplitscreen=True` in the
   shipped ini. UT adds 5P/6P layouts. `LayoutPlayers`, `Draw` (per-player panini weapon pass) and `PostRender`
   are multi-player-aware. No forced single view was found.
3. Input routing: engine `InputKey`/`InputAxis` route by ControllerId to each LP's PC. UT's PC input overrides
   are per-PC.
4. Login: no UT code rejects extra local players. The engine split cap (`MaxSplitscreensPerConnection`) applies only
   to network split-joins.

**Must be provided, hooked or patched:**
1. **A way to add players.** `DebugCreatePlayer`/`DebugRemovePlayer`/`SSSwapControllers` are empty in shipping.
   The plugin should call `CreateLocalPlayer` itself, for example from a console command it registers, the way
   UT4UUHelper registers `uuhelper`, or from a menu or on map load. `RemoveLocalPlayer` is needed for teardown.
2. **Controller mapping.** Keyboard/mouse and pad 0 both arrive as ControllerId 0. Either set
   `bOffsetPlayerGamepadIds=True` in GameMapsSettings (KB/M = P1, pad0 = P2; this is a CDO byte at +0x5b, so it can be
   set from the plugin), or create player 2 with ControllerId 1 and let pad 1 drive it.
3. **Player 2 online/profile state.** UUTLocalPlayer logs in per ControllerId, so P2 will be "not logged in" and
   may have a null `ProfileSettings` (+0x5e0). Options: run with `-playoffline`, which sets offline flags in
   PlayerAdded; give P2 a default or cloned profile; and audit the callers of `GetProfileSettings`
   for null derefs (not yet done; highest crash risk).
4. **Menus.** `ShowMenu` and dialogs are full-viewport overlays owned per LP. Restrict menu opening to P1, or
   hook `UUTLocalPlayer::ShowMenu` and `OpenDialog` for LPs other than P1. Note that UT4UU hooks these too.
5. **Player-0-keyed game logic** (Q4 table): progression and challenge tokens, team-colour audio, projectile and
   character "local viewer" effects, and kill-feed widgets use the first local PC. These are cosmetic or single-player-progression
   issues; fix them case by case after a runtime test shows what actually misbehaves.
6. **GameMode Login/PostLogin** (`AUTBaseGameMode::PostLogin` uses the first local PC): not decompiled. Inspect
   before relying on team assignment and naming for local player 2. The URL `Name=` option can be passed via
   `SpawnPlayActor`'s URL.

**Suggested first runtime experiment:** a minimal plugin, or a UT4UU-style module, that on a console command
calls `GetGameInstance()->CreateLocalPlayer(1, Err, true)` in an offline practice match with `-playoffline`.
Expected result: the screen splits horizontally and pad 1 drives P2. Watch the log for asserts from
`GetProfileSettings` users.
