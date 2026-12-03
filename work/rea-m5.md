# REA findings for 0.0.0.12 (M5 round) — 2026-12-02

Targets: shipped `UE4-Engine-Win64-Shipping.dll` (28,195,840 bytes) and `UE4-UnrealTournament-Win64-Shipping.dll`
(CL 3525360), plus the UT source sparse checkout (`work/ut4-src`, CL 3436913) and UT4UU 10.1.6's DLLs. Disassembly of the
handful of small functions below was done with capstone over the export table (`work/rea/tools/disasm.py`, read-only;
quicker than a fresh Ghidra import of the 28 MB engine DLL, same evidence: exact instructions at the export address).

## 1. Pad Start opened UT's pause menu on the Back+Start chord (Austin's 2nd test)

- UT binds ShowMenu on **IE_Released**: `UTBasePlayerController.cpp:89`
  `InputComponent->BindAction("ShowMenu", IE_Released, this, &AUTBasePlayerController::execShowMenu);`
  and `UTProfileSettings.cpp:316` gives ShowMenu the pad key `Gamepad_Special_Right` (Start).
- `Gamepad_Special_Left` (Back) = `ShowScores` (`UTProfileSettings.cpp:320`), bound IE_Pressed -> OnShowScores and
  IE_Released -> OnHideScores (`UTPlayerController.cpp:491-492`). No other stock pad bind opens a menu. UT4UU's
  "ExtraGameBinds" hooks add keyboard binds; its log shows no pad binds.
- 0.0.0.11 swallowed the chord's Start *press* but passed its *release* -> ShowMenu fired (Austin's log 16:54:44: Start
  "pressed ... [swallowed]", "released ... owner P1" not swallowed, cursor "UT menu open" 130 ms later). Fix: a release
  follows its press (input.cpp `gSwallowedDown` / `gPassedDown`).

## 2. Main-menu draw path

- `?PostRender@UUTGameViewportClient@@UEAAXPEAVUCanvas@@@Z` @0x1802b64e0 (UT DLL): UT's override of
  `UGameViewportClient::PostRender(UCanvas*)`; engine `GameViewportClient.cpp:1293` calls `PostRender(DebugCanvasObject)`
  once per frame after the per-player HUD loop, with the whole-viewport canvas, whether or not a HUD exists. UT's override
  calls Super only when every local player has a PC (else draws "Waiting for server"). Not hooked by UT4UU (its 46 hook
  names in the game log). UTSplit hooks it, runs the original, then draws player 1's overlay **only in the menu world**
  and only when `AUTHUD::PostRender` did not already draw slot 1 that frame.
- `AHUD::DrawRect` @0x180587dd0, `AHUD::DrawText` @0x180587e80, `AHUD::DrawLine` @0x180587800, `AHUD::GetTextSize`
  @0x18059eae0: each calls `AHUD::IsCanvasValid_WarnIfNot` @0x1805a7770 (reads `[this+0x3d0]` = Canvas, warns via
  GetName(this) only when it is null) and then uses only `[this+0x3d0]` (`UCanvas::DrawItem` / `UCanvas::TextSize`).
  So the main-menu path draws through a zeroed 4 KB stand-in "HUD" block whose +0x3d0 slot (from `__PPO__Canvas`) holds
  the viewport canvas; no other HUD field is read.
- `AUTHUD::GetFontFromSizeIndex` @0x1802daa40: a switch returning a font field of `this` (e.g. size 3 -> +0x508); the
  fonts are set in AUTHUD's constructor (`UTHUD.cpp:56-59`), so the **AUTHUD class default object**
  (`AUTHUD::StaticClass()` + `UClass::GetDefaultObject(true)`) gives UT's SmallFont at the main menu.
- UCanvas ClipX/ClipY +0x30/+0x34 as before (the debug canvas is `Init(DebugCanvasSize)` = the window).

## 3. UT4UU account selection (read-only)

- UT4UU's login dialog (`SLoginDialog`, UE4-UT4UU-Win64-Shipping.dll UTF-16 strings) has a **"Toggle Default"** button
  ("Once account is set as default, you will automatically be signed into it when game boots up.") and an
  "Is Default:" field per account; with several defaults: "There are multiple default accounts. Using first one in the
  list." Also "Renew" / "Expiration Date:" (accounts expire; renew extends them).
- Storage: `Documents\UnrealTournament\Saved\UU\SensitiveInfo.bin` (AES-encrypted: the DLL imports FAES::Encrypt/
  DecryptData) and `Saved\UU\Config.ini` (`[File]` only). No ini key / command-line switch for auto-login.
- UT's own path: `UTLocalPlayer.cpp:385-394` (MCP `AutoLogin`, needs `AUTH_LOGIN=`; fails in Austin's log) and the
  remember-me path `UTLocalPlayer.cpp:1055-1058` (`LoginOnline(LastEpicIDLogin, LastEpicRememberMeToken, true, true)`,
  Engine.ini `[/Script/UnrealTournament.UTLocalPlayer]`); Austin's `LastEpicIDLogin` is empty, so it never fires.
  UT4UU hooks `UUTLocalPlayer::ShowAuth / CloseAuth / FinalizeLogin / AreMenusOpen` and logs in with its own stored
  refresh token -> exchange code.
- Decision: **no plugin auto-login** (calling the exported `LoginOnline` with an Engine.ini token would bypass UT4UU's
  account store, could race its dialog and rotate a refresh token it relies on). Austin's fix = UT4UU's own
  "Toggle Default" (STATUS checklist).

## 4. Game volume lever (0.0.0.14, capstone over the shipped DLLs, read-only)

- `FApp::VolumeMultiplier` is a Core data export (`?VolumeMultiplier@FApp@@0MA`, Core RVA 0x2d9f94); also exported:
  `Get/SetVolumeMultiplier`, `Get/SetUnfocusedVolumeMultiplier`.
- Readers (import of the data symbol): Engine `FActiveSound::UpdateWaveInstances` +0x1e5 (`movss xmm6,[VolumeMultiplier]` ...
  `mulss` into the wave volume) and UE4-XAudio2 @0x18000f677 (compares it to 0). No module other than Core writes it;
  nothing imports `SetVolumeMultiplier`.
- Writer: Core `FWindowsPlatformMisc::PumpMessages(bool)` @0x1801c60f0 (re-read 2026-12-02 for 0.0.0.16, capstone):
  `bFromMainLoop == false` -> PeekMessage loop and return, **no write**. `bFromMainLoop == true` -> pump, then
  `focus = UseVRFocus ? HasVRFocus : (GetWindowThreadProcessId(GetForegroundWindow()) == GetCurrentProcessId())`, and
  **unconditionally** `VolumeMultiplier = focus ? 1.0 : FApp::GetUnfocusedVolumeMultiplier()` (@0x1801234e0: reads the
  config value once, guarded by a static flag, then returns the data export `?UnfocusedVolumeMultiplier@FApp@@0MA`
  @0x1802f2328; ini key `[Audio] UnfocusedVolumeMultiplier`, engine default 0.0). So every main-loop pump writes it;
  nested/modal pumps with `false` do not. The 0.0.0.14 compounding came from rescaling after those non-writing calls;
  the 0.0.0.15 "written only at startup/loading" reading (headless `vol-nullrhi`) was wrong: its log only printed changes.
- Exports present in this build (all Core): `?VolumeMultiplier@FApp@@0MA`, `?UnfocusedVolumeMultiplier@FApp@@0MA`,
  `?GetVolumeMultiplier@FApp@@SAMXZ`, `?SetVolumeMultiplier@FApp@@SAXM@Z`, `?GetUnfocusedVolumeMultiplier@FApp@@SAMXZ`,
  `?SetUnfocusedVolumeMultiplier@FApp@@SAXM@Z`.
- **UTSplit lever (0.0.0.16):** never reads the value back. It writes
  `VolumeMultiplier = GameVolume/100 * (game window in front ? 1.0 : GetUnfocusedVolumeMultiplier())` from the viewport
  Tick (every frame, after that frame's pump) and after every `PumpMessages` call (hooked only for ordering: closes the
  gap between the engine's write and our Tick, and covers loading screens). "In front" = `GetForegroundWindow()` is UT's
  `UnrealWindow` or a window it owns (cursor.cpp lookup); no window yet = 1.0 (stock start value). 100 % in front = 1.0
  exactly. Plugin disabled (`Settings_Disable`, `-utsplit=0`): no hook, no write. UT's audio settings are not touched.
