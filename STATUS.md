# STATUS

## Current state

Investigation phase (started 2026-10-17). No code yet. Question: can UT4
do native splitscreen (in-process local players) or do we need Nucleus
Co-op? Repo bootstrapped; findings land in `work/` and `docs/`.

## Last round

R0 (2026-10-17): survey of the install (UT4 4.15 CL 3525360 + UT4UU 10.1.6
+ MonkeyPatch; native plugin DLLs load from `UnrealTournament\Plugins`).
String scan: UT overrides `UUTGameViewportClient::UpdateActiveSplitscreenType`;
engine keeps `DebugCreatePlayer`. Four background agents launched: REA
decompile, live `DebugCreatePlayer` flat run, source/prior-art research,
Q3e UX reference summary.

## Next steps

1. Collect agent reports (`work/rea-ut4-splitscreen-findings.md`,
   `work/flat-run-01/REPORT.md`, `work/research-ut4-sources-and-prior-art.md`,
   `docs/REFERENCE-Q3E-UX.md`) and decide the route.

## Open questions

- (none yet)

## Live claims

- 4 background agents in flight (REA, flat run, research, UX summary).
  The flat-run agent may have `UE4-Win64-Shipping.exe` running windowed.
