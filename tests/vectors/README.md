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

## `ardop_win/` (authoritative, recorded 2026-12-06)

137 frames from the unmodified ARDOP_Win 1.0.2.9 sources (`bc11cb3`) via
`tools/ardopwin-harness` on .NET 10 (Apple Silicon), 11 MB:
- all 36 classic data frames (`kind` `data`);
- each data frame again with bytes corrupted in every Reed-Solomon block
  before modulation: once at the correction limit (`data-rs-correctable`,
  `_RS<n>`), once one byte past it (`data-rs-excess`);
- the six short control frames, DataACK/DataNAK at four qualities,
  IDFrame, the eight ConReq types, the four ConAck types, Ping and PingAck.

Session ID 0xFF, 240 ms leader, deterministic payloads. Each one was decoded
back through ARDOP_Win's receiver; `expected` holds what it reported. Every
frame decodes except the 36 `data-rs-excess` ones, which fail without
handing data to the host. For the four 600-baud frames the correctable
variant is below the nominal limit (15, 20, 24 and 24 errors per block
instead of 25): their demodulator already gets a few bytes wrong on a
perfect channel (docs/PORTING.md).

Cross-checks on 2026-12-06:
- SwiftARDOP (`tools/vectors/check_swiftardop.py`) reaches the same
  outcome on all 137: the right frame types, the exact payloads for every
  frame ARDOP_Win decodes, including all 36 at the RS limit, and FAILED for
  the 36 beyond it. Quality is identical except the 600-baud frames
  (+1 on nine of twelve, from Swift's documented 600-baud timing
  refinement). For DataACK/DataNAK/PingAck ardop-b2b prints the quality
  field carried in the frame, not the receive quality.
- SwiftARDOP re-encodes all 36 data frames **bit-identically**.
- ARDOP_Win's receiver (`ardopwin-harness decode`) decodes 9 of the 10
  `ardopcf` captures. `4FSK.2000.600.E` is detected but fails its decode,
  matching SwiftARDOP's note that upstream's 600-baud timing puts ardopcf's
  long 600-baud frames at the RS limit.

## `ardop_win_encoder/` (recorded 2026-12-06)

`encoder_cases.json`: 1726 byte-level encoder cases from the same unmodified
sources (`ardopwin-harness encode-table`; see docs/VECTORS.md). Covers
partial payloads, quality and timing ranges, callsign/SSID and grid forms,
and the inputs where upstream returns Nothing or throws. The `net35` x86
harness on Windows produces the same table, exception types included.

## Windows confirmation

Confirmed on Windows on 2026-12-06 under the runtime 1.0.2.9 shipped on:
the `net35` x86 harness on .NET Framework CLR 2.0.50727.9179 (Windows 10
22H2, WOW64) regenerated all 137 vectors **bit-identically** (WAVs and every
`expected` value, the RS outcomes and quality figures included) and decoded
the 10 `ardopcf` captures exactly as the .NET 10 build does. The `source`
field still names the .NET 10 run that produced the files.
