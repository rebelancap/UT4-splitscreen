# STATUS

## Current state

**M1, M2 and M3 part A are on `main` (build 0.0.0.8, installed in `Plugins\UTSplit`).** The plugin is now **on by
default**: a plain launch from Austin's shortcut behaves like vanilla UT until a pad is used; hold A on a free pad in a
match to join (picker: Guest / profiles / New profile with on-screen keyboard). `-utsplit=0` turns it off for a run,
Splitscreen settings "Splitscreen: Disabled (next launch)" for good. Start opens that player's own menu in its own
view (Resume, Switch team, Controls, Profile, Splitscreen settings (P1), Match options (P1), Suicide, Leave / End
game). **M3 part A:** pad players aim with our own right-stick model (look speed 320/200 deg/s, radial inner/outer
deadzone, Linear/Standard/Dynamic/Custom curve, turn boost, zoom sensitivity, optional smoothing; UT's weapon wheel
still gets the stick), and per-player **aim assist** Off/Low/Standard (local matches only, host switch "Allow aim
assist (local games)", green/yellow "+" in the player's view and " +" after the name). The Controls page follows the
reference order; Splitscreen settings gained Menu size (0.50x-1.50x), Allow aim assist and Splitscreen
enabled/disabled. P1 on a pad (`Player 1 uses: Gamepad`) gets the aim rows too (`profiles\_p1.txt`). Everything from
M2 (match options, layouts, Controls/Buttons, profiles, leave/rejoin) is unchanged. LAN (M3 part B) is being built by
another agent on branch `m3-lan`.

**Known problem:** "GameThread timed out waiting for RenderThread after 30 s" (engine fatal) seen in M2 runs; it did
**not** occur in this round's runs (one 8-minute run, four shorter ones). Next steps 3.

## Last round

M3 part A (2026-10-31, Opus executor, on `main`): aim feel, aim assist, settings rows, on by default (0.0.0.8).

- **Code:** new `src/UTSplit/aim.cpp/.h`. The InputAxis hook hands UT a centred right stick for pad players and keeps
  the raw value; the viewport Tick applies the model every frame and calls the exported
  `APlayerController::AddYawInput/AddPitchInput` (divided by the PC's InputYawScale/InputPitchScale, UT 2 / -2).
  Per-frame because XInput only sends changed values (a held stick sends nothing). Aim assist: PlayerArray targets,
  exported `AUTPlayerController::LineOfSightTo` (real trace), `UWorld::GetNetMode` gate. New profile fields (yaw_speed,
  pitch_speed, aim_curve, aim_exponent, turn_boost, turn_boost_ms, zoom_sens, aim_smooth, deadzone_outer, aim_assist;
  out-of-range values rejected; old `look_sens` migrated to 320x/200x). New raw offsets (Ghidra): AUTHUD radial-menu
  bools +0x9c1..0x9c3 (DESIGN §1.5, `work/rea-m3-aim.md`). DESIGN §2.1, §5.3, §7, §9 updated "as built".
- **Verified by run** (`work/m3/aim/SHOTS.txt`): (a) curve sweep 180 / 101 / 190 / 101 deg/s with control rotation
  following (applied 101.25 deg, rotation +100.4); (b) boost ramp 1.13/1.25/1.38 at 250/500/750 ms (1000 ms ramp);
  (c) zoom: FOV locked to 40 -> factor 0.305, rotation +30.7 vs +100.4; (d) Standard assist on DM-ASDF: factor down to
  0.50, follow up to 8 deg/s; Low floor 0.68 seen; host switch Off -> factor exactly 1.00, no follow, "+" and name
  marker gone, Controls row "Aim assist - host: not allowed"; (e) Controls / Splitscreen settings screenshots, Menu size
  1.25x; (f) plain launch (no -utsplit switch): "default (installed = on)", keyboard W and MouseX pass through
  (logged), P1 turned by the mouse; (g) 8-minute run without a crash.
- **Not verified:** real pads (raw values, feel), the weapon-wheel pass-through, `-utsplit_aimassist=0`, "Splitscreen:
  Disabled" across a relaunch, P1-on-pad Controls page (built, not driven). All are in the checklist below.
- **Incident:** one launch was chained after an install that failed because the m3-lan agent's game was running; a
  second UT instance (with the LAN build) ran ~10 s before I killed it (only mine). It rotated `UnrealTournament.log`
  and re-created `Saved\Logs\UTSplit.log` (the LAN agent logs to UTSplit-client/-server.log). Both branches install
  into the same `Plugins\UTSplit` folder: whoever installs last is what runs (see Live claims).
- A real pad 0 on this PC sent stick motion and an A press during run3's load (00:45): either someone was holding a
  controller or a virtual pad is active. It was swallowed and the join hint showed ~10 s, as designed.

## Next steps

1. **Austin, pad pass for 0.0.0.8 (about 50 min).** Connect 2-3 pads. Launch with your normal shortcut first (no
   switches) and check the "plain launch" items; then `work\m2\integration\run1\run.cmd` with the
   `-utsplit_cmds=...`, `-utsplit_cmddelay` and `-utsplit_cmdgap` args deleted for the pad-P1 items.
   - [ ] Plain launch (no switches): UT's menu and a match with keyboard + mouse feel exactly like before; no hint until
     you touch a pad; then "Player 2: hold A to join".
   - [ ] Join: hold A ~0.7 s on a free pad -> picker -> Guest -> Player 2 joins. Third pad -> Player 3 (3 views).
   - [ ] **Aim feel (P2):** right stick turns at 320 deg/s at full tilt and 200 up/down; small tilts are fine (Standard
     curve); holding the stick at the edge speeds up to 1.5x within ~0.25 s; no drift at rest (inner deadzone 15 %),
     full speed from ~95 % tilt. Try Aim curve Linear / Dynamic / Custom (exponent row only active on Custom), Turn
     boost 1.0x / 3.0x, Turn boost ramp 0 / 1000 ms, Aim smoothing On, Invert, Look speed rows.
   - [ ] **Zoom:** with the sniper rifle zoomed, the stick turns proportionally slower (Zoom sensitivity 100 %); 50 % /
     200 % change it.
   - [ ] **Weapon wheel:** open UT's weapon wheel on P2's pad (D-pad up) -> the right stick selects in the wheel and the
     view does not turn; close it -> the stick aims again.
   - [ ] **Aim assist (P2 Controls > Aim assist Standard):** a green "+" in P2's view, "Player 2 +" on the scoreboard;
     near a visible bot the aim slows and follows a little while you move; a fast flick is not slowed; Low = yellow
     "+", weaker. Off -> marker and " +" gone. Your profile name never gets the "+".
   - [ ] P1 Splitscreen settings: Allow aim assist Off -> P2's row greyed "Aim assist - host: not allowed", "+" gone;
     On again. Menu size 0.50x / 1.50x resizes every menu and note. Splitscreen: Disabled -> next launch is vanilla
     (no hint, no join); `-utsplit=1` brings it back to switch it to Enabled.
   - [ ] P1 on a pad (`Player 1 uses: Gamepad`, next launch): P1's Start menu has Controls with the aim rows (crouch/
     FOV/buttons say "UT's own"); its aim settings survive a relaunch (`profiles\_p1.txt`).
   - [ ] Old checklist items still apply: picker/keyboard, Start menus per pad, Suicide, Switch team (TDM), Leave and
     rejoin, Profile page (Look speed rows replaced Look sensitivity), Guest defaults, layouts, Match options, Button
     bindings, Crouch toggle, P1's own UT settings unchanged after the session.
   - [ ] 10-minute DM with 2-3 players: no crash, no stuck buttons; **watch for the render-thread timeout** (freeze
     ~30 s then close): note the time and keep `Saved\Logs\UnrealTournament.log` + `UTSplit.log`.
2. **M3 part B (LAN)** is on `m3-lan` (other agent). Merging it with main: both touch `UTSplit.cpp` (startup/enable
   logic now changed for "on by default"), `input.cpp` and `players.cpp`; the LAN build must keep the aim/assist gate
   (assist is off as a client by `GetNetMode`), and `aim.cpp` must be added to its build line.
3. **Render-thread timeout** (`work/m2/t2t3/run1-hang`, `work/m2/integration/run1-hang`, `run2/watchdog.txt`): not seen
   in the five M3A runs. Next: compare plugin-free vs. installed runs of 20+ min while Austin is at the PC, and take a
   full process dump at the stall (watchdog + `rundll32 comsvcs.dll,MiniDump`). If Austin's pad passes never show it,
   treat it as an agent-launch/environment artefact.
4. Tuning after Austin's pass: assist bubble/strengths, the "+" position (it overlaps UT's small player list top right
   in a 2-player split), flick threshold (full stick at the default 320 deg/s already counts as a flick, per reference).

## Open questions

- ~~EULA~~, ~~Launching~~, ~~Source access~~: answered 2026-10-17 (see memory).
- ~~Join only with `-utsplit=1`?~~ answered by the M3 brief: **on by default** in 0.0.0.8; `-utsplit=0` / the
  "Splitscreen: Disabled" row turn it off.
- **Pad in keyboard+mouse mode:** with the plugin on, a solo player who uses a pad while "Player 1 uses" is Keyboard +
  mouse no longer drives P1 with it (the pad is held for joining and shows the hint). *Default: keep; such players set
  "Player 1 uses: Gamepad".*
- **Aim assist marker for P1:** P1 (pad) shows the "+" glyph but its scoreboard name (UT/Epic name) gets no " +".
  *Default: leave it.*
- **Keep UT4UU installed?** *Default: keep it.* No conflict so far.
- **Leave `Plugins\UTSplit` installed between rounds?** *Default: yes* (it is now active by default; uninstall with
  `scripts\install.ps1 -Uninstall`).
- **Test profiles / match sets in your Documents?** *Default: agent runs delete what they create* (done: this round's
  settings.txt removed; `_guest.txt` unchanged).
- **Map list size:** up to 63 maps per game type on the list page. *Default: leave it.*
- **Menu size / Allow aim assist rows** — built in 0.0.0.8.

## Live claims

- `Plugins\UTSplit` = 0.0.0.8 from `main` (see the commit in the final report). The m3-lan agent also installs its
  `0.0.0.8-lan` build into the same folder; check `Plugins\UTSplit\BUILD-INFO.txt` before testing.
- No game, SteamVR or scheduled task of this round is running; no settings file of this round is left in Documents.
