# Reference: Quake3e-splitscreen user-facing design (engine-neutral)

Source: `C:\Users\austi\dev\Quake3e-splitscreen` (finished). Read: README.md,
docs/SPLITSCREEN-DESIGN.md sections 3.2, 12-21, and the shipped code
(`code/client/cl_splitmenu.c`, `cl_splitprofile.c`, `cl_splitsrv.c`,
`in_gamepad.c`, `cl_splitscreen.c`, `cl_aimassist.c`). Defaults below are
quoted from `Cvar_Get(...)` calls in code. **Where the design doc and the code
disagree, the code wins; each such place is marked `[DOC != CODE]`.**
Strings in "quotes" are the exact on-screen labels. Engine-specific vs.
generic tagging is in section 8.

Product shape: the main exe IS the game (no launcher). Fully usable with a
pad from first launch. No pre-launch config of player count, windows or
devices. Up to 8 local players (`cl_splitMaxPlayers`, default 8, range 1..8).

---------------------------------------------------------------------------
## 1. Player join flow

### 1.1 Joining
- Extra players join **in game**, not from the main menu (Together mode).
  Join needs: player 1 (P1) in an active game (own listen server or a remote
  server), not a demo. Otherwise the log says "join needs player 1 in a game".
- Join gesture: **hold A** on an unjoined pad for `cl_splitJoinHold` =
  **700 ms** (range 0..5000; 0 = a press joins). The join button is
  configurable (`cl_splitJoinButton` default `PAD_A`; choices A, B, X, Y, LB,
  RB, Back, Start). Host page "Join by" choices: Press, Hold 0.3 s, 0.5 s,
  0.7 s, 1 s, 1.5 s. Button labels follow pad type (Xbox / PlayStation /
  Nintendo).
- A button already held when something else happened never joins (a
  `joinDone` latch); releasing resets it.
- A new player takes the **lowest free slot number**. Slots are sparse and
  never renumber (P2 leaves: P1, P3, P4 stay; the next joiner becomes P2).
- On join the slot is reserved and its cell shows the **profile picker**
  ("Player N - who's playing?", sec 2.5). The player does NOT connect until a
  profile is chosen. **B / Start / unplugging at the picker's top level
  cancels the join** ("join cancelled"): the held slot is dropped and no
  other view restarts (a held slot gets no live cell; the picker is drawn
  where the cell will be, and the layout changes once, at connect).
- The picker pre-highlights the profile last used with this physical pad
  (by pad GUID, `profiles/_padlast.cfg`), else "Guest". Returning players join
  with hold-A, then A.
- Max players reached: no join, no hint.
- Remote (not-ours) servers may refuse the join (per-address cap etc.): a
  note appears at the top of P1's view (longer-lived for a refusal) and the
  join hint is suppressed while it shows. The hint gets a second yellow line
  "online servers may limit extra players".

### 1.2 Join hint (never permanent) `cl_splitJoinHint`, default **1**
- `0` "Off".
- `1` "When a pad is used": shown only for an unjoined, non-duplicate pad that
  produced **real input in the last 10 s** (idle virtual pads and receivers
  that report a pad nobody holds never trigger it).
  Text: "Player N: hold A to join" ("press" when hold = 0). If a joined player
  lost its pad, the text is "Player N: press any button" (auto-heal).
- `2` "10 s at start": "Press A on a controller to join" for 10 s after each
  level start, nothing else.
- Placement: centered in an **empty cell** if the layout has one, else
  bottom-right corner; small console font on a 60 % black plate.
- Drawn only in P1's context, not in demos.
- **First-launch hint** (`cl_splitSeenHint`, default 0, archived): at the
  main menu with a pad connected, "Start a game first, then friends hold A to
  join" (verb and button follow current settings) until the first game
  becomes active, which sets it to 1 for good. Hidden if the hint is Off.
- The host Splitscreen page always shows static lines: "Join: hold A (0.7 s)",
  "Leave: hold Back+Start (2 s)", "Menu: Start".

### 1.3 Player 1 input device `cl_splitP1Input`, default **pad**
- `pad` ("Gamepad"): the first pad to press **any button** becomes P1 (the
  join button is not required while P1 has no pad). Keyboard/mouse still
  drive console and full-screen menus and still work as extra P1 game input.
- `kbm` ("Keyboard + mouse"): P1 is keyboard/mouse with plain upstream config
  and no profile unless one is picked; the first pad to join becomes P2. The
  pause page hides P1's "Profile" row while P1 is kbm with no profile.
- Keyboard Esc still opens P1's native game menu.

### 1.4 Pad assignment / ownership
- Each physical pad has a key (GUID plus a hash of the device path where
  available). A pad belongs to at most one player.
- **Auto-heal:** a player without a pad (unplugged; or P1 in `pad` mode
  before any pad) is re-assigned to **any button press** of any unowned pad,
  lowest slot first, before the join gesture is considered.
- **Duplicate listings** of one physical pad (some receivers list one device
  twice) are detected (same path key, or mirrored identical input) and
  ignored for join, hint and heal.
- A pad press during a cinematic skips it and is consumed (no join, no bind).
- A replugged owned pad returns to its player.

### 1.5 Leaving mid-game
- **Hold Back+Start** for `cl_splitLeaveHold` = **2000 ms** (range
  250..10000), or pause menu "Leave game". Effect: that one player
  disconnects (the server sees an ordinary leave), the view and slot are freed,
  the layout is recomputed. Others keep playing.
- Leave confirm page "Player N: leave the game?", text "The others keep
  playing.", rows "Cancel", "Leave game".
- `[DOC != CODE]` Design 12.1 says P1's exit ends the session. In code
  **Back+Start on P1 only releases P1's pad** (log "released from P1 (P1 is
  the host; end the game from its menu)"); the session continues and a pad
  can auto-heal into P1. Ending the session is only the pause row "End game"
  (P1 only): page "End the game?", text "Everyone leaves; back to the main
  menu.", rows "Cancel", "End game for everyone".
- Independent mode (experimental, one window per player): leaving closes that
  window. See sec 8.

---------------------------------------------------------------------------
## 2. Profiles

Principle: settings follow the **person**, not the player number. Nothing
per-slot is archived.

### 2.1 Kinds
- **Guest** (design called it "Default"): name "Player N". Any number of
  guests at once. Settings are an in-memory copy of the **Guest defaults** and
  vanish when the player leaves or the game quits. P1 can be a Guest.
- **Named profile:** changes are saved automatically, debounced **1000 ms**
  after the first change. The name doubles as the in-game player name.
- **None** (P1 kbm only): plain engine config, upstream behaviour.
- A profile in use by another player is greyed in the picker as "Name (player
  N)"; own is "Name (you)". Max 64 profiles. A new profile starts from the
  Guest defaults.

### 2.2 Fields
Shared across games (`profiles/<key>.cfg`): `name` plus 16 feel settings
(out-of-range values are rejected on load, current value kept):

| Setting | Default | Valid | Menu row (UI range) |
|---|---|---|---|
| joy_yawSpeed | 320 deg/s | 10..1000 | Look speed horizontal (60..900, step 20) |
| joy_pitchSpeed | 200 deg/s | 10..1000 | Look speed vertical (40..600, step 20) |
| joy_invertPitch | 0 | 0/1 | Invert look up/down (Off/On) |
| joy_aimCurve | standard | linear/standard/dynamic/custom | Aim curve |
| joy_aimExponent | 2 | 0.5..4 | Custom curve exponent (greyed unless Custom) |
| joy_turnBoost | 1.5 | 1..3 | Turn boost (full stick), "1.5x" |
| joy_turnBoostTime | 250 ms | 0..2000 | Turn boost ramp (0..1000, step 50) |
| joy_zoomSens | 1 (100%) | 0.25..2 | Zoom sensitivity (25..200%, step 5) |
| joy_aimSmooth | 0 | 0/1 | Aim smoothing (Off/On) |
| joy_deadzone | 0.15 | 0..0.9 | Inner deadzone (0..50%) |
| joy_deadzoneOuter | 0.95 | 0.1..1 | Outer deadzone (50..100%) |
| joy_walkThreshold | 0.5 | 0..1 | (no row) |
| joy_alwaysRun | 1 | 0/1 | Movement: "Always run" / "Walk (L3 runs)" |
| joy_aimAssist | 0 (Off) | 0..2 | Aim assist Off/Low/Standard |
| joy_fov | 90 | 80..130 | Field of view (step 5) |
| joy_cursorSpeed | 1 (100%) | 0.5..2 | Cursor speed (50..200%) |

Per game (`<game>/profiles/<key>.cfg`): the pad **bind table** (`bind
<PAD_KEY> "<command>"`), the **hold/toggle** choice for crouch and sprint
(`toggle crouch "1"`, `toggle sprint "1"`; per-game default: baseq3 hold,
Urban Terror toggle), and **player settings = userinfo** (model, skin,
colours, mod gear, ...) as `userinfo <key> "<value>"`, only those differing
from the game default. Not saved: name, cl_guid, anything that is also
serverinfo (shared). The Profile page also has "Handicap" (None, 95, 90 ...
5, userinfo). The model is picked via "Change player model", which opens the
game's own model page in that player's cell (disabled outside a game).

Not built although in design 12.2: a vibration option.

### 2.3 Storage
- Shared: `<homepath>/profiles/<key>.cfg`.
- Per game: `<homepath>/<game>/profiles/<key>.cfg`.
- Guest defaults: `profiles/_guest.cfg` (feel) and
  `<game>/profiles/_guest.cfg` (binds, toggles); fallback = the game's factory
  pad data (`<game>/default_pad.cfg`, else an engine built-in per-game table,
  else the baseq3 set).
- Pad memory: `profiles/_padlast.cfg`, lines `pad "<guid>" "<profile key>"`.
- Safety copy `profiles/_p1q3config.cfg` of P1's own identity while P1 plays
  as a profile (crash safety).
- Format: plain text, `keyword "value"` per line, `//` comment header.
  Tolerant reader: unknown/invalid lines ignored with one warning per file,
  defaults kept, a bad file cannot abort a load. Max file 64 KB, line 512.
- `<key>` = sanitised name, lower case, spaces to `_` (names differing only in
  case are one profile).
- Name rules: letters, digits, space, `_`, `-`; colour codes dropped; single
  spaces; no leading/trailing separators; max **20** chars; reserved: "guest"
  and Windows device names (con, nul, aux, prn, com1-9, lpt1-9).
- Never-edited earlier built-in bind layouts auto-upgrade to the current
  built-in layout on load; edited tables are kept.

### 2.4 Guest defaults (host-editable)
Host page row "Guest defaults (controls, buttons)" opens the same Controls and
Buttons pages (title "Guest defaults - Controls") on the template every new
Guest and new profile copies. Affects only players who join afterwards; a
guest's own in-session edits still vanish. Aim assist stays editable there.

### 2.5 Selection UI
- **At join** ("Player N - who's playing?") and later via pause menu >
  Profile > "Switch profile" ("Player N - switch profile"). Rows in order:
  1. "Guest" ("Guest (you)" when current, outside join)
  2. each saved profile (own "(you)", in use "(player N)" greyed)
  3. "New profile..." -> keyboard titled "New profile: your name" (empty
     start). Duplicate: note "<name> exists: pick it or another name"; empty:
     "Type a name (letters, digits, - _)".
- Switching saves the old profile first; a new profile starts from the Guest
  defaults.
- **Profile page** ("Player N - Profile"), first a text line: "Playing as
  Guest: changes last until you leave." / "Playing as <name>: changes are
  saved." / "Playing without a profile (q3config)." Rows in order: "Switch
  profile"; "Rename..." (named only, keyboard "Rename profile"); "Keep my
  settings as a profile..." (Guest) or "Save as new profile..." (named);
  "Delete a profile..."; "Change player model"; "Handicap".
- **Delete:** list (own "(you)", others' in-use greyed), then page "Delete
  <name>?" / "Its saved settings are gone for good." / (own profile) "You go
  on as a Guest." with rows "Cancel", "Delete".
- **On-screen keyboard** (engine-drawn grid in the player's cell; a reusable
  per-player text-entry widget): 5 rows x 10 columns:
  `1234567890 / qwertyuiop / asdfghjkl- / zxcvbnm_ + DEL / SHIFT, SPACE, DONE`
  (DEL spans 2 columns; SHIFT 3, SPACE 4, DONE 3). D-pad/left stick moves
  (wraps, repeats), **A** types, **X** delete, **Y** space, **L3** shift,
  **Start** done, **B** cancel; right-stick cursor + RT also presses keys.
  Footer: "A type  X delete  Y space  L3 shift" / "Start done  B cancel".
  Length limit enforced with note "At most N characters". A "live" variant
  (hold Y 500 ms inside the game's own menu) types straight into that menu's
  text field.

---------------------------------------------------------------------------
## 3. Per-player pause menu

Open with **Start** on that player's pad (bind `padmenu`); Start again (or B
at the top level) closes. Drawn by the engine **inside that player's cell**
(panel, title bar, rows, one-line help, footer); the others keep playing.
`[DOC != CODE]` Design says the player's usercmds are idle while the menu is
open; no code path pauses the simulation. P1 in `kbm` mode keeps Esc for the
native menu; every pad player gets the overlay, whose "Game menu" row opens
the native menu (P1: full-screen UI; others: their own UI instance).

### 3.1 "Player N" page rows, in order
1. (spectators in team games, `g_gametype >= 3`) "Join red", "Join blue",
   "Auto join (smaller team)"; (spectators, other modes) "Join game". Sends
   `team red|blue|free` on that player's own connection; auto = smaller team,
   red on a tie. Not in Urban Terror (its own team menu opens by itself).
2. "Resume"
3. "Game menu" (note "The game menu is not available" if absent)
4. "Controls >"
5. "Profile: <name or none> >" (hidden for kbm P1 without a profile)
6. (Independent windows only) "Window volume" slider
7. (P1 only, not in a child window) "Splitscreen settings >"
8. (P1 only) "Server options >"; "Server options - host only", greyed, on a
   remote server
9. (team game, player on a team) "Spectate" ("Leave your team and watch.")
10. P1: "End game >"; others: "Leave game >" (confirm pages, sec 1.5)

### 3.2 Controls page ("Player N - Controls" / "Guest defaults - Controls")
Rows in order (ranges and defaults in sec 2.2): Look speed horizontal; Look
speed vertical; Invert look up/down; Aim curve; Custom curve exponent; Turn
boost (full stick); Turn boost ramp; Zoom sensitivity (help "How much the
look speed drops when zoomed. 100% = proportional to the zoom."); Aim
smoothing; Aim assist; Inner deadzone; Outer deadzone (help "Full speed at
this stick tilt; lower = sooner."); Crouch (Hold/Toggle); Sprint (UrT only,
Hold/Toggle, help "Toggle: click to sprint; stops when you stop."); Movement;
Cursor speed (help "Right-stick cursor, game menus and these menus."); Field
of view; "Button bindings >"; "Reset controls to defaults" (note "Controls
reset to defaults"). Aim assist row variants: "Aim assist - local games only"
(greyed, remote server) and "Aim assist - host: not allowed" (greyed, host
switch off); never greyed for Guest defaults. Edits take effect at once and
auto-save for a named profile.

### 3.3 Button bindings page ("<who> - Buttons")
Text "Pick an action, then press its button." One row per action showing its
button; select a row, press a pad button. Binding **swaps** with the button's
previous action (note "<action>: <btn> (swapped with <btn2>)"). Start and
Guide are not bindable; trying to take the menu button gives "<btn> opens
this menu: pick another button"; Start/Guide during capture cancels
("Cancelled"). Last row "Reset buttons to defaults". Action lists: baseq3
(Fire, Zoom, Jump, Crouch, Next/Previous weapon, Use item, Gesture, Scores,
Walk/run, Center view, ...); Urban Terror lists its ~45 actions in a fixed
order with unbound ones as "--".

Default baseq3 pad layout: A jump, B crouch, X gesture, Y use item, Back
scores, Start menu, LB and D-pad left previous weapon, RB and D-pad right
next weapon, LT zoom, RT fire, L3 walk/run, R3 center view; sticks move/look.
Default Urban Terror layout: A jump, B crouch (toggle), X reload, Y bandage,
D-pad up/down drop item/weapon, left IR vision, right weapon mode, R3 knife,
L3 sprint (toggle), LB reset zoom, RB next weapon, LT zoom in, RT fire, Back
scores, Misc use item.

### 3.4 Navigation (only while that player's menu is open; never in game)
| Input | Action |
|---|---|
| Left stick / D-pad up-down | step rows (arrow keys), repeat after 400 ms at 100 ms |
| D-pad/stick left-right | change a Choice (cycles) or Slider |
| A | accept (Enter) |
| B | back one level; at top level closes the menu |
| Right stick | that player's own cursor, clamped to their cell |
| RT / LT | left click / right click (right click = back in the overlay) |
| Start | close menu (at the main menu, P1: opens host Splitscreen settings) |

Footer: "A select  B back  <> change" (last part on Choice/Slider rows).
Disabled rows are skipped by selection. Each row may carry a one-line help
shown above the footer (some wrap to two lines). Transient notes replace the
footer for a few seconds. Cursor speed: `cl_padCursorSpeed` 500 menu units/s
x the player's `joy_cursorSpeed`; mod menus additionally x
`cl_padModCursorScale` **1.4**. Every player has an independent cursor.
Overlay look: accent `cl_splitMenuColor` "auto" (Q3 red, UrT blue 0.16 0.50
1.0); text scales with cell height; `cl_splitMenuSize` default **1**.
Mod menus that the game opens by console command (UrT team/gear selection)
open in the requesting player's own cell.

---------------------------------------------------------------------------
## 4. Server / match options page

Host (P1) only, from P1's pause menu "Server options". Edits the local listen
server. Remote server: row greyed "host only". Dedicated: not present.
Outside a game: text "Not in a game: they apply to the next one." Title
"Server options" or "Server options - <set name>" when a saved set is active.

### 4.1 Apply semantics
- Leaving the page applies everything. **Now** = effective as edited. **On
  exit** = at most **one** restart when leaving: a map load if map or game type
  changed (or bots needed a bot-enabled load), else one `map_restart`;
  nothing restarts if nothing changed. While editing, a line says "On
  leaving: <what will happen>". Others are "Next spawn" / "Next round".
- State is kept in archived settings and restored at the next local game;
  loading a saved set replaces them all.
- Rows the running game cannot honour are **greyed with a one-line reason**
  ("Not available in this game.", "(UrT only)"), not hidden.

### 4.2 Rows in order (code order; defaults exact)
`[DOC != CODE]` Design 18.1's order and several ranges differ (e.g. Bots is
Off, 1..20 in code, doc said 1..16/20; power-ups/quad/speed/respawn/round rows
were added after).

| # | Row | Values | Default | Applies |
|---|---|---|---|---|
| 1 | Restart round | action ("Starts this map again now (scores reset).") | | Now |
| 2 | Change map | every map; current "(now)", pending "(next)"; levelshot thumbnail beside the list | current | On exit |
| 3 | Game type | stock Q3: Free for all, Team deathmatch, Tournament, Capture the flag. UrT: Free for all, Last man standing, Team deathmatch, Team survivor, Follow the leader, Capture and hold, Capture the flag, Bomb, Jump, Freeze tag, Gun game | current | On exit (reload) |
| 4 | Time limit | None, 5..60 min by 5 | game's | Now |
| 5 | Capture limit (CTF types) or Frag limit | None, 1..20 / None, 5..100 by 5 | game's | Now |
| 6 | Instagib | Off, On | Off | On exit; uses the game's own cvar when it has one |
| 7 | Weapons | Default, Random, one "X only" per weapon (Gauntlet, Machinegun, Shotgun, Grenades, Rockets, Lightning, Railguns, Plasma, BFG). UrT: its own gear list instead | Default | On exit |
| 8 | Player weapons at spawn | Machinegun, All weapons, Gauntlet only (fixed + greyed when Weapons/Instagib forces it) | Machinegun | each spawn |
| 9 | Infinite ammo | Off, On | Off | Now |
| 10 | Bots | Off, 1..20 (kept across maps) | Off | Now |
| 11 | Bot difficulty | I can win, Bring it on, Hurt me plenty, Hardcore, Nightmare, Random (per bot) | **Bring it on** | Now (bots re-added) |
| 12 | Friendly fire | Off, On | Off | Now |
| 13 | Self-damage | On, Off (rocket jumps stay) | On | Now |
| 14 | God mode (enables cheats) | Off, All players, Player 1..8 | Off | Now |
| 15 | Player health | Default (own handicap), 95..5 by 5 | Default | Next spawn ("Handicap for all; also lowers damage dealt.") |
| 16 | Low gravity | Off (800), Low (600), Medium (400), High (200) | Off | Now |
| 17 | Power-ups | On, Off (all power-ups and holdables removed) | On | On exit |
| 18 | Quad damage | On, Off (greyed when Power-ups Off) | On | On exit |
| 19 | Player speed | 50..200% by 10 | 100% | Now |
| 20 | Weapon respawn | Default, 1..30 s | Default | Now |
| 21 | Respawn time | Default, 1..15 s | **3 s** | Now |
| 22 | Wave respawns | Off, On, Default | **Off** | Now |
| 23 | Round time | Default, 1..10 min by 0.5 (no 0.5) | Default | Next round |
| 24 | Max rounds | Default, Unlimited, 1..30 | Default | Now |
| 25 | Sudden death | Off, On, Default | Default | Now |
| 26 | Swap roles | Off, On, Default | Default | On exit |
| 27 | Spawn protection | Default, Off, 1..10 s | Default | Now |
| 28 | Warmup | Default, Off, 5..30 s by 5 | Default | On exit |
| 29 | Game volume | 0..150% by 10 | 100% | Now |
| 30 | Reset to defaults | every row incl. game type -> Free for all, volume 100%; map stays (note "Server options reset to defaults") | | Now |
| 31 | Select server settings | list of saved sets (note "Loaded <n>: applies when you leave") | | On exit |
| 32 | Save server settings... | keyboard -> name | | |
| 33 | Delete server settings | list, then "Delete <n>?" / "The saved server settings are gone for good." | | |

Notes: rows 23-28 are Urban Terror round-based (greyed elsewhere). "Default"
means "leave the game's own value; picking it restores the original once".
Saved sets live at `<homepath>/<game>/serversettings/<key>.cfg`, one `cvar
"value"` per line, unknown lines skipped, volume excluded. With Instagib on,
rows 7-9 and 15 become fixed greyed text ("Player weapons at spawn:
Railgun", "Infinite ammo: On (instagib)", "Player health: 100 (instagib)").
While god mode is on: "Cheats are on while god mode is on." In UrT, greyed:
spawn weapons, infinite ammo, self-damage, god mode, power-ups, quad, player
speed, weapon respawn.

---------------------------------------------------------------------------
## 5. Master splitscreen settings (host only)

Page "Splitscreen settings": P1's pause menu, or **Start at the main menu**.
Not per profile and not per player; other players have no such page. Changes
apply live to everyone and are saved in the `-ss` config. Rows in order:

| Row (cvar) | Values | Default |
|---|---|---|
| Screen use (`cl_splitFill`) | Fill screen / Equal grid | **Fill screen** |
| Wide view goes to (`cl_splitWidePlayer`) | Last joined, Player 1..8 | Last joined |
| Two players (`cl_splitVertical`) | Top / bottom, Side by side | **Top / bottom** |
| HUD shape (`cl_splitAspect`) | 4:3 Centered, Stretched | **4:3 Centered** |
| Menu size (`cl_splitMenuSize`) | 0.50x..1.50x step 0.25 | 1.00x |
| Join button | A, B, X, Y, LB, RB, Back, Start | A |
| Join by | Press, Hold 0.3 / 0.5 / 0.7 / 1 / 1.5 s | Hold 0.7 s |
| Join hint | Off, When a pad is used, 10 s at start | When a pad is used |
| Max players | 1..8 | 8 |
| Player 1 uses | Gamepad, Keyboard + mouse | Gamepad |
| Allow aim assist (local games) (`cl_aimAssistAllow`) | Off, On | On |
| Guest defaults (controls, buttons) > | sub-pages (sec 2.4) | |
| Player 1 profile: <name or none> > | P1's profile page (hidden for kbm) | |
| Session mode (`cl_splitIndependent`) | Together, Independent (experimental) | Together |

Then static text: the join / leave / menu shortcuts (sec 1.2). Session mode
help: "Separate windows per player; still being made reliable". Menu colour
has no row (cvar only).

---------------------------------------------------------------------------
## 6. Pad control conventions

- Left stick moves, right stick looks; triggers and buttons per the bind
  table (sec 3.3).
- **Deadzones:** radial inner 0.15 with rescale (no jump at the edge), axial
  snap off; outer 0.95 (full speed from that tilt). Trigger threshold 0.3,
  stick-as-button threshold 0.5.
- **Aim feel** (native pad aiming, not mouse emulation): curve presets linear,
  standard (power curve, exponent 2), dynamic (S-curve), custom (0.5..4);
  separate yaw (320 deg/s) and pitch (200 deg/s) max speeds; **turn boost**
  1.5x ramping over 250 ms while the stick is above ~90 % deflection, reset on
  release; optional light smoothing (off); **zoom sensitivity**: look speed
  zoomed = normal x z^e, z = tan(fov/2) / tan(unzoomed fov/2) clamped to
  0.02..1, e = the setting (100% = proportional to actual magnification).
- Crouch and sprint hold-or-toggle per game; a latched sprint also ends after
  the left stick rests in the inner deadzone 0.3 s.
- Menu navigation: sec 3.4.
- **Aim assist** (subtle, CoD-like; per player; pad input only): Off / Low /
  Standard, **default Off** for Guests and new profiles; host switch default On.
  Hard gate in code (not a cvar): active only when this process hosts the
  match (local listen server, loopback address, not a demo); any remote server
  forces it off for everyone and the row is greyed "Aim assist - local games
  only". Keyboard/mouse is never assisted. Applied after
  curve/boost/zoom/smoothing: (1) **slowdown** inside a target bubble (base 72
  units, max 12 deg, full effect over inner 40 %, range 1500, line of sight
  required, ~100 ms fade): Low x0.64, Standard x0.45; (2) **rotational
  follow** of the target's angular velocity while the player gives move/look
  input (never with both sticks idle): Low 0.375, Standard 0.6, capped 120
  deg/s. A flick (look rate > 300 deg/s) disables both for 150 ms. No snap on
  zoom, no bullet magnetism. Targets: visible, alive, non-teammate players
  (bots included). **Visible marker:** name suffix in the outgoing userinfo
  only (" ^3+" Low, " ^2+" Standard; plain "+" in UrT) plus a small yellow/
  green "+" glyph in the player's own cell's top-right corner; the stored
  profile name never contains it. `[DOC != CODE]` Strength is 0/1/2, not
  0-100, and the numbers are the R17-tuned ones above, not "~0.6 / 35 %".

---------------------------------------------------------------------------
## 7. Layouts per player count and HUD rules

Rows of cells (`CL_LayoutRows`); the bottom row is the "wide" row when it has
fewer cells:

| N | Fill screen (default) | Equal grid |
|---|---|---|
| 1 | full screen, identical to single player | same |
| 2 | top/bottom (default) or side by side | same |
| 3 | 2 on top, 1 wide below | 2x2, one black cell |
| 4 | 2x2 | 2x2 |
| 5 | 3 on top, 2 wide below | 3x2, one black |
| 6 | 3x2 | 3x2 |
| 7 | 4 on top, 3 wider below | 3x3, two black |
| 8 | 4x2 | 3x3, one black |

- Cells are assigned in slot order; "Wide view goes to" moves the chosen
  player into the first wide-row cell (default: last joined). Unused cells
  are cleared black each frame. Changing fill / wide / vertical re-runs the
  layout live (same path as join/leave).
- **HUD shape "4:3 Centered" (default):** each cell's game code is told a
  fixed 640x480 screen; 2D/HUD is scaled into a 4:3 area centered in the
  cell, the 3D world fills the whole cell (vertical FOV stays 4:3-based,
  horizontal widens). Join/leave and layout changes then restart nothing
  (only 1<->2 players and changing the shape do). Full-screen overlays (scope,
  flash, fades) are continued over the side bars using their edge texels.
  "Stretched": the game is told the cell size and stretches its own HUD.
- Each viewport has its own HUD, scoreboard, crosshair and messages. FOV is
  per player (`joy_fov` 80..130, default 90).
- The pause overlay, picker, keyboard and aim-assist glyph all draw inside the
  player's own cell; the join hint centers in an empty cell, else bottom-right.
- The console and the main menu belong to P1; the main menu is full screen
  and pad-usable.
- Team games: spectators join via their pause menu rows (sec 3.1).

---------------------------------------------------------------------------
## 8. UT4 mapping notes (what transfers; not a UT4 design)

Legend: **GEN** = engine-neutral UX; **Q3E** = tied to Quake3/Quake3e
mechanics; **HYBRID** = idea transfers, mechanism does not.

| Item | Class | Note |
|---|---|---|
| Hold-A join (700 ms), configurable button/duration | GEN | Needs hooks for pads that have no player controller yet. |
| Join hint modes, empty-cell placement, first-launch hint | GEN | Needs "real input" detection against phantom pads. |
| P1 input choice (pad / kbm) | GEN | |
| Lowest free slot, sparse numbering; Back+Start 2 s leave | GEN | Controller-ID to local-player mapping is engine-specific. |
| P1 = host slot, session ends only via "End game" | GEN | |
| Auto-heal, duplicate-pad detection, pad GUID keys | HYBRID | Idea GEN; SDL/raw-input specifics Q3E. |
| Profiles: Guest vs named, follow the person, autosave, pad -> last profile | GEN | Storage becomes save-game/ini; the "keyword value" file format is Q3E. |
| Profile name rules, 64-profile cap | GEN | |
| Shared + per-game profile files | HYBRID | |
| Userinfo-based settings (model, colours, handicap) | Q3E | UT4 equivalents are character/team data on the player state. |
| `p<N>_` cvar shadows, userinfo virtualisation, one client context/VM per player | Q3E | UT4 has native multiple local players; per-player widgets replace this. |
| Profile picker before connecting | GEN | |
| On-screen keyboard (grid, A/X/Y/L3/Start/B) | GEN | Custom widget. |
| Per-player pause overlay inside own cell | GEN | Reason for engine-drawn overlay (single UI VM) is Q3E. |
| Pause row list (Resume, Game menu, Controls, Profile, Splitscreen, Server options, join team/Spectate, Leave/End) | GEN | |
| Controls rows, ranges and defaults | GEN | `joy_*` names are Q3E; map to the input stack. |
| Aim curve presets, turn boost, zoom-sensitivity formula, deadzone model | GEN | |
| Button rebind with swap and "Press a button" | GEN | |
| Default bind tables | Q3E | Commands are Q3/UrT-specific; keep the layout philosophy. |
| Menu pad navigation (stick/D-pad, A/B, right-stick cursor, RT/LT clicks, repeat 400/100 ms) | GEN | |
| Aim assist rules (local-only gate, default Off, host allow, name marker, flick/idle rules) | GEN | Targeting uses engine traces; the "hosts the game" gate = standalone/listen. |
| Server option rows: map, game type, limits, bots + difficulty, friendly fire, gravity, speed, respawn time, warmup, rounds, volume, Reset, saved sets | GEN (list) | Prune to UT4 game modes. |
| Instagib, weapons-only/random, power-ups off, infinite ammo, self-damage off, god mode, player health, spawn weapons | HYBRID | Q3E implements them by entity-string rewrite, playerState writes and cheats; UT4 mutators/rules are the likely lever. |
| Apply semantics (Now / one restart on exit / Next spawn), greyed with reason, host only | GEN | |
| `cl_splitSrv*`/`sv_split*` settings, `g_gear` letters, `Cvar_Flags` existence checks | Q3E | |
| Master settings and layout table, fill vs equal grid, wide player | GEN | Layout math is engine-neutral. |
| HUD shape "4:3 Centered" | GEN | Equivalent to per-viewport safe-zone scaling. |
| `q3config-ss.cfg`, homepath layout | Q3E | |
| Independent mode (a window/process per player) | Q3E | Experimental; unlikely for UT4. |
| Remote-server join refusal note | HYBRID | Depends on UT4 online rules. |
| Cinematic skip, `team red` commands, UrT rounds/wave respawns | Q3E | UrT rows only as inspiration for mode-specific UT4 rows. |
