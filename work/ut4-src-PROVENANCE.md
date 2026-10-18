# work/ut4-src — sparse UT4 source checkout (gitignored, not committed)

- Repo: https://github.com/EpicGames/UnrealTournament (private; needs an Epic-linked GitHub account — `rebelancap` works as of 2026-10-17).
- Branch `release`, commit `27e91ad5b439cfe698b2d1345432983ccfbc0936` (2017-05-16, "Copying //UT/Release-Next/...").
  `Engine/Build/Build.version`: 4.15.0, Changelist 3436913, CompatibleChangelist 3435566, BranchName `++UT+Release-Next`.
  This is the newest public branch; the shipped game is CL 3525360 (module API version resource 3525109),
  so the source is ~2 months older than the binaries. Layouts must still be checked against the DLLs.
  (`clean-master` is older: CL 3228288, `++UT+Main`.)
- Size on disk ~50 MB (blobless, depth 1, sparse).

Re-fetch (Git Bash; `MSYS_NO_PATHCONV=1` is required or Git Bash rewrites the `/...` patterns):
```
cd work
git -c credential.helper='!gh auth git-credential' clone --filter=blob:none --sparse --depth 1 -b release \
    https://github.com/EpicGames/UnrealTournament.git ut4-src
cd ut4-src
git config --local credential.helper '' ; git config --local --add credential.helper '!gh auth git-credential'
export MSYS_NO_PATHCONV=1
git sparse-checkout set --no-cone \
  '/UnrealTournament/Source/UnrealTournament/Public/' '/UnrealTournament/Source/UnrealTournament/Private/' \
  '/UnrealTournament/Source/UnrealTournament/*.cs' '/UnrealTournament/Config/' '/Engine/Build/Build.version' \
  '/Engine/Source/Runtime/Core/Public/' '/Engine/Source/Runtime/Core/Private/Modules/' \
  '/Engine/Source/Runtime/Core/Private/Windows/WindowsPlatformProcess.cpp' \
  '/Engine/Source/Runtime/CoreUObject/Public/' '/Engine/Source/Runtime/Engine/Classes/' '/Engine/Source/Runtime/Engine/Public/' \
  '/Engine/Source/Runtime/Engine/Private/GameViewportClient.cpp' '/Engine/Source/Runtime/Engine/Private/GameInstance.cpp' \
  '/Engine/Source/Runtime/Engine/Private/LocalPlayer.cpp' '/Engine/Source/Runtime/Engine/Private/UnrealEngine.cpp' \
  '/Engine/Source/Runtime/InputCore/Classes/' '/Engine/Source/Runtime/EngineSettings/Classes/'
```
