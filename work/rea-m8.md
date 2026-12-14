# REA / RE findings, round 8 (0.0.0.20)

Target: `UnrealTournament\Binaries\Win64\UE4-UnrealTournament-Win64-Shipping.dll` (CL 3525360, read-only install).

**Tooling note:** the REA MCP server refused to start this session ("REA could not start ... restart the MCP client, run
`rea doctor`"), so the checks below used the export list `work/rea/ut-exports.txt` (from the earlier REA session) and the
repo's read-only capstone helper `work/rea/tools/disasm.py` on the shipped DLL. Austin: restart the MCP client and run
`rea doctor --provider ghidra --client claude_code` if REA is needed next round.

## Exports used by 0.0.0.20

| Export | Address (image base 0x180000000) | Use |
|---|---|---|
| `?InitializeSkill@AUTBot@@UEAAXM@Z` | 0x180133d60 | Bot skill now: called on every bot controller. Only AUTBot implements it (UTBot.h:706; no override exported for AUTBotPlayer) |
| `?StaticClass@AUTBot@@SAPEAVUClass@@XZ` | (export) | bot check: PlayerState Owner IsA AUTBot |
| `?StaticClass@AUTPlayerState@@SAPEAVUClass@@XZ` | (export) | reflect `PlayerName` for the log |
| `?SetRespawnWaitTime@AUTGameState@@UEAAXM@Z` | (export) | Respawn wait now (UT copies GameMode RespawnWaitTime to the game state in InitGameState, UTGameMode.cpp:600) |

## AUTBot::InitializeSkill (disassembly, first 40 instructions)

```
180133d77 xorps xmm7,xmm7 ; comiss xmm1,xmm7 ; jae / movaps xmm1,xmm7      ; clamp low 0
180133d96 minss xmm1,[rip+...]                                              ; clamp high (8.0)
180133d9e mov rdi,[rcx+0x3a8]                                               ; Controller::PlayerState
180133da5 movss [rcx+0x4c0],xmm1                                            ; AUTBot::Skill = clamp(x, 0, 8)
180133dbd call GetPrivateStaticClass@AUTPlayerState ...                     ; Cast<AUTPlayerState>
180133df1 movss xmm0,[rbx+0x4c0] ; mulss ; addss ; cvttss2si -> [rdi+0x878],[rdi+0x87c] ...   ; PS ranks = 800 + 100*Skill
```
Matches the 4.15 UT source (UTBot.cpp:335: Skill = Clamp(NewBaseSkill, 0, 8), ranks, ping, aim timings,
ResetPerceptionProperties). The runtime reflection agrees: `matchopts: reflected (0.0.0.20) AUTBot Skill 0x4c0`.

## Reflected offsets (logged at runtime, run1)

`AUTBot Skill 0x4c0`, `APlayerState PlayerName 0x390`, `AUTGameState RespawnWaitTime 0x5b8`; AUTGameMode
GameDifficulty 0x5b8, bForceRespawn 0x5c8 (native bool), RespawnWaitTime 0x644, bPlayersStartWithArmor 0x7ba (native
bool); AUTTeamGameMode bBalanceTeams 0x949 (native bool), TeamDamagePct 0x950.

## How UT sets a bot's skill (source, work/ut4-src)

`AUTGameMode::AddBot`: `NewBot->InitializeSkill(GameDifficulty + SelectedCharacter->SkillAdjust)` (UTGameMode.cpp:951;
offline-challenge and no-character variants at 947/959). The plugin keeps that per-bot adjust (Skill - GameDifficulty at
first sight) on a level change; "Mixed" gives each bot controller a random whole level 0..7 instead.
