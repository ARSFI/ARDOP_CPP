# ardopwin-harness

Runs the **unmodified ARDOP_Win 1.0.2.9 VB.NET sources** headless, to produce
and check the authoritative test vectors (milestone M1).

The ARSFI source is not copied into this repository. `extract-upstream.sh`
extracts it from a local ARSFI/ARDOP clone at the pinned commit into
`upstream/` (git-ignored), and the project compiles it from there.

## What is compiled

| Upstream (unmodified, `bc11cb3`) | Stand-ins in `Shims/` |
|---|---|
| `ARDOPprotocol.vb`, `DemodulateDecode12K.vb`, `EncodeModulate.vb`, `FrameInfo.vb`, `ReedSoloman8.vb`, `Globals.vb`, `FFT.vb`, `BusyDetector.vb`, `Channel.vb`, `WaveTools.vb`, `INIFile.vb` | `Main` (the WinForms window: same members, captures `SendFrame` instead of playing), `HostInterfaceNoIPWorks` (records host commands and data instead of TCP), `Logs` (in memory), `Application`, DirectSound device types, `Bitmap` (drawing discarded), `My.Computer.FileSystem` |
| `Main.vb`'s `UpdatePhaseConstellation` and `Update4FSKConstellation`, **extracted verbatim** by `extract-upstream.sh` into `upstream/MainConstellation.vb`. ARDOP_Win computes its quality figure inside these drawing routines. | |

The stand-in `Main` constructor follows upstream's start-up order:
`DemodulateDecode12K`, `ARDOPprotocol` and `BusyDetector` are created with
the form; then `InitializeFromIni` ends with `ClearTuningStats`,
`ClearQualityStats` and `InitializeConnection`; then `EncodeModulate` is
created. MCB settings are InitializeFromIni's defaults, except the 240 ms
leader. Compiler options match `ARDOP_Win.vbproj` (Release): Option Strict
Off, integer overflow checks on. The executable path contains no "debug",
which matters because several decoders change behaviour when it does.

## Build and run

Requires the .NET SDK (10 or later).

```bash
./extract-upstream.sh                       # ARDOP_REPO / ARDOP_COMMIT override the defaults
dotnet build -c Release
dotnet bin/Release/net10.0/ardopwin-harness.dll generate ../../tests/vectors/ardop_win
dotnet bin/Release/net10.0/ardopwin-harness.dll generate-noisy ../../tests/vectors/ardop_win_noisy
dotnet bin/Release/net10.0/ardopwin-harness.dll decode some.wav other.wav   # any implementation's WAVs
dotnet bin/Release/net10.0/ardopwin-harness.dll encode-table ../../tests/vectors/ardop_win_encoder/encoder_cases.json
dotnet bin/Release/net10.0/ardopwin-harness.dll rs-table ../../tests/vectors/ardop_win_rs/rs_decode_cases.json
dotnet bin/Release/net10.0/ardopwin-harness.dll busy-table ../../tests/vectors ../../tests/vectors/ardop_win_busy/busy_cases.json
dotnet bin/Release/net10.0/ardopwin-harness.dll fec-table ../../tests/vectors/ardop_win_fec/fec_cases.json
dotnet bin/Release/net10.0/ardopwin-harness.dll arq-script ../../tests/vectors/ardop_win_arq/arq_cases.json
dotnet bin/Release/net10.0/ardopwin-harness.dll host-script ../../tests/vectors/ardop_win_host/host_cases.json
```

`busy-table` runs `UpdateBusyDetector`'s FFT and the unmodified
`BusyDetect3` block by block on noisy frames (see `Harness/Busy.vb`). The
detector's 5 s hold reads `Date.UtcNow`, which the harness cannot shim, so
before each block it moves the detector's private timestamps back one block
period by reflection: the detector then runs on capture time.

`fec-table` runs `StartFEC` and then `GetNextFrame` after each play, as
`MainPoll` does, recording every frame on the air (see `Harness/Fec.vb`).
`bytDataToSend` is a global in upstream, so each case empties it first.

`arq-script` feeds one TNC decoded frames through the private
`ProcessRcvdARQFrame` and calls `GetNextFrame`, with no audio, recording
the host commands and data, the frames `SendFrame` was given and the
protocol state after each step (see `Harness/Arq.vb`). VB's `Rnd` state is
per process, so each case resets it by reflection on `ProjectData`; each
case stops the protocol's timers when it ends.

`host-script` runs `ProcessCommandFromHost`, extracted verbatim from
`HostInterfaceNoIPWorks.vb` by `extract-upstream.sh` (the only edit:
`Main.obj` becomes `objMain.obj`, the shim's instance), on a fresh TNC per
case, recording the wire text, any exception, the Main/Radio members it
called and the host-visible settings (see `Harness/Host.vb` and
`Shims/MainHost.vb`).

On .NET 10 the harness registers `CodePagesEncodingProvider`: upstream's
debug logging calls `Chr()` on bytes 128-255, which .NET Framework maps
through the ANSI code page and .NET (Core) otherwise rejects.

`encode-table` writes the byte encoders' results on edge cases, with no
audio ([format](../../docs/VECTORS.md)). Failures are recorded as `Nothing`
or the exception type.

`generate` encodes every classic frame the way ARDOPprotocol does:
- data frames as `GetNextFECFrame` encodes repeated frames;
- each data frame again with bytes corrupted (XOR 0x5A, spread through
  every Reed-Solomon block) at the correction limit and one byte past it.
  For the 600-baud frames, whose clean decode already uses part of the RS
  margin, the "at the limit" variant is the most errors ARDOP_Win still
  corrects (found by decoding);
- control frames as the ARQ code does.

It writes one WAV + JSON per frame ([format](../../docs/VECTORS.md)), and
decodes each WAV back through ARDOP_Win's own receiver
(`ProcessNewSamples` in 1024-sample blocks, DISC, FEC mode) to record the
expected result. It exits non-zero if any frame fails to decode, decodes
to the wrong payload, or exceeds 16-bit PCM; frames past the RS limit only
have to avoid handing wrong data to the host. The output is deterministic.

`rs-table` (Harness/RsTable.vb) records `ReedSoloman8.RSDecode` on
corrupted codewords, past the correction limit included.

`generate-noisy` (Harness/Noisy.vb) adds upstream's pink noise
(`Channel.AddPinkNoiseToFloat`, as the Test form's AddNoise applies it,
with VB `Rnd` reseeded by `Rnd(-seed)` per run) to the even data frames
and four control frames, decodes each at every whole S:N from +25 to
-20 dB, and writes vectors around the threshold plus any isolated failures
above it, with `thresholds.json` (see tests/vectors/README.md).

`decode` prints, per file, whether a frame was detected, the frame count,
name, accept/reject, quality, `lastRcvdFrameQuality`, status text and host
data. `tools/vectors/make_channel_vectors.py` uses it to record the
expected results of the `ardop_win_channel` vectors.

`trace` (Harness/Trace.vb) replays the receive half of
`ProcessNewSamples` on upstream's own `DemodulateDecode12K` routines and
records each stage (leader, symbol sync, frame sync, frame type, decode)
with read pointers, the offset as IEEE bits and a SHA-256 of the filtered
mixed samples, so a port can be checked one stage at a time. It exits
non-zero if the replay and `ProcessNewSamples` disagree on any file:

```bash
dotnet bin/Release/net10.0/ardopwin-harness.dll trace ../../tests/vectors/ardop_win_trace/receive_trace.json \
  ../../tests/vectors/ardop_win/*.wav ../../tests/vectors/ardop_win_noisy/*.wav ../../tests/vectors/ardop_win_channel/*.wav
```

Each decode starts from a fresh `Main` with the global receive state
(`Globals.State`) reset to SearchingForLeader, as a new ARDOP_Win process
starts. Before 2026-12-06 the harness left `State` where the previous file
stopped; three impaired sidecars changed when that was fixed.

`ARDOP_HARNESS_LOG=1` echoes upstream's debug and exception log to stderr.

## Targets

- `net10.0`: runs anywhere. The current vectors were produced this way
  (on Apple Silicon).
- `net35` (x86): the runtime 1.0.2.9 shipped on (.NET Framework 3.5,
  32-bit, legacy x87 JIT). Windows only; needs the ".NET Framework 3.5"
  Windows feature (no SDK is needed there: build on any machine and copy
  `bin/Release/net35`). On 2026-12-06 it reproduced every vector
  bit-for-bit. To repeat the check:

  ```bat
  dotnet build -c Release
  bin\Release\net35\ardopwin-harness.exe generate out
  ```

  Then compare `samplesSha256` in `out\*.json` with `tests/vectors/ardop_win`.
