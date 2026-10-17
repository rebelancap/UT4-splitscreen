# STATUS

## Current state

Investigation done (2026-10-17, R0). **Route: native in-process splitscreen
via a MonkeyPatch-style UE4 plugin DLL under `UnrealTournament\Plugins\`.**
No code yet. Evidence:

- `work/rea-ut4-splitscreen-findings.md` — Ghidra decompile of the UT and
  Engine DLLs. UT's `UUTGameViewportClient` already allows 6 local players
  with layouts for 2–6 (UT's own Casting Guide adds local players this
  way). Engine `CreateLocalPlayer` (0x1804e20a0 in the Engine DLL) is
  exported and works in standalone/listen. `DebugCreatePlayer`,
  `DebugRemovePlayer`, `SSSwapControllers` are empty stubs in this shipping
  build, so the console cannot add a player; our plugin must call
  `CreateLocalPlayer` itself. Input is routed per ControllerId by the
  engine; `bOffsetPlayerGamepadIds` moves pads so pad 0 drives player 2.
  Known risks: player 2 has no online login / possibly null profile
  settings (`UUTLocalPlayer::GetProfileSettings`, likely crash source),
  UT's Slate menus are full-screen on the shared viewport (16 call sites),
  ~40 "first player" call sites (mostly cosmetic/progression).
- `work/research-ut4-sources-and-prior-art.md` — UT4 source: the Epic
  repos 404 for our non-linked GitHub account; only public mirror is
  `JimmieKJ/unrealTournament` (Dec 2016, ~4.12). UT4UU is closed source;
  MonkeyPatch (`github.com/aldehir/UT4-MonkeyPatch`, ~100 lines, funchook
  1.1.1 bundled) is the template: resolve decorated exports by name, hook
  with funchook. No Nucleus Co-op handler exists for UT4. Offline/LAN play
  works via UT4UU's community master server.
- `docs/REFERENCE-Q3E-UX.md` — the Quake3e-splitscreen UX spec (join flow,
  profiles, pause menu, server options, master settings, layouts) with a
  UT4 transferability table.
- `work/flat-run-01/` — the live `DebugCreatePlayer` test did not reach a
  map: agent shells are session 0 (no swap chain) and UT4 shows a modal
  first-run EULA (`bFirstRun=True` in
  `Documents\UnrealTournament\Saved\Config\WindowsNoEditor\Engine.ini`).
  Moot anyway: the command is a stub.

## Last round

R0 (2026-10-17): repo bootstrapped; four agents (REA decompile, flat run,
web research, UX summary). Outcome above. Flat run blocked (see Open
questions). Nothing in the game install was modified.

## Next steps

1. **Austin:** answer the Open questions (EULA, launch permission).
2. **Spike S1 — prove a second local player renders (Opus executor).**
   Build a minimal plugin `UnrealTournament\Plugins\UTSplit\` modelled on
   MonkeyPatch: MSVC v142 x64 DLL named `UE4-UTSplit-Win64-Shipping.dll`,
   `.uplugin` with EngineVersion 4.15.0, module type Runtime. First decide
   the build shape: (a) stock UE 4.15 headers if Austin links Epic/GitHub
   (clean `IMPLEMENT_MODULE`), else (b) a plain DLL that exports the
   `InitializeModule` entry the 4.15 module loader expects (check how
   MonkeyPatch's export table looks: `work/rea/tools/pe.py`) and resolves
   `?CreateLocalPlayer@UGameInstance@@…` by name from the loaded Engine
   DLL. Register a console command `utsplit.add <n>` (via
   `IConsoleManager`/`FConsoleCommand` export or by hooking
   `UUTGameViewportClient::...Exec`) that calls
   `CreateLocalPlayer(ControllerId=1, Err, bSpawnActor=true)`, and
   `utsplit.remove`. Launch an offline practice match with `-playoffline`,
   run the command, `Shot`. Verify: 2 views, both HUDs, no crash, log clean.
   Audit `GetProfileSettings` callers for null before the run (REA).
3. **S2 — pads:** set `bOffsetPlayerGamepadIds` (ini
   `[/Script/Engine.GameViewportClient]`? verify key; else patch the
   field) so pad 1 drives player 2; confirm both players move.
4. **M1 design** (lead, after S1/S2): per-player join (hold A), profiles,
   pause menu, server options — mapped from `docs/REFERENCE-Q3E-UX.md`;
   decide how to draw per-player menus (UMG/Slate `AddViewportWidgetForPlayer`
   exists in the engine; UT's own menus stay player-1-only).
5. Headset-free checks: windowed run only; evidence via `Shot` into
   `work/`.

## Open questions

- **UT4 first-run EULA.** The game shows "Do you accept the license
  agreement at http://epic.gm/eula?" on every launch while
  `bFirstRun=True`. Accepting is Austin's call: click Yes once himself, or
  OK an agent setting `bFirstRun=False` in his Engine.ini. *Default if
  unanswered: no launches; work continues on the plugin build only.*
- **Launching into the desktop session.** Agent shells are session 0; a
  windowed test needs the got-splitscreen `schtasks /it` one-shot pattern
  (the permission layer denied it this session). Austin OKs that for this
  project, or launches test builds himself. *Default: builds are left
  installed with a checklist for Austin.*
- **Build shape.** Link Epic + GitHub for UE 4.15 headers (proper plugin,
  typed access to UT classes) vs. header-free DLL resolving exports by
  name (works today, more Ghidra work per class touched). *Default: start
  header-free for S1; revisit if class layouts get painful.*
- **Keep UT4UU installed?** It hooks `ShowMenu`, `SetupInputComponent`,
  `DrawHUD` and login — functions we may also hook (funchook chains
  should stack, untested). *Default: keep it; test with it present.*

## Live claims

- (none) — no game/agent running; game install untouched. Two extra log
  backups and two CrashReport folders were left in
  `Documents\UnrealTournament\Saved\Logs` by the aborted runs.
