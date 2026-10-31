# REA / source findings — M3 LAN (listen host + LAN client split-join), 2026-10-31

Shipped binaries: `UE4-Engine-Win64-Shipping.dll` sha256 `c6a93784…bf29` (Ghidra 12.1.4 via REA), UT game module
(export table `work/rea/ut-exports.txt`). Source: `work/ut4-src` (CL 3436913; sparse checkout extended with
`Engine/Private/{World,GameModeBase,GameMode,PlayerController,NetConnection,DataChannel,PendingNetGame,URL,GameSession,GameNetworkManager}.cpp`).

## Net mode (agreed reading for both branches)

`?GetNetMode@UWorld@@QEBA?AW4ENetMode@@XZ` (engine 0x1800a9c20) — reads `World+0x38` (NetDriver, else +0xb8 demo
driver) and returns `UNetDriver::GetNetMode`, else derives it from the URL. Values (4.15 `ENetMode`):
**0 NM_Standalone, 1 NM_DedicatedServer, 2 NM_ListenServer, 3 NM_Client**. Mask the return with `& 0xFF`
(matchopts.cpp already does). Call it with the viewport's world (`UGameViewportClient::GetWorld`). In UTSplit,
`Net_Mode()` (net.h) caches it per tick; aim assist should be allowed only for 0 (and, if wanted, 2), never 3.

## Raw offsets (Ghidra; cross-checked at startup by reflection, `net: offset ...` lines in UTSplit.log)

| Field | Offset | Where read |
|---|---|---|
| `AActor::Role` (uint8; 3 Authority, 2 AutonomousProxy) | +0x118 | `UNetConnection::HandleClientPlayer` 0x1806d9520 (`PC[0x118]=2`, `== 3` placeholder test) |
| `APlayerController::Player` | +0x3f0 | `APlayerController::OnNetCleanup` 0x1808311b0, `IsSplitscreenPlayer` 0x18082ce10 |
| `APlayerController::NetPlayerIndex` (uint8) | +0x52c | `OnActorChannelOpen` 0x180830f30 (`InBunch << NetPlayerIndex`) |
| `APlayerController::NetConnection` | +0x570 | `OnNetCleanup`, `HandleClientPlayer` |
| `UNetConnection::PlayerController` | +0x30 | `HandleClientPlayer` |
| `UNetConnection::Children` (TArray) | +0x48 / num +0x50 | `IsSplitscreenPlayer`, `OnActorChannelOpen` |
| `UNetConnection::Driver` | +0x58 | `OnActorChannelOpen` |
| `UNetConnection::OwningActor` | +0x90 | `HandleClientPlayer` |
| `UNetConnection::State` (3 = USOCK_Open) | +0x124 | `HandleClientPlayer` |
| `UChildConnection::Parent` | +0x336a8 | `IsSplitscreenPlayer` |
| `UNetDriver::ServerConnection` | +0x70 | `OnActorChannelOpen` (`Driver[0xe] == Connection`) |
| `UWorld::NetDriver` | +0x38 | `UWorld::GetNetMode` |
| vtable `HandleClientPlayer` slot | +0x268 | `OnActorChannelOpen`: `Children[i]->vtbl[0x268](PC, Connection)`; `CreateChild` is NetDriver vtbl +0x2c0 |

`UChildConnection::HandleClientPlayer` is not exported: UTSplit takes slot +0x268 from the UChildConnection CDO's vtable
after checking that the same slot of the UNetConnection CDO equals the exported `UNetConnection::HandleClientPlayer`.

## Host side (this box is NM_ListenServer)

- `UGameInstance::CreateLocalPlayer(.., bSpawnActor=true)` on a server calls `ULocalPlayer::SpawnPlayActor("")`, which
  builds the login URL from `?Name=GetNickname()` + `GetGameLoginOptions()` (empty; UT does not override it). Every
  login runs `AGameModeBase::Login -> GameSession->ApproveLogin`, and `AUTGameSession::ApproveLogin` (source and the
  shipped 0x1802805e0) returns "You must update to a the latest version…" when the options lack `VersionCheck` and the
  net mode is not standalone. So on a listen server UTSplit creates the LP with `bSpawnActor=false` and calls
  `ULocalPlayer::SpawnPlayActor("?VersionCheck=1", Err, World)` itself (`Net_ListenAddPlayer`). Standalone keeps the
  engine path.
- Match options on a listen host: `open <URL>` would drop the clients. UTSplit calls `UWorld::ServerTravel(URL?listen,
  bAbsolute=true)` (export `?ServerTravel@UWorld@@UEAA_NAEBVFString@@_N1@Z`): absolute, so no stale options (the console
  `servertravel` is relative and keeps the old `?Mutator=`/`?ForceNoBots=`), `?listen` keeps the host listening, and
  `AGameModeBase::ProcessClientTravel` sends every remote PC a `ClientTravel`.

## Client side (this box is NM_Client)

- `CreateLocalPlayer(.., true)` on a client calls `ULocalPlayer::SendSplitJoin`: URL = `[DefaultPlayer]` of Game.ini
  (UT's DefaultGame.ini: `VersionCheck=1`) + `?Name=GetNickname()`, net id = `GetPreferredUniqueNetId()`, sent as
  `NMT_JoinSplit` on `NetDriver->ServerConnection` (only when its State is open). The LP has **no PC** until the server's
  PC replicates (`APlayerController::OnActorChannelOpen` -> `Children[NetPlayerIndex-1]->HandleClientPlayer`).
- Server (`UWorld::NotifyControlMessage` NMT_JoinSplit): adds `?SplitscreenCount=Children+2`, runs
  `GameMode->PreLogin`, then `NetDriver->CreateChild(Connection)` and `SpawnPlayActor(child, .., NetPlayerIndex =
  Children.Num())`. **Any failure sends NMT_Failure on the parent connection: the whole client (P1 too) is dropped.**
  Logged as `JOINSPLIT: Join request` / `JOINSPLIT: Succeeded: <name> PlayerId: <id>` (LogNet).
- `AUTGameMode::PreLogin`: if any PlayerState in `PlayerArray` has an equal UniqueId (`FUniqueNetIdWrapper::operator==`
  treats two invalid ids as equal) it logs "Rejecting Preloging for a client already in game" and **returns with no
  error** (skipping reservations, `ApproveLogin` and `ValidatePlayer`). Otherwise `AUTGameSession::ValidatePlayer`
  refuses an invalid id with "NOTLOGGEDIN" unless the address is 127.0.0.1 or the host has `-Lan`/`-AllowEveryone`
  (UT4UU's issue #7 fix may relax this; not verified). Login still calls `ApproveLogin` (VersionCheck present, cap
  `MaxSplitscreensPerConnection=6` from UT's DefaultGame.ini).
- UT's own casting guide (`AUTPlayerController::OnRep_CastingGuide`) sends its split-joins with the **primary** LP's
  net id. UTSplit does the same: `GetPreferredUniqueNetId` is hooked only while `SendSplitJoin` runs for an extra LP and
  returns P1's id. With P1 offline (invalid id, the agent case) this is what the engine sent anyway; with P1 logged in it
  turns a NOTLOGGEDIN kick into the "already in game" path. Side effects on the host: the split players share P1's
  UniqueId (InactivePlayerArray reuse, session unregister on Logout). `-utsplit_splitid=own` restores the stock id.
- Names: the URL `?Name=` loses spaces ("Player 2" -> "Player2"), so UTSplit sends `APlayerController::ServerChangeName`
  (RPC thunk) once the child PC has replicated, and again on a profile rename. `AUTBaseGameMode::ChangeName` clamps to
  16 chars, strips invalid characters, and does not de-duplicate names (two boxes can both show "Player 2").
- StatsID: `AUTBasePlayerController::SendStatsIDToServer` sends the identity id for the PC's ControllerId; a host's
  `AUTPlayerState::ValidatePlayerName` (ticks on every non-dedicated machine) renames the player to the Epic account name
  for that StatsID. UTSplit skips it for extra players on a client.
- Server RPCs from our code on a client must use the thunks (`ServerSuicide`, `ServerSwitchTeam`, `ServerToggleWarmup`,
  `ServerRestartPlayer`); the `_Implementation` only changes the client's copy.

## Leave on a client

- `UGameInstance::RemoveLocalPlayer` only destroys the PC when it has authority; a client's PC is autonomous, so the
  engine sends **nothing** to the server ("FIXME: Notify server we want to leave"; `APlayerController::OnNetCleanup`
  comment: splitscreen players leaving without the primary are not implemented). The server keeps the child connection
  and its player; its `Children` list never shrinks, so later `NetPlayerIndex`/`SplitscreenCount` grow: after 5 split
  joins on one connection the next one fails the `> 6` cap and the whole client is kicked.
- UTSplit: the client calls `ServerMutate("utsplit.leave")` (UT RPC, stock hosts pass it to the mutator chain and ignore
  it) on the child's PC, removes its own child from `ServerConnection->Children` (nulling the child's PlayerController /
  OwningActor so its later CleanUp cannot touch the PC), then `RemoveLocalPlayer`, and clears `PC->Player`.
  A UTSplit host (`ServerMutate_Implementation` hook) does, on the next tick, what `UChildConnection::CleanUp` does
  (`APlayerController::OnNetCleanup(child)`: Logout + destroy) and removes the child from `Parent->Children` like the
  engine's failed-JoinSplit path. A stock host keeps an idle player until the next map.
- Rebinding: `UChildConnection::HandleClientPlayer` picks `LocalPlayers[NetPlayerIndex]`; in shipping a missing index
  just returns (PC unbound) and an index that is already bound steals that player's PC. The UTSplit hook rewrites
  `NetPlayerIndex` to the first local player without a replicated PC when the server's index does not fit.
- Join budget on a client: at most 5 split joins per server connection (reset on reconnect/travel, where the engine
  re-sends one per extra LP: `UNetConnection::HandleClientPlayer` loop, `UEngine::LoadMap` clears `bSentSplitJoin`).

## Found in the runs (work/m3/lan/run1..run4)

- `?BotFill=N` (and `?Bots=N`) set `GameSession->MaxPlayers` in `AUTGameMode::InitGame` (UTGameMode.cpp:317-340),
  after any `?MaxPlayers=`. Humans over the cap get "Login failed: Server full." (`AGameSession::ApproveLogin` ->
  `AtCapacity`); for a split-join that means NMT_Failure and the whole client drops (run3). UTSplit raises
  `GameSession->MaxPlayers` (reflection: `AGameModeBase::GameSession`, `AGameSession::MaxPlayers`) to 10 on a listen host.
- UT4UU hooks `AUTGameMode::PreLogin`: its log "Rejecting Preloging for a client with invalid UniqueId." appears for
  every invalid-id login and the login still succeeds (same early return as UT's "already in game" path).
- `AUTBaseGameMode::ChangeName` strips spaces (invalid name characters): `ServerChangeName("Player 2")` ends as
  "Player2" on the host; a UTSplit host's `SetPlayerName` hook restores the space for names it knows. On a stock host
  extra players show as "Player2"/"Ann" etc.
- Headless (`-nullrhi`) UT match hosts die ~3-20 s after load: "Assertion failed: RenderTarget [Canvas.cpp:260]", stack
  through `UCanvasRenderTarget2D::RepaintCanvas` (engine 0x1802f0540, via `FastUpdateResource` 0x1802dc420; render command
  0x1802cfc40 reads a null FRenderTarget). Users: the scoreboard minimap (`AUTHUD::DrawMinimap` -> `CreateMinimapTexture`)
  and the Link/Shock weapon screens (`AUTWeap_*::Tick` -> `ScreenTexture->FastUpdateResource()`). Workaround used for the
  test host: P1 `?SpectatorOnly=1`, HUD hidden (`AHUD::bShowHUD`), `?Mutator=WeaponArena` with the rocket launcher.
- `UE4-Win64-Shipping.exe ... -server` does not run a dedicated server (it creates a D3D11 device and fails in session 0).
- `-utsplit_log=` matched the engine's own `LOG=` switch (FParse substring match): renamed `-utsplit_logname=`.
- Client-side, a child PC's `NetConnection` is the PARENT (server) connection (`UChildConnection::HandleClientPlayer` is
  called with it); the child is found in `ServerConnection->Children` by `PlayerController`. Server-side it is the child.
