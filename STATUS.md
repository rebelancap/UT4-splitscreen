# STATUS

## Current state

**UT4-splitscreen 1.0.0 RELEASED 2026-12-15** (Austin's call): `https://github.com/rebelancap/UT4-splitscreen/releases/tag/v1.0.0`
(one asset: the zip, sha256 f77da53d...; Austin 2026-12-15: no setup exe / SHA file on releases, `package.ps1 -Setup` still builds the installer unshipped; repo public). Installed `Plugins\UT4-splitscreen` = 1.0.0 (BUILD-INFO
"from commit c898079"), headless load check passed (banner, hooks ok, migration line). **Dev builds are now 1.0.0.1,
1.0.0.2, ...** (program-wide rules). Content of 1.0.0 = 0.0.0.21 below. Round 9 (agent-verified, `work/m9/SHOTS.txt` runs 0-11): (1) **public name
UT4-splitscreen** everywhere a user sees it (plugin folder / descriptor / DLL `UE4-UT4-splitscreen-Win64-Shipping.dll`, a
hyphenated module name loads fine; `Saved\UT4-splitscreen\` migrated once from `Saved\UTSplit\`, old dir kept; log
`Saved\Logs\UT4-splitscreen.log`, category `LogUT4Splitscreen`; release files `UT4-splitscreen-<v>-setup.exe` / `-windows-x86_64.zip`;
install.ps1 and the setup exe remove an old `Plugins\UTSplit`); internals (`UTSplit_*`, `utsplit.*`, `-utsplit_*`,
`src/UTSplit/`) unchanged; (2) **pad loss for P2-P4**: 2 s debounce, "Controller disconnected: press any button on a free
pad", any button on a free pad (or the same pad back) reclaims via a slot-map swap; row "Lost pad: Wait / Remove after
30 s"; the slot map is now used in keyboard+mouse mode too (ids unchanged when nothing is remapped); (3) **view borders**
(Off / Thin / Thick, default Thin) along the engine's own split cells, scaled by `GetViewportSize`; (4) **F1 at UT's main
menu** opens / closes the Splitscreen page (Slate OnKeyDown/Up hooks; arrows / Enter / Esc drive it; hint says "or press
F1" with no pad); (5) **per-player HUD / character rows** on the Profile page and Guest defaults: Weapon hand (Right /
Centre / Hidden; Left has no effect in UT), HUD size, HUD opacity, Crosshair (22 stock tags) + size + colour, Character
(24 stock); written to each player's own duplicated UT profile object (+ exported `SetWeaponHand`, `ServerSetCharacter`),
UT's values remembered and restored, P1 Guest values put back around UT's saves (`user_profile_2.local` keeps UT's); (6)
**Rename...** on the Profile page (file key, `_padlast.txt` / `p1` line, in-game name; collision -> "Name 2").
0.0.0.20 and earlier features as before.

Previous (0.0.0.20): **Build 0.0.0.20** (BUILD-INFO "from commit d521f79"). Round 8, from Austin's 0.0.0.19 pad test (joining and aim assist work for him), agent-verified
(`work/m8/SHOTS.txt`, runs 1-4): (1) **aim assist level on the name**: Low " +", Standard " ++" (corner glyph yellow + /
green ++ only for P1 on "UT's own" or a LAN client); (2) **match options that apply at once**: Bot skill (every bot
re-skilled through exported `AUTBot::InitializeSkill`, per-bot character adjust kept), new **Bot skill "Mixed"** (each
bot its own random level, new bots too, survives our travels; `skill "mixed"`, URL `?Difficulty=3`), Force respawn,
Respawn wait (+ `AUTGameState::SetRespawnWaitTime`), Start with armor, Balance teams, Team damage; Map / game type /
mutators / Power-ups still restart; (3) **no "Max players" row**: cap fixed at 4 (UE 4.15 XInput reads 4 pads; `max_players`
in settings.txt ignored, `-utsplit_max` hidden); (4) the in-match Splitscreen settings "Player 1 profile" row works; (5)
**one-file installer** `build\UTSplit-<v>-setup.exe` (`src/Setup/Setup.cpp`, plugin embedded as RCDATA; finds UT4 via Epic
manifests / next to the exe / folder picker; Update / Remove; `/quiet /uninstall /dir=`) + release zip + README from
`scripts\package.ps1` (`build\UTSplit-0.0.0.20-SHA256.txt`); its dialogs are unverified (session 0). Round 7 (0.0.0.19):
Austin's 0.0.0.18 pad test, agent-verified with Slate-level synthetic input (`work/m7/SHOTS.txt`, runs 1-7): (1) **pads 2-4 reach the
game in a match** (Slate users 1-3 get focus on the game viewport at match start / when players change; any dropped Slate
pad event of ids 1-3 is refocused and resent), so the join hint, hold-A picker and the joined player's own input work
through the same path UE's XInput reader uses; a `pads: census` log line at each match start (slot / player / VID:PID /
Steam); (2) **aim assist reaches real fight distances** (range 3000 UU, bubble radius 100 UU, Standard x0.40 / follow 0.75)
and `utsplit.aimlog 1` says why there is no target; (3) **Player 1 has a profile**: Guest "Player 1" by default on a pad
(UT's own by default with keyboard+mouse), any named profile, or "UT's own (<UT name>)" = the old behaviour; the choice is a
`p1` line in `profiles\_padlast.txt`, written only on a menu pick; `_p1.txt` is migrated once to `_p1guest.txt`; (4)
**"Controls" is now "Player Settings"**, and a Guest/named P1 gets the full Player Settings + Buttons pages applied to P1's
live PlayerInput only (UT's GameActions, FOV, name and auto-switch are put back around every UT profile save); (5) the
aim-assist **" +" goes on the name** for every slot whose name is ours; the corner glyph stays only for P1 on "UT's own"
or on a LAN client. Everything from 0.0.0.18 as before. Real pads are still not verified
by an agent (agent windows are never in front; no hands on pads).

**Known problems:** "GameThread timed out waiting for RenderThread" (M2 runs only); run3 of 0.0.0.16 hung right after
"Current Audio Device ... was removed" (Next steps 3).

## Last round

2026-12-14 (8), **0.0.0.21** (rename 6492785 / af12cbe; features c4a2656+45ce740 and ec2930b..535007d merged 45ce740→ea1f08a;
review fixes 38cf1da 484760c 76d3207; border fix 3c73f22; Left-hand label 7236cfe), from Austin: "continue with the next
round on those items [gap a, b, d, g, h]", "fine to stick with 4 players for now", GitHub `rebelancap/UT4-splitscreen`
and "stick with this name for our other files too. not utsplit."

- Rename executor (main, runtime): hyphenated module loads (`-nullrhi` x3, windowed run1 with migration, Quick match,
  P1 walks); `MigrateSavedDir()` copies into `.migrating` then renames; build.ps1 fix (OriginalFilename was empty);
  Setup.exe handles old+new folders; package outputs renamed; `work/m9/launch.ps1` checks the new BUILD-INFO line and
  refuses with an old `Plugins\UTSplit` present.
- Feature executors (worktrees, compile only): pad loss (`PadLost`/`ReclaimPad`, `utsplit.xdisconnect`), borders
  (`DrawBorders` from `SplitscreenInfo` +0x60 / `ActiveSplitscreenType` +0x78), F1 (`utsplit.slatevk`), HUD rows
  (`ApplyHud`, `HudSwap` in `P1SaveSwap`, `CharTick`; `work/rea-m9-hud.md`), `Profiles_Rename`. REA MCP did not start
  for two agents ("restart the MCP client, run rea doctor"): they used `work/ut4-src`, `work/rea/ut-exports.txt`, a new
  `work/rea/tools/pak_extract.py`.
- Sonnet review (3f3fb76..ea1f08a): no crash-class bug; three small fixes applied (unassigned-P1 pad is not a free pad
  for reclaim; `gChar` reset on a new PC; `gOffCanvas` guard).
- Integration runs 4-11: all items pass (log lines + shots per item in SHOTS.txt) except **Weapon hand Left**: UT's
  `AUTWeapon::UpdateViewBob` re-centres it every frame (UT TODO), so the choice is labelled "(no effect in UT)". Bug found
  and fixed in testing: borders were drawn in the last player's view-sized canvas (3c73f22 scales by `GetViewportSize`).
  Regression run11 3 min 40 s, no fatal. Agents waited for Austin's HITMAN3 / DOOM Eternal; nothing of his touched.
- Package at 7236cfe: setup.exe 5e9db726..., zip 02830ddd... (`build\UT4-splitscreen-0.0.0.21-SHA256.txt`).

Previous round (0.0.0.20):

2026-12-14 (7), **0.0.0.20** (code 81dbafa, 3def046; docs 3f4f6b3; runs c4eb8ca; installer ce47e8b, 41bb3c4 merged 77b76f3),
from Austin's 0.0.0.19 pad test and his asks (Low/Standard indicator, "why restart", Mixed bot skill, no max-players row,
one-file install, what is missing vs the sibling mods):

- matchopts.cpp: `NowField` / `NowSkill` / `NowTeam` write the reflected AUTGameMode / AUTTeamGameMode / AUTGameState
  fields on the authority game mode of the same game type (never on a LAN client); `ScanBots` / `SetBotSkill` /
  `ApplyBotSkill` (bot `Skill` +0x4c0, `InitializeSkill` 0x180133d60, `work/rea-m8.md`); `gMixedOn` + `TickMixedBots`
  every 30 ticks; driver `utsplit.mo bots`. Originals are not stored per world (rows have no Default; Reset writes the
  class defaults). DESIGN §6.4 / §6.6 / §7.
- UTSplit.cpp `gNameMark` level, `ComposeName` `%.18s +` / `%.17s ++`, `UTSplit_SetSlotMark(Slot, Level, PS)`; aim.cpp
  passes the level; overlay glyph + / ++; settings.cpp: Max players row gone, "Player 1 profile" submenu
  (`UTSplit_OverlayPushProfile`); players.cpp cap = UTS_MAX_SLOTS, refusal "all 4 players are in".
- **Incident:** run1 launched while Austin played DOOM Eternal; UE polls XInput in the background, so his pads drove our
  run (discarded, his files restored, hashes checked). Austin: run off screen and muted. Now `work/m8/launch.ps1`
  refuses while another game runs (`-AllowOtherGame`), runs use `-WinX=-3000 -nosound`, and `-utsplit_realpads=0` drops
  real pad events in the Slate hooks (memory `ut4-agent-runs-beside-austin`).
- Evidence (run1 DM 5 bots, run2/2b TDM, run3 kbm P1 + 3 pads + refused 4th, run4 UT's own): skill lines per bot
  (Novice 4.00 -> 1.00 ..., Mixed 0/4/7/0/5/1, Godlike 7..8), "Applies now." shots, "nothing to restart" on page exit,
  "Player 1 +" -> "Player 1 ++" (shot11, scoreboard), glyph + / ++ (run4 shot06/07), "join refused (pad 3): all 4 players
  are in", "settings: max_players "4" ignored", "Player 1 profile" row / page / picker (run4 shot02-04). No fatal lines.
- Installer (worktree, compile + fake-tree test): `/quiet` install hashes equal `build\UTSplit\`, update, `/uninstall`
  leaves other plugins alone, running-game refusal, Epic manifest parse on a fake `.item`; this box's Epic data has no
  UT4 (fallback = exe folder / picker). Dialogs, run-as-admin and a launcher-installed UT4 unverified. The README's repo
  link `github.com/rebelancap/ut4-splitscreen` is a guess (no remote yet).
- Gap analysis vs Quake3e / AQtion (Explore agent, 2026-12-14) is in Next steps 2 for Austin to pick from.
- REA could not start this round ("restart the MCP client, run rea doctor"); exports were checked from
  `work/rea/ut-exports.txt` + capstone (`work/rea/tools/disasm.py`).

Previous round (0.0.0.19):

2026-12-02/03 (6), **0.0.0.19**, two parallel executors merged in c0ee33f, integration runs 5-7 to a249315. From Austin's
0.0.0.18 test (logs `work/m7/austin-test-0.0.0.18/`): P2 could not join and no join hint showed (zero `input: pad 1`
lines); aim assist Standard did nothing; P1's Profile/Controls rows said "UT's own"; "Controls" should read "Player
Settings"; the "+" belongs on the name (Q3e).

- **Branch B (worktree, b7ba156..30cd075):** P1 profile (profiles.cpp `AssignP1`/`WatchP1`/`VerifyP1`/`P1SaveSwap`,
  `UTS_PROFILE_UT`), P1 live binds (controls.cpp `ApplyP1`: table written into UT's GameActions for the one
  `ApplyInputSettings` call, then the 20 original FKeys put back; `LiveSig` re-applies when UT rebuilds the mappings;
  `Controls_P1Restore`), names for slot 1 (UTSplit.cpp `gNames[0]`, `SetP1Name`, `HookGetNickname` id 0, never on a LAN
  client), overlay rows ("Player Settings", "Profile: <name>", picker row "UT's own (<name>)", main page "Player 1
  profile"), glyph only when `!UTSplit_SlotNameOurs`. DESIGN §3.6, §5, §9.
- **Sonnet review** (c5d2a21..c0ee33f): no crash / merge fallout; 4 small items fixed in integration (ae83269 name
  cache, 5cbe8ac mark not recorded without a PlayerState, ad603ed default Guest only for a pad P1, bbf3a3a `gWatch[1].LP`
  validated against `GetFirstGamePlayer`).
- **Integration bug (7a7b2b1):** `UUTLocalPlayer::SaveProfileSettings` does `PlayerName = GetNickname()`; run5 wrote
  "Player 1 +" into `user_profile_2.local`. Now GetNickname returns UT's own name during P1's Save/SaveLocal (run6: the
  saved file keeps "rebelancap", 6 bytes differ = timestamp). New driver `utsplit.p1save`. Also `work/m7/launch.ps1`
  trigger moved to 2099 (the 23:59 trigger started a second copy of run5 at midnight; killed, ours).
- Runs 5-7 (`work/m7/SHOTS.txt`): migration line, "player 1 plays as Guest", P1 menu/Player Settings/Buttons shots, FOV 90
  applied, rebind Jump A->Y live only, switch to "UT's own (rebelancap)" and back, "Player 1 +" with no glyph vs glyph on
  UT's own, P2 "Player 2 +", census, Slate focus, P2 join via Slate, 5.5 min no fatal; run7 `-utsplit_p1=kbm` defaults to
  UT's own. Not verified: a save from UT's own Esc settings dialog (driver used the same exported function), real pads.

- **Join root cause:** in a match a pad reaches `UGameViewportClient::InputKey` only through Slate:
  `FSlateApplication::OnControllerButtonPressed(key, id)` routes to the focus path of Slate *user* `id`; UT only puts user 0
  on the game viewport, so ids 1-3 were dropped inside Slate. Every earlier "P2 joins" proof used `utsplit.hold`/`inject`
  (straight into InputKey). run1 on 0.0.0.18 reproduced it (`slatekey 1 A` -> no `input: pad 1`; `slatekey 0 X` reaches).
  Fix (input.cpp): exported `FSlateApplication::SetUserFocusToGameViewport(user, SetDirectly)` for users 1-3 on match up and
  when the local-player set changes (`Input_XTick`, new `Players_MatchUp()`); the Slate hooks (`HookSlateDown/Up/Axis` ->
  `SlateInMatch`) detect an id 1-3 event that neither reached our viewport hooks nor was handled by a widget, set that
  user's focus and resend it, last resort straight into InputKey/InputAxis. run2: hint, picker, P2 JOINED, P2 Start menu,
  P2 walks, all via Slate; run4 (`-utsplit_slatefocus=0`): the per-event fallback alone also works (pads 1 and 3).
- **Pad census** (`Input_PadCensus`, `XInputGetCapabilitiesEx` ordinal 108): one line per match start; Valve VID 28DE =
  Steam virtual pad. This box: four 8BitDo receivers (2DC8:310B/310A), slot 0 has a live, drifting pad.
- **Aim root cause:** no bug in target search / LoS / slot mapping (P1's model ran on the right pad; run1 showed w 1.00
  factor 0.45 on an 824 UU bot), but targets beyond 1500 UU were ignored and the bubble was atan(72/d) (2.7 deg at 1500),
  so most fights never qualified. Now 3000 UU / atan(100/d), Standard x0.40 / follow 0.75 (Low unchanged); aimlog reasons
  (out of range, deg off vs bubble, no LoS, flick, no pawn, menu, off). run3: assisted frames at 2754-2846 UU.
- Not exercised: the last-resort direct InputKey path (focus + retry always delivered); real pads.

Previous round (0.0.0.18):

2026-12-02 (5), **0.0.0.18** (code 49fbdbf; run6 driver 062a9fc; this STATUS), three fixes from a Sonnet review of
8a96719..061b5e1:

- UTSplit.cpp `MonitorMatch`: the match state is read first; the countdown, the ready-up fallback (`ServerToggleWarmup`)
  and the unpause/HideMenu path run only in a pre-match state (`EnteringMap` / `WaitingToStart`; without the state reader:
  not in progress and not latched). Any other state (PlayerIntro, CountdownToBegin, InProgress, WaitingPostMatch,
  MapVoteHappening, ...) latches `gCountDone` + `gWarmupFallbackDone` for that world, so a match already running at the
  first sample never gets a countdown / ready-up on its post-match screen. One countdown per world.
- input.cpp: per-pad-per-key record of the engine id a passed press went to (`gPressCid`); the id is computed after
  `HandleKey` (a claiming Start/A swaps the slot map in `AssignP1`), and repeat / release (and `Input_ReleaseToGame`) use
  the press's id.
- input.cpp `HandleAxis`: an unowned pad that `Players_ShouldSwallowPad` covers (pad mode: the slot holding id 0 while no
  pad is P1) is swallowed first and logged `[swallowed: no player]`. (The old final return already swallowed it in a
  match, so the reviewer's "sticks still drive P1" did not hold in code; now explicit and logged.)
- run6 (`work/m6/SHOTS.txt`, log only): Quick match from the main-menu page with P1 unassigned, no `-utsplit_start`:
  countdown once, InProgress; slot 0 stick swallowed; slot 2 A claimed P1 with press and release both to engine id 0;
  time limit 1 -> WaitingPostMatch -> MapVoteHappening with no countdown / warmup toggle / HideMenu afterwards. Not
  covered: the "InProgress at the very first sample" path itself (needs a fast start / travel; the post-match state gate
  is what protects it either way), and a claiming **Start** through the engine (it opens P1's menu and is swallowed, so
  it never reaches UT; A is the claim that passes through). Waited ~15 min for `totk.exe` (another agent's) to exit.

Previous round (0.0.0.17):

2026-12-02 (4), **0.0.0.17** (commits e3f867d, 72709e3, 20801cf, 5b2965e + docs/runs d5b0af4 and this STATUS), from
Austin's third test (0.0.0.16, 19:55): no pad event reached our hooks at the main menu; his pad was XInput slot 2 while
"P1 = pad 0"; host rows greyed on P2's menu; a confusing "Player 1 uses Esc" row. Mid-round addition (Austin): matches
must start without P1 pressing Enter.

- input.cpp: `Input_XTick` polls XInput 0..3 every frame; at the main menu its edges / left stick feed the same handler
  as the hooks (real pads only while UT is the foreground window; synthetic `utsplit.xkey/xaxis/xclear/xstate` always);
  in a match synthetic XInput goes through the engine path (`utsplit.injectaxis` too). Slate gate = hooks on the exported
  `FSlateApplication::OnControllerButtonPressed/Released/OnControllerAnalog` (`this` = app + 0xB8, DESIGN §1.5);
  `utsplit.slatekey` drives it. Hook remap: pad keys go to the engine as `Players_EngineControllerId(slot)`.
- players.cpp: slot map (`gCidOfSlot`), P1 claim on Start/A, release on disconnect, settings row "Player 1 pad" (First to
  press Start | Controller 1..4, `p1_pad`), `-utsplit_p1pad=`; hints "Press Start to play as Player 1"; host = P1 with a
  pad, else lowest joined pad player. cursor.cpp reads P1's slot. overlay: host rows hidden, Game menu row dropped, main
  page footer "Player 1: controller N".
- UTSplit.cpp: auto-start default for standalone / listen host (`auto_start`, `-utsplit_start=0` off, `=1` immediate).
- Runs `work/m6/run1..run5` (logs + pngs local): run1 slot 2 claims P1 at the menu, page/nav/B/Slate gate, Quick match,
  P1 menu with host rows, P2 (slot 0) menu without, settings row shot; run2 slot-0-first regression + P1 walks; run3 no
  start switch: countdown 5..1, ready-up, InProgress with no keyboard, slot-2 stick walks P1, ~3.4 min no fatal; run4
  `-utsplit_start=0`: WaitingToStart + paused for 90 s; run5 keyboard W walks P1. Waited for totk.exe (another agent's,
  session 0) about 40 min in total.

## Next steps

0. **Austin, pad pass for 0.0.0.21 (about 30 min).** Keep `Saved\Logs\UT4-splitscreen.log` + `UnrealTournament.log`.
   - [ ] First launch: the log starts with `migrated Saved\UTSplit -> Saved\UT4-splitscreen`; your settings, Player 1 Guest
     and match options are as before. `Plugins` holds `UT4-splitscreen` only (no `UTSplit`).
   - [ ] **Pad loss:** with P2 in, pull P2's pad (or power it off). After ~2 s P2's view says "Controller disconnected:
     press any button on a free pad". Press a button on a spare pad or the same pad: P2 plays again, no join, no menu.
     Then Splitscreen settings > Lost pad > "Remove after 30 s": pull again, P2 leaves after 30 s.
   - [ ] **View borders:** thin dark lines between views with 2, 3 and 4 players; Thick and Off rows work.
   - [ ] **F1** at the main menu with no pad opens / closes the Splitscreen page; arrows, Enter, Esc drive it.
   - [ ] **P2 Profile page:** HUD size, HUD opacity, Crosshair (+ size, colour), Character, Weapon hand Centre / Hidden
     change only P2's view and survive a map change. Left is labelled "(no effect in UT)".
   - [ ] **Rename...** a named profile: name changes in game and on the scoreboard; `_padlast.txt` follows.
   - [ ] Optional: `build\UT4-splitscreen-0.0.0.21-setup.exe` Update / Remove dialog texts; SmartScreen warning?
   - [ ] REA: restart the MCP client (or `rea doctor`) so agents can use Ghidra again.
   - [ ] GitHub: the repo `rebelancap/UT4-splitscreen` is private with `main` pushed; make it public when you like. A
     release (number + timing) is your call; `package.ps1` builds the assets.

0a. **Austin, pad pass for 0.0.0.20 (about 20 min, still open where not covered above).** Keep the logs.
   - [ ] **Installer:** run `build\UTSplit-0.0.0.20-setup.exe` once (it should find your UT4 folder next to nothing on this
     box, so it asks for the folder: pick `...\UnrealTournament4\UnrealTournament`), expect "UTSplit 0.0.0.20 installed to
     ...". Run it again: Update / Remove / Cancel prompt. Does SmartScreen complain? (unsigned)
   - [ ] Aim assist Low: name "Player 1 +"; Standard: "Player 1 ++". On "UT's own": yellow + / green ++ in the corner.
   - [ ] In a running match, Match options -> Bot skill: "Applies now." and the bots change (UT scoreboard SKILL column).
     Mixed: different SKILL per bot, new bots too, stays after Restart match.
   - [ ] Force respawn / Respawn wait / Start with armor (next spawn) / in TDM Balance teams, Team damage: "Applies now.";
     leaving the page does not restart.
   - [ ] Splitscreen settings: no "Max players" row; four pads play, no fifth.
   - [ ] Pause menu -> Splitscreen settings -> "Player 1 profile" opens the picker (Guest / profiles / UT's own).
   - [ ] Pick from the gap list (item 2) what to build next.

0b. **Austin, 2-pad pass for 0.0.0.19 (done 2026-12-14: joining + aim assist work; keep the rest).**
   - [ ] Pad A: Start at the main menu -> Player 1, Quick match, match auto-starts.
   - [ ] **Pad B (second pad): move its stick or press a button in the match -> "Player 2: hold A to join" at the bottom;
     hold A ~1 s -> "Player 2 - who's playing?" picker; A -> Player 2 joins (split screen).** Then pad B moves/aims P2, its
     Start opens the "Player 2" menu, Back+Start held 2 s leaves.
   - [ ] If pad B does nothing: send the logs. Look for `pads: census (match start)` (how many slots, VID 28DE = Steam's
     virtual pad) and `slate: pad 1 ...` lines.
   - [ ] **Player 1 profile:** your in-game name is "Player 1" (or "Player 1 +": your assist is Standard); Start menu shows
     "Player Settings" (full page: crouch, FOV, auto switch, deadzones, Button bindings) and "Profile: Player 1". Profile ->
     Switch -> "UT's own (rebelancap)" brings back your Epic name, binds and FOV; Guest comes back the same way.
   - [ ] After a session played as Guest, UT's own menus still show "rebelancap" (and next launch). Optional: change a UT
     setting from Esc while Guest; the name must still be rebelancap next launch.
   - [ ] **Aim assist:** P1 Player Settings -> Aim assist Standard ("+" after your name, no corner glyph). Fight bots at normal range
     with small right-stick movements: the view should slow over an enemy and drag along with a strafing enemy. Too strong /
     too weak? Say which. Optional: console `utsplit.aimlog 1` logs the assist per frame and "no target: <why>"
     (`utsplit.aimlog 0` turns it off; it is chatty).
   - [ ] Carried over: item 1 below where not yet done.

2. **Gap list vs Quake3e / AQtion (2026-12-14). Built in 0.0.0.21: a, b, d, g, h. Remaining for Austin to pick:**
   a. Per-player crosshair / HUD size / weapon hand / character for P2-P4 (they get a copy of P1's UT profile and cannot
      change it; levers in DESIGN §3.4: `ServerSetCharacter`, `ServerReceiveHat/Eyewear`, `HUDWidgetScaleOverride`,
      profile crosshair/hand fields). Medium.
   b. Pad loss for P2-P4: any button on a free pad takes the slot back (Q3e §1.4) or a 30 s grace then drop (AQtion);
      today only P1 recovers. Medium (`UEngine::SwapControllerId`, DESIGN §2.3).
   c. Spectate row (greyed "coming soon") and join-team rows for spectators. Small-medium.
   d. "Rename..." on the Profile page (keyboard widget exists). Small.
   e. Map thumbnail beside Change map (`UUTLevelSummary` Screenshot; needs texture draw). Medium.
   f. Pad keyboard into UT's own text fields (server browser, chat). Medium.
   g. Thin borders between views (AQtion `cl_splitBorder`). Small.
   h. Keyboard key opens the Splitscreen page at the main menu with no pad. Small.
   i. Next map row; faster hold-to-scroll (AQtion 400/120/60 ms). Small, optional.
   Deliberate differences, not gaps: Back+Start opens the menu at once; join button list omits Back/Start; cap 4 (XInput).

3. **Austin, pad pass for 0.0.0.17 (about 45 min).** Prefer a plain shortcut: `UE4-Win64-Shipping.exe UnrealTournament
   -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal` (optional `-playoffline`), not Steam with Steam Input: Steam's
   virtual controller takes an XInput slot and shifts the real pads. With 0.0.0.17 that is harmless either way (Player 1
   = whichever pad presses first), but a plain launch avoids a phantom pad. Keep `Saved\Logs\UTSplit.log` +
   `UnrealTournament.log` if anything is off.
   - [ ] **Press Start on YOUR pad first at the main menu: it becomes Player 1 and the Splitscreen page opens** (note /
     footer "Player 1: controller N"). Before that the bottom hint says "Press Start to play as Player 1".
   - [ ] On the page: d-pad and left stick move the selection (hold = repeat), A selects, B closes, Start reopens. **UT's
     menu behind it must not react** (no UT button activated by your A/B). Tell us if it does (log lines `slate:`).
   - [ ] **Quick match** from the page: a random small map; **the match starts by itself after "Match starts in 5..."**;
     nobody presses Enter. Same for UT's own "Start LAN match" and for Start match / Match options restarts.
   - [ ] In the match: your pad moves/aims Player 1; Start -> "Player 1" with Quick match, Match options, Splitscreen
     settings; keyboard + mouse still drive Player 1.
   - [ ] A second pad: hold A -> picker -> Player 2; its Start menu shows **no** Quick match / Match options / Splitscreen
     settings rows.
   - [ ] P1's menu has no "Game menu ... Player 1 uses Esc" row any more.
   - [ ] Pad cursor in UT's own menus follows your pad (right stick, A click), not slot 0.
   - [ ] Splitscreen settings: "Auto-start match" (5 s / 10 s / Off) and "Player 1 pad" (First to press Start / Controller
     1-4) rows exist; Game volume still 50 % and steady (0.0.0.16 items: volume, alt-tab).
   - [ ] Carried over: UT4UU "Toggle Default" login; Back+Start = your menu; P2 leave by holding Back+Start 2 s; Start
     hints; look up/down + Invert, RB/LB weapons, aim feel, LAN two-PC pass (0.0.0.11 list in `aa7c7a9:STATUS.md`).
4. **If the page still does not open with a real pad:** read `UTSplit.log` for `xinput: game window ... not in front`
   (the poll ignores real pads when UT is not the foreground window), `xinput: slot N connected`, and `slate:` lines.
5. **Render-thread timeout** (`work/m2/t2t3/run1-hang`, `work/m2/integration/run1-hang`, `run2/watchdog.txt`): compare
   plugin-free vs. installed runs of 20+ min, full process dump at a stall (watchdog + `rundll32 comsvcs.dll,MiniDump`).
   If Austin's passes never show it, treat it as an agent-launch artefact. Also run3's hang right after "Current Audio
   Device ... was removed" (`work/m5/run3/UnrealTournament.log`, 18:29:09; totk.exe restarted then): engine device-loss
   path; check whether a plugin-free UT also hangs when the default audio device disappears.
6. Optional agent re-runs, only when Austin is away (no game running, desktop idle): (a) pad cursor with emit on
   (`-utsplit_cursor=log` removed; `utsplit.cursortest`, `utsplit.cursorbtn a` on a main-menu button, a click with the
   cursor parked outside the client rect -> "click skipped"); retry `-utsplit_cursor=post` if SendInput does not reach
   Slate. (b) LAN pair (`work/m3/lan/launch.ps1`) for the net.cpp review fixes. (c) a TDM match with Mercy Default, and
   a match started from UT's own menu after `disconnect` (extras vanilla).
7. Tuning after Austin's pass: assist bubble/strengths, the "+" position, flick threshold, cursor speed.

## Open questions

- **Real pads at the main menu only while UT is the foreground window** (0.0.0.17 poll). *Default: keep (protects agent
  runs and other games); `xinput: game window ...` is logged.*
- **First press = A or Start** claims Player 1 (A also does its normal action). *Default: keep both; drop A if Austin's
  first A press triggers something unwanted.*
- **"First to press" keeps the current Player 1 pad until it disconnects** (choosing it in settings does not release it).
  *Default: keep.*
- **Force feedback** still follows the engine id (P1's rumble goes to the slot that was id 0, e.g. Steam's virtual pad).
  *Default: not addressed until Austin notices.*
- **Auto-start 5 s default for every hosted match** (also UT's own "Start LAN match", where remote players may still be
  joining). *Default: 5 s; Austin can pick 10 s or Off.*
- ~~EULA~~, ~~Launching~~, ~~Source access~~: answered 2026-10-17 (see memory).
- ~~Join only with `-utsplit=1`?~~ answered: **on by default** since 0.0.0.8.
- ~~Player 1 input default~~: **decided 2026-11-13: Gamepad.** A settings.txt without `settings_version "2"` saying
  "kbm" is migrated once. *Default: keep; a keyboard-only player switches back in Splitscreen settings.*
- ~~Austin's settings.txt~~: migrated to "Player 1 uses: Gamepad" on his 2026-12-02 launch (log).
- **Pads in the background:** UT reads XInput pads even when not in front (a UT behind Sifu reacted to its input).
  *Default: stock UE behaviour; agent runs only while no other game runs.*
- **Pad cursor input method:** SendInput absolute moves, foreground only; unverified that Slate reacts. *Default:
  SendInput; switch to `post` if Austin's check fails and post works.*
- **Pad A also clicks in UT's menus** (Slate may also treat A as accept: double action). *Default: keep A = click; drop A
  if Austin sees double activations.*
- **Clicks outside the client area** (0.0.0.11): skipped (logged), not clamped into the window. *Default: skip.*
- **Shoulders for a custom UT layout:** only UT's stock LB-next pair is swapped. *Default: keep.*
- **Pad in keyboard+mouse mode:** that pad is held for joining, not P1. *Default: keep.*
- **Extras lifetime** (0.0.0.11): the plugin-held rows stay in force across our travels and UT's own map changes and stop
  at the main menu; a plain launch is vanilla until the page / a quick match / `-utsplit_map=last`. *Default: keep.*
- **Player speed vs. UT's speed boosts:** while not 100 % it overrides UT's own boosts. *Default: keep.*
- **Map size groups:** most community maps set no player counts -> "Other". *Default: keep; Austin may name maps.*
- **Aim assist marker for P1:** "+" glyph but no " +" after the UT/Epic name. *Default: leave it.*
- **LAN split-join net id:** extra players use P1's net id. *Default: keep; `-utsplit_splitid=own` restores stock.*
- **LAN host player cap:** raised to at least 10. *Default: keep.*
- **Online servers:** nothing changed for Epic/online/hub play; a community-server try is in Austin's list. *Default:
  LAN/listen only until Austin decides.*
- **Join at the main menu** (pick players before the match): *Default: no* — reference §1.1 needs P1 in a game; the
  main menu shows a hint instead.
- **Auto-login by the plugin:** *Default: off / not built* — UT4UU's own "Toggle Default" covers it.
- **Our main-menu panel vs. UT's Slate menu:** agent shots show our panel on top, UT's tiles faintly through it.
  *Default: keep; hide UT's menu while ours is open (`UUTLocalPlayer::HideMenu`) only if Austin finds it too busy.*
- **Game volume default 50 %** of UT's own loudness, host-wide (not per player; one audio output). *Default: keep; it
  also scales the engine's quieter background volume.*
- **Game volume "in front" test** (0.0.0.16): UT's game window or a window it owns is the foreground window (the engine
  itself checks "any window of the UT process"). *Default: keep; same result in practice.*
- **Pads at the main menu:** any pad opens player 1's page (pad mode: the first press also claims P1). *Default: keep.*
- **Keep UT4UU installed?** *Default: keep* (we only call AreMenusOpen; UT4UU hooks it).
- **Leave `Plugins\UTSplit` installed between rounds?** *Default: yes* (`scripts\install.ps1 -Uninstall` removes it).
- **Map list size:** up to 63 maps per game type on the list page. *Default: leave it.*

## Live claims

- `Plugins\UT4-splitscreen` = **1.0.0** (BUILD-INFO "from commit c898079"; dll sha256 7c5dbbd5...). Release zip in `build\` and on GitHub (v1.0.0, single asset). Nothing running (headless check instance stopped, no CrashReportClient).
- `Documents\UnrealTournament\Saved\UT4-splitscreen` now EXISTS (created by the 1.0.0 headless check's migration: 5 files
  copied from `Saved\UTSplit`, which is untouched). `Saved\Logs\UT4-splitscreen.log` is from that check.
- Remote `origin` = `https://github.com/rebelancap/UT4-splitscreen` (public), `main` pushed.
- **Agent coordination rule:** only one agent may install or launch the game at a time; use `work/m9/launch.ps1`
  (refuses while another game runs, off screen, muted) with `-utsplit_realpads=0`.
