# REA round 9 — per-player HUD / crosshair / weapon hand / character, profile rename

Sources: `work/ut4-src` (release branch, CL 3436913; see `ut4-src-PROVENANCE.md`), the shipped exports
(`work/rea/ut-exports.txt`), reflection strings in the shipped `UE4-UnrealTournament-Win64-Shipping.dll`, and the
shipped pak index/assets (read with `work/rea/tools/pak_extract.py`, nothing extracted is committed).
REA (Ghidra) did not start this round (`open_binary` startup failure: "restart the MCP client, then run rea doctor"),
so no decompilation; every member offset is resolved at runtime by reflection and logged.

## UUTProfileSettings fields (UTProfileSettings.h; names present as UTF-16 reflection strings in the shipped DLL)
| Field | Type | Who reads it | Notes |
|---|---|---|---|
| `WeaponHand` | `EWeaponHand : uint8` (Right, Left, Center, Hidden; UTATypes.h:1738) | `AUTPlayerController::GetWeaponHand()` -> owner LP's profile | `SetWeaponHand(EWeaponHand)` (export `?SetWeaponHand@AUTPlayerController@@QEAAXW4EWeaponHand@@@Z`) only calls `GetWeapon()->UpdateWeaponHand()` |
| `HUDWidgetScaleOverride` | float, default 1 | `AUTHUD::GetHUDWidgetScaleOverride()` | UT menu 25..150 % (SUTHUDSettingsDialog) |
| `HUDWidgetOpacity` | float, default 1 | `AUTHUD::GetHUDWidgetOpacity()` | UT menu 0..100 % |
| `bCustomWeaponCrosshairs`, `bSingleCustomWeaponCrosshair` | bitfield bools | `UUTProfileSettings::GetWeaponCustomization` | byte/mask probed with `UBoolProperty::SetPropertyValue_InContainer` on scratch |
| `SingleCustomWeaponCrosshair` | `FWeaponCustomizationInfo` | same | inner `CrosshairTag` (FName), `CrosshairScaleOverride` (float), `CrosshairColorOverride` (FLinearColor) via export `?StaticStruct@FWeaponCustomizationInfo@@SAPEAVUScriptStruct@@XZ` + `FindPropertyByName` |
| `CharacterPath` | FString | `UUTLocalPlayer::GetCharacterPath` / `ApplyAllSettings -> SetCharacterPath` | read only (UT's own path for "UT's") |
| `HUDMessageScaleOverride` | float | `AUTHUD::GetHUDMessageScaleOverride` | exists; not exposed (no row asked for) |

Live per player: `AUTHUD::VerifyProfileSettings` caches `UTPlayerOwner->Player->GetProfileSettings()` and DrawHUD sets
`CachedProfileSettings = nullptr` every frame (UTHUD.cpp:985), so writing the player's own profile object is enough.
`GetWeaponCustomization` applies the single crosshair only to tags present in `WeaponCustomizations` — `ResetProfile`
fills it for every stock weapon (UTProfileSettings.cpp:143-157), and `AUTWeapon::DrawWeaponCrosshair` asks the HUD each frame.

## Crosshair tags (pak `RestrictedAssets/UI/Crosshairs/BP_Crosshair_*.uasset`, name tables)
CrossDot (Dot), CrossDefault (BP_DefaultCrosshair, "Default"), CrossCross1..6, CrossCircle1..5, CrossBracket1..5,
CrossTriad1..3, CrossPointer; Sniper / SniperUMG are zoom overlays (left out). Same as `DefaultWeaponCrosshairs` in
UTATypes.h:1821. Unknown tag -> `AUTHUD::GetCrosshairForWeapon` returns null -> weapon falls back to `DefaultCrosshairTex`.

## Characters (pak; class paths as the bot profiles `RestrictedAssets/Character/Bots/*` reference them, DisplayName from each BP)
- `/Game/RestrictedAssets/Character/Malcom_New/Malcolm_New.Malcolm_New_C` "Thundercrash - Malcolm" (AUTCharacter default, UTCharacter.cpp:72)
- `/Game/EpicInternal/Teams/ThunderCrash/TC_Male01..05.TC_Male0N_C` Taye: Thunder Champion, OP23-PA, Urban Assault, Thunder Elite, Swamp Rat
- `/Game/EpicInternal/Teams/BlackLegion/NecrisFemale01..04` Visse: Black Legion, White Rabbit, Armor of Sacrifice, Coat
- `/Game/EpicInternal/Teams/BlackLegion/NecrisMale, NecrisMale01..05` Samael: Black Legion, Black Legion Alt, Dark Phayder, Blood Moon Alt, The Chaplain, Blood Moon (05 has a ChallengeStars35 name: a UT challenge reward)
- `/Game/EpicInternal/Teams/BlackLegion/NecrisMale_Damian01..02` Damian: Black Legion, Nanosuit
- `/Game/EpicInternal/Teams/BlackLegion/NecrisMale_Necroth01..03` (all "Necroth - Black Legion")
- `/Game/EpicInternal/Teams/IronSkull/Char_Garog/SkaarjMale01..03` Garog: Skaarj Trooper, Naalgesh, Interloper (03: ChallengeStars45)
- `UNUSED_TC_Male04` skipped.

## Character apply
`AUTPlayerState::ServerSetCharacter(const FString&)` (export `?ServerSetCharacter@AUTPlayerState@@QEAAXAEBVFString@@@Z`, RPC
thunk -> `_Implementation`): standalone always; otherwise only if `SelectedCharacter == NULL || !HasMatchStarted()`
(UTPlayerState.cpp:1515). `SetCharacter` FindObject's the class or async-loads the package.
`UUTLocalPlayer::SetCharacterPath` is NOT used: it calls `SetDefaultURLOption("Character")`, which is shared by every
local player (and is what UT's login URL carries), so it would change Player 1's character too.
`UUTProfileSettings::ApplyAllSettings` (called by our Attach for P2..P4) pushes the duplicate's (= P1's) CharacterPath; the
plugin pushes ours afterwards.

## Not built / no lever
- Hats, eyewear, taunts: fields and `ServerReceive*Class` exports exist; not asked this round.
- "Text size": `HUDMessageScaleOverride` exists; no row (not in the brief's list).
- No runtime enumeration of crosshairs / characters (the HUD's `Crosshairs` TMap / asset registry): fixed stock lists.
