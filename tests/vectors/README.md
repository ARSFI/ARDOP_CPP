# Test vectors

Format: see [docs/VECTORS.md](../../docs/VECTORS.md).

## `ardopcf/` (interop reference, recorded 2026-11-11)

Copied from SwiftARDOP (`Tests/ARDOPCoreTests/Vectors/ardopcf`). One capture
per classic 4FSK frame type (even and odd) from ardopcf 1.0.4.1.3
(`pflarue/ardop` `346b0c5` plus MacWinlink's UID patch), produced by
SwiftARDOP's `ardopcf_backtoback.py` (NOSOUND device, `-T`, `TXFRAME` with
random full-length data, 240 ms leader, session ID `3F`). The captures stop
at the last data sample, so a streaming receiver needs trailing silence
appended. ardopcf is MIT-licensed.

## `ardop_win/` (authoritative, milestone M1)

To come from the headless ARDOP_Win 1.0.2.9 harness.
