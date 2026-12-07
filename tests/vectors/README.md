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

## `ardop_win_noisy/` (authoritative, recorded 2026-12-06)

80 copies of `ardop_win` frames with ARDOP_Win's own pink noise, made by
`ardopwin-harness generate-noisy` from the unmodified `Channel.vb`
(`Rnd(-seed)`, then `AddPinkNoiseToFloat`, then CInt, as the Test form's
AddNoise does), 7.5 MB. Frames: the 18 even data frames, BREAK,
DataACK_Q80, ConReq500M and IDFrame. Each was decoded at every whole S:N
from +25 to −20 dB; the files are the threshold (`pass`), the step below it
(`fail`), 6 dB above it (`margin`) and every isolated failure above it
(`anomaly`), or for 4FSK.2000.600S, which never decodes five steps in a
row, a sweep from +25 to 0 dB. `thresholds.json` has the whole scan.
The .NET 3.5 x86 harness on Windows makes the same 80 WAVs and sidecars,
and `ardop::channel::addUpstreamNoise` regenerates every WAV bit-exactly.

## `ardop_win_channel/` (recorded 2026-12-06)

80 copies of 8 `ardop_win` frames (4FSK.200.50S, 4FSK.500.100,
4FSK.2000.600, 4PSK.200.100, 4PSK.1000.100, 8PSK.500.100, 16QAM.2000.100,
ConReq500M) under 10 conditions: ±50 and +90 Hz offset, ±100 ppm clock
error, Watterson good/moderate/poor/flutter fading and a combination, the
faded ones at the frame's noisy `margin` S:N. Made by
`tools/vectors/make_channel_vectors.py` with the C++ simulator
(`tools/channel`, a port of SwiftARDOP's ARDOPChannel; upstream has no
fading or offset simulation), 7.9 MB. `expected` is ARDOP_Win's receiver
(`ardopwin-harness decode`): it decodes 50 of the 80 (every offset and
clock case; fading at +6 dB over threshold fails often).

## `ardop_win_rs/` (recorded 2026-12-06)

`rs_decode_cases.json`: 999 `ReedSoloman8.RSDecode` cases from the same
unmodified sources (`ardopwin-harness rs-table`, 800 KB; see
docs/VECTORS.md). 35 are miscorrections past t that upstream reports as
corrected.

## `ardop_win_trace/` (recorded 2026-12-06)

`receive_trace.json`: ARDOP_Win's receive path stage by stage on all 297
WAVs above (`ardopwin-harness trace`, 480 KB; see docs/VECTORS.md): 300
leaders, 299 frame syncs, 284 decodes. The replay agrees with
`ProcessNewSamples` on every file. Recording it exposed a harness bug: the
global receive state carried over between files. With it fixed,
`ardop_win` is unchanged, `ardop_win_noisy/16QAM_200_100_E_SNp15` now
detects a different frame type and fails, and two `ardop_win_channel`
sidecars (`4PSK_200_100_E_combined`, `ConReq500M_combined`) lost a spurious
second frame. The `net35` x86 harness on Windows (2026-12-06) records the same
events except the last bits of `offsetBits` (291 of 300 leaders, at most
2.2e-13 Hz; see docs/PORTING.md), so offsets are compared with a tolerance.
The C++ `Demodulator` reproduces every event, all 284 decodes included
(ok, data and quality; `tests/receive_trace_tests.cpp`).

## `ardop_win_busy/` (recorded 2026-12-06)

`busy_cases.json`: ARDOP_Win's busy detector block by block on 72 noisy
inputs (`ardopwin-harness busy-table`, 400 KB; see docs/VECTORS.md). The C++
`BusyDetector` reproduces every decision; 19368 of the 19404 averages are
bit-identical on macOS and the rest agree within 1e-9. Not yet re-run on the
.NET 3.5 x86 runtime.

## `ardop_win_encoder/` (recorded 2026-12-06)

`encoder_cases.json`: 1726 byte-level encoder cases from the same unmodified
sources (`ardopwin-harness encode-table`; see docs/VECTORS.md). Covers
partial payloads, quality and timing ranges, callsign/SSID and grid forms,
and the inputs where upstream returns Nothing or throws. The `net35` x86
harness on Windows produces the same table, exception types included.

## `ardop_win_fec/` (recorded 2026-12-06)

`fec_cases.json`: 48 FEC sender cases, 202 transmissions
(`ardopwin-harness fec-table`; see docs/VECTORS.md), recorded with the
`net35` x86 harness on .NET Framework 3.5. The .NET 10 build gives the same
table now that it registers the ANSI code pages (before that, upstream's
debug log threw on the second 16QAM frame; see docs/PORTING.md). The C++
`Modem` reproduces every play, host command and final state.

## `ardop_win_arq/` (recorded 2026-12-06)

`arq_cases.json`: 12 scripted ARQ exchanges (253 steps, 126 frames sent),
IRSNegotiateBW for all 8 bandwidth settings x 8 ConReq types, and 8
GenerateSessionID pairs (`ardopwin-harness arq-script`; see
docs/VECTORS.md), recorded with the `net35` x86 harness on .NET Framework
3.5. The .NET 10 build gives the same table apart from the wall-clock
timestamps in some STATUS text. The C++ `Modem` matches every step (frame samples, delays and labels included) except
17 listed field differences, all from adopted classic fixes
(`tests/arq_conformance_tests.cpp`).

## `ardop_win_host/` (recorded 2026-12-07)

`host_cases.json`: 50 host command scripts (359 steps) through upstream's
`ProcessCommandFromHost` (`ardopwin-harness host-script`; see
docs/VECTORS.md), recorded with the `net35` x86 harness on .NET Framework
3.5 on the Windows test machine; the .NET 10 build gives the identical
file. The C++ `CommandProcessor` matches every step except the three where
upstream throws and one adopted ABORT fix (`tests/host_tests.cpp`).

## Windows confirmation

Confirmed on Windows on 2026-12-06 under the runtime 1.0.2.9 shipped on:
the `net35` x86 harness on .NET Framework CLR 2.0.50727.9179 (Windows 10
22H2, WOW64) regenerated all 137 vectors **bit-identically** (WAVs and every
`expected` value, the RS outcomes and quality figures included) and decoded
the 10 `ardopcf` captures exactly as the .NET 10 build does. The `source`
field still names the .NET 10 run that produced the files.
