# UT4 splitscreen: sources, precedents, prior art (research, 2026-10-17)

Legend: **[V]** = verified this session (fetched page/API, read source, or inspected the local
install at `C:\Users\austi\Applications\PC\UnrealTournament4\UnrealTournament`); **[I]** = inferred / unverified.

## 1. UT4 source availability

- **[V]** `EpicGames/UnrealTournament` and `EpicGames/UnrealEngine` both return HTTP 404 to the
  local `gh` account (`rebelancap`), which means that account isn't Epic-linked. That fits the private,
  Epic-account-gated access model. I couldn't check whether the repo is archived or still accessible in 2026, or confirm
  a `release-next` branch, without a linked account. **[I]** Austin can link his GitHub to his Epic
  account (epicgames.com > Connections) and recheck.
- **[V]** The only public mirrors I found are `github.com/JimmieKJ/unrealTournament` (also mirrored as
  `gitee.com/bodyless/unrealTournament`). They have 2 branches: `clean-master`, whose last commit is CL 3243565
  on 2016-12-24 ("UT-Clean branch"), and `release`, whose last commit is CL 3199151 on 2016-11-15
  ("Copying //UT/Release-Next/... to //UT/Release-Live"). The README says "based on Unreal Engine version 4.12
  preview" and that the code "may only be used for Unreal Tournament submissions". The mirror includes the
  Engine tree but no Setup.bat binary dependencies. It is ~6 months older than our build CL 3525360 (4.15),
  so class layouts will differ in places.
- **[V]** I found no public 4.15-era mirror. GitHub commit search for "UT-Release-Next branch" or "UT-Clean branch"
  only returns JimmieKJ. The RaptorCS wiki mentions a community 4.20 port fork (`kb9vqf`, branch
  `ue4_20_1_update_ppc64le`), but `github.com/kb9vqf` now has 0 public repos.
- **[V]** timiimit (UT4UU-Public issue #22) says: "Dependencies are gone officially, but there exist unofficial
  mirrors of whole source+dependencies that are still available." He doesn't name them, and they may be
  on Discord only.
- **[V]** UT's shipping build is **modular**: one DLL per module (`Engine\Binaries\Win64\UE4-Engine-Win64-Shipping.dll`,
  `UnrealTournament\Binaries\Win64\UE4-UnrealTournament-Win64-Shipping.dll`, 143 files in Engine\Binaries\Win64),
  and the C++ symbols are exported with decorated names. A plugin can therefore link or `GetProcAddress` engine/game
  functions without the source.
- **[I]** Building a plugin needs 4.15 engine headers, UBT and import libs that match UT's engine branch.
  The options are: (a) the UT 4.15 tree from Epic's GitHub (needs a linked account, and the deps may be
  gone), (b) stock UE 4.15 from `EpicGames/UnrealEngine` tag `4.15.x` (also needs the link; headers
  are close to, but not exactly, UT's branch, so struct offsets need verifying), or (c) no UBT at
  all: a plain MSVC DLL that resolves exports by name and hand-declares the few layouts it touches,
  checked in Ghidra. UE 4.15 UBT only knows VS2015/2017. This machine has VS2019/2022, which are ABI-compatible
  with VS2015 (an inference), so option (c), or UBT with a toolset override, is the practical path. The
  "UnrealTournamentDev"/UT_Editor build was distributed through the Epic Games Launcher (the `-epicapp=UnrealTournamentDev` id).
  I found no current source for it.

Sources: https://github.com/JimmieKJ/unrealTournament , https://gitee.com/bodyless/unrealTournament ,
https://github.com/timiimit/UT4UU-Public/issues/22 ,
https://wiki.raptorcs.com/wiki/Software/ThirdParty/Guides/Epic/UnrealTournament4 ,
https://dev.epicgames.com/documentation/en-us/unreal-engine/downloading-source-code-in-unreal-engine

## 2. UT4UU (timiimit)

- **[V]** There is no `timiimit/UT4UU` repo (404). The public repo `timiimit/UT4UU-Public` holds only issues,
  a wiki and releases. Its README says: "Due to the nature of this plugin it could potentially be expanded upon to create
  cheats, that is why it is currently **not open-source**." The latest release is v10.1.6 (2023-03-15,
  `UT4UU-v10_1_6.zip`). No license file. There are no build instructions because the source isn't public.
- **[V]** The installer is open: `timiimit/UT4UU-Installer` (.NET 6, no license). It copies `UT4UU.uplugin` plus
  the `UT4UU`, `UT4UUHelper` and `Funchook` modules into `UnrealTournament\Plugins\UT4UU\Binaries\<Platform>`.
  It writes `Plugins\UT4UU\InstallInfo.bin`, which is the serialized installer `Options` used for uninstall/upgrade
  (`TaskCreateInstallInfoFile` → `options.Save(...)`). It also checks the game exe's SHA-256 against hardcoded
  values (Win64 Shipping `7DD13B2D…C4A7`). Optionally ("UpgradeEngineModules") it renames and replaces
  `UE4-SSL/HTTP/XMPP/HttpNetworkReplayStreaming` engine DLLs. The local install has `UE4-HTTP-Win64-Shipping.dll.uu.bak`.
- **[V]** Local `UT4UU.uplugin`: `EngineVersion 4.15.0`, `Category UnrealTournament.Mod`, `UT4UUHelper`
  module at `LoadingPhase PreDefault`, `UT4UU` module at `LoadingPhase None` (the helper loads it itself).
  Win64 and Linux.
- **[I]** Hooking is done through a bundled Funchook module, the same pattern MonkeyPatch uses (section 3).
- **[V]** Offline play works. timiimit says (issue #21): "Offline account isnt really logging you into anything, it just allows you
  to play in offline mode." Issue #7 explains that a launcher-less start has no account id, so the player's
  UniqueNetId is `invalid`, the same as bots, which broke LAN joins until UT4UU fixed it. **This matters for
  splitscreen: extra local players will also have invalid or duplicate net IDs.** The shortcut needs
  `UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal`. Without those args the startup
  "Waiting for…" step stalls for about a minute.

Sources: https://github.com/timiimit/UT4UU-Public , https://github.com/timiimit/UT4UU-Public/releases ,
https://github.com/timiimit/UT4UU-Installer (Common/OperationInstallation.cs, Helper.cs, TaskCreateInstallInfoFile.cs),
https://github.com/timiimit/UT4UU-Public/issues/7 , /issues/19 , /issues/21

## 3. MonkeyPatch (Aldehir Rojas)

- **[V]** The source is public at **https://github.com/aldehir/UT4-MonkeyPatch**. No license file. Release v1.0 is from
  2023-02-21 (`UT4-MonkeyPatch-v1.0.zip`, "extract the contents to your UT4 installation directory").
  alde.dev itself has no UT4 page. This is the minimal native-plugin template we need:
  - `MonkeyPatch.uplugin`: `EngineVersion 4.15.0`, `Category UnrealTournament.Mod`, one Runtime module,
    `WhitelistPlatforms [Win64]`.
  - `MonkeyPatch.Build.cs` uses the 4.15-era `ModuleRules(TargetInfo Target)` signature and depends on Core,
    CoreUObject, Engine and a third-party `MonkeyPatchFuncHook` module. That module is funchook 1.1.1 plus distorm, prebuilt
    as `Lib/VS2015/Win64/funchook.lib`, built with the CMake "Visual Studio 14 2015" generator.
  - `StartupModule`: gets the Engine module's filename, `GetDllHandle` →
    `GetDllExport("?GetCookedData@UNavCollision@@IEAAPEAUFByteBulkData@@VFName@@@Z")`, then
    `funchook_prepare` and `funchook_install`, and the replacement returns NULL. Symbols are resolved by decorated export name,
    with no hardcoded addresses.
  - [I] It was built with UBT against a UE/UT 4.15 tree, because the `TargetInfo` ctor and module-name mangling are standard
    UBT output (`UE4-MonkeyPatch-Win64-Shipping.dll`).
- **[V]** It is installed locally as `Plugins\MonkeyPatch\{MonkeyPatch.uplugin, Binaries\Win64\UE4-MonkeyPatch-Win64-Shipping.dll}`.
  There is no `.modules` file in its folder, and it still loads (a working precedent).

## 4. Splitscreen prior art and engine facts

- **[V] No UT4 splitscreen mod, thread or video found.** Web searches (Epic forums, Reddit, WSGF) only return
  UT3's `DebugCreatePlayer 1..3` console trick and the UT3 foxMod. UT4UU-Public has no splitscreen issue.
- **[V] UT's own code already supports splitscreen rendering.** From the mirror, `UTGameViewportClient.cpp`:
  `MaxSplitscreenPlayers = 6;` and `SplitscreenInfo.SetNum(10); // we are hijacking entries 8 and 9 for 5 and 6 players`.
  `UpdateActiveSplitscreenType()` calls Super for ≤4 players and uses custom layouts for 5–6. The shipping DLL
  exports `?UpdateActiveSplitscreenType@UUTGameViewportClient@@UEAAXXZ`, so the override is still there.
  It is used by the **Casting Guide** feature: `AUTPlayerController::OnRep_CastingGuide` adds local players
  up to `MaxSplitscreenPlayers` via `GameInstance->AddLocalPlayer(NewPlayer, 7)` and `NMT_JoinSplit`.
- **[V] Config is already on** (mirror `Config/DefaultEngine.ini` and `DefaultGame.ini`):
  `[/Script/EngineSettings.GameMapsSettings] bUseSplitscreen=True, TwoPlayerSplitscreenLayout=Horizontal,
  ThreePlayerSplitscreenLayout=FavorTop`; `[/Script/Engine.GameSession] MaxSplitscreensPerConnection=6`.
  These config strings also exist in the shipping `UE4-EngineSettings`/`UE4-Engine` DLLs. In this build `MaxSplitscreenPlayers` is
  set in the C++ constructor and is not an ini key (it isn't a reflected property: no UTF-16 name string). It is already 6.
- **[V] Console debug commands are stubbed out in shipping.** `?DebugCreatePlayer@UGameInstance@@UEAAXH@Z`,
  `?DebugRemovePlayer@UGameInstance@@UEAAXH@Z` and `?SSSwapControllers@UGameViewportClient@@UEAAXXZ` all resolve
  to the same RVA 0x787570, which is `C2 00 00` (`ret 0`). Their bodies are `#if !UE_BUILD_SHIPPING`. So typing
  `DebugCreatePlayer 1` does nothing. A plugin must call the exported
  `?CreateLocalPlayer@UGameInstance@@QEAAPEAVULocalPlayer@@HAEAVFString@@_N@Z` (ControllerId, OutError, bSpawnActor)
  itself, plus `SetDisableSplitscreenOverride`, `GetCurrentSplitscreenConfiguration`, `ULocalPlayer::SetControllerId`
  (all exported).
- **[V] Problems we can expect, from the source:** all 16 UT Slate menu sites use `GameViewport->AddViewportWidgetContent`
  (full-screen and shared). None use `AddViewportWidgetForPlayer`, so menus are first-player only. There are 40 calls to
  `GetFirstGamePlayer`/`GetFirstLocalPlayerController`. Code comments say "no splitscreen support, first player wins"
  (UTCharacter), "does not properly support splitscreen" (UTPickupWeapon, UTWeaponLocker), and "does not handle
  splitscreen" (Redeemer). There is also the invalid-UniqueNetId issue from section 2.
- **[I] UE 4.15 input mapping:** XInput pad *n* raises input with ControllerId *n*. The viewport routes it to
  the ULocalPlayer whose `ControllerId` matches. Keyboard and mouse are always ControllerId 0, which makes a keyboard player
  plus pad players awkward: pad 0 and the keyboard collide. In stock 4.15 the fix is to give local player 0 the keyboard and
  offset pad players, the "SSSwapControllers" style.

Sources: https://github.com/JimmieKJ/unrealTournament (UnrealTournament/Source/UnrealTournament/Private/UTGameViewportClient.cpp,
UTPlayerController.cpp, UTLocalPlayer.cpp; UnrealTournament/Config/DefaultEngine.ini, DefaultGame.ini),
https://www.wsgf.org/blog/blevar/2012/01/15/howto-unreal-tournament-3-4-players-split-screen-multiple-dispays ,
https://forums.unrealengine.com/t/how-do-i-remove-a-split-screen-player/285621 , local binary inspection (export table).

## 5. Nucleus Co-op

- **[V] There is no UT4 handler.** The hub API (`https://hub.splitscreen.me/api/v1/allhandlers`, 600 handlers; search
  `/api/v1/handlers/unreal`, `/tournament`, `/ut4`) lists only Unreal Tournament III: Black Edition (josivan_silva),
  Unreal Tournament (UT99, Zensuu, needs the OldUnreal patch), Unreal Tournament 2004 (Zensuu), Unreal Gold and Unreal II.
- **[I]** Problems a UT4 handler would hit: every instance needs the offline/master-server login and the
  `-epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal` args (otherwise the 1-minute stall). Instances would share
  `Documents\UnrealTournament\Saved` (Nucleus can redirect it). LAN join between instances runs into the `invalid` ID bug
  that UT4UU fixed (issue #7), so UT4UU is effectively required. Running 2–4 full UE4 instances is GPU/RAM heavy, but this
  box has an RTX 5090.

Sources: https://hub.splitscreen.me/api/v1/allhandlers , https://www.splitscreen.me/docs/games

## 6. UT4 offline play today

- **[V]** Epic shut online services for "Unreal Tournament (Alpha)" on **2023-01-24**. The game was delisted and is now
  unobtainable from Epic (GameSpot, esports.gg). The RaptorCS wiki says "The single player and LAN server functionality
  remains intact".
- **[V]** The community master server is `timiimit/UT4MasterServer` (active; pushed 2026-01-23), live at
  https://ut4.timiimit.com. You use it by appending its `Files/Engine.ini` template to the user `Engine.ini`, or through
  UT4UU's `uu settings` > Master Server Domain. Accounts are made on the site and you log in with an auth code. Without
  UT4UU, stats need a hosts-file redirect plus a custom certificate.
- **[V]** UT4UU has an "offline account" mode that "allows you to play in offline mode" (issue #21). It requires the
  Nov-2021 final game files. **[I]** "Create a match" against bots is offline or standalone and should work. Our own
  `work/flat-run-01` is the place to confirm this locally.

Sources: https://github.com/timiimit/UT4MasterServer , https://ut4.timiimit.com ,
https://gamespot.com/articles/epic-games-shutting-down-online-servers-for-rock-band-unreal-tournament-and-more/1100-6510037/ ,
https://esports.gg/news/gaming/epic-games-is-turning-off-unreal-tournament-but-theres-a-silver-lining ,
https://github.com/timiimit/UT4UU-Public/issues/21

## Recommended route

**Native plugin, MonkeyPatch-style.** Ship `UnrealTournament\Plugins\UT4Split\{UT4Split.uplugin, Binaries\Win64\UE4-UT4Split-Win64-Shipping.dll}`
with an embedded funchook. The install only adds files, which also coexists with UT4UU and MonkeyPatch.
Everything the engine needs is already present and exported. UT's viewport client handles 2–6-way layouts,
`bUseSplitscreen=True` ships enabled, and `UGameInstance::CreateLocalPlayer` is exported. Only the
`DebugCreatePlayer` convenience is stubbed, so the plugin calls `CreateLocalPlayer` directly and maps pads to ControllerIds.
The real work is UT game code: shared full-screen Slate menus, first-player assumptions, per-player profiles, and the
invalid UniqueNetId. That needs targeted hooks on exported `UUTLocalPlayer`/`AUTPlayerController`/`AUTHUD` methods,
with layouts checked in Ghidra against the 2016 mirror source.

Build options: try stock UE 4.15 headers once Austin links his Epic/GitHub account. Otherwise build a UBT-free MSVC DLL that
resolves symbols by decorated name, which is possible today with no gated downloads. A patched game DLL is
ruled out because it would modify original files. Nucleus stays as the fallback only. No handler exists, it needs UT4UU
for LAN identity, and it gives no shared-screen menus.
