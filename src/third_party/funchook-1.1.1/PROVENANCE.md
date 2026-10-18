# funchook 1.1.1 (+ diStorm3) — vendored subset

- Upstream: https://github.com/kubo/funchook (tag v1.1.1), diStorm3 https://github.com/gdabah/distorm
- Copied 2026-10-17 from the identical bundled copy in https://github.com/aldehir/UT4-MonkeyPatch
  (`Source/ThirdParty/funchook/funchook-1.1.1/`), fetched with `gh api repos/aldehir/UT4-MonkeyPatch/contents/...`.
- Only the Windows x86-64 + diStorm sources are kept. `src/config.h` is hand-written
  (replaces the CMake-generated one: `DISASM_DISTORM 1`, `SIZEOF_VOID_P 8`).
- Licenses: funchook = GPLv2+ with a linking exception (`LICENSE`); diStorm = BSD (`distorm/COPYING`).
