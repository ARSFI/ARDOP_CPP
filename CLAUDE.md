# CLAUDE.md

Guidance for Claude Code (and humans) working in this repository.

## What this is

ARDOP_CPP: CPP stands for C++ and for Cross-Platform Project. A C++ port
of ARSFI's ARDOP_Win TNC (VB.NET, Phil Sherrod; `ARSFI/ARDOP`, local
clone `~/Developer/Winlink/ARDOP`), producing one TNC app for Windows,
macOS and Linux. It is **not** linked into MacWinlink; every host uses the
TCP host interface. SwiftARDOP (`~/Developer/XCode/SwiftARDOP`) is the
frozen, readable reference port and the second implementation in the
conformance tests.

## Principles

1. **Upstream is the spec: ARDOP_Win 1.0.2.9 (`bc11cb3`).** Read the VB at
   that commit (not `main`), then SwiftARDOP, then write C++. Don't
   "improve" on-air bytes, timing, frame selection or host-visible
   behaviour. Record every deviation in `docs/PORTING.md`.
2. **Numeric fidelity.** Option Strict Off means implicit Double → Integer
   conversions round ties-to-even: use `ardop::vb::` helpers. No fast-math
   and no FMA contraction (`cmake/ArdopCompilerOptions.cmake`). Keep
   `-Wconversion` clean.
3. **Layering.** core → protocol → host, and protocol → display (the GUI's
   graphics and status, without Qt); audio (sound cards) and rig (serial
   PTT) are separate and the only modules that touch hardware.
   Each module has its own include root; don't add cross-links upward.
4. **Real time.** Audio callbacks never allocate, lock, log or call into
   the modem; they use SPSC rings. Protocol state is single-threaded on the
   modem worker with an injected clock, so tests are deterministic.
5. **Tests define correct.** Every ported routine gets doctest coverage
   against vectors (`docs/VECTORS.md`) and the matching SwiftARDOP test.
6. **Dependencies.** Permissive licences only in core/protocol/host/audio/rig/display,
   pinned by SHA-256; update `THIRD_PARTY_NOTICES.md`. Qt only in
   `apps/ardop-gui`, linked dynamically.
7. **Classic first.** Nothing from 1.0.3.x (OFDM, LDPC, Burst, negotiation,
   guarded, high latitude) until upstream freezes it.

## Commands

```bash
cmake --preset debug && cmake --build --preset debug && ctest --preset debug
cmake --preset asan && cmake --build --preset asan && ctest --preset asan
```
