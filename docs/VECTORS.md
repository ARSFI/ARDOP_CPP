# Test-vector format v1

Shared by this repo and SwiftARDOP. The plan is to move the corpus into its
own `ardop-vectors` repository once the ARDOP_Win harness (M1) produces it.
Until then it lives in `tests/vectors/`.

## Layout

```
tests/vectors/<source>/<FRAME_NAME>.wav    12 kHz, 16-bit, mono PCM
tests/vectors/<source>/<FRAME_NAME>.json   sidecar
```

`<source>` is `ardop_win` (authoritative, from `tools/ardopwin-harness`),
`swiftardop`, `ardop` (this port) or `ardopcf` (interop reference only).
Impaired copies of `ardop_win` frames live in `ardop_win_noisy`
(`<FRAME>_SN<p|m><dB>`: upstream's pink noise, made by the harness) and
`ardop_win_channel` (`<FRAME>_<condition>`: fading, offset, clock error,
made by `tools/channel`); their `expected` is still ARDOP_Win's receiver.

## Sidecar fields

| Field | Type | Meaning |
|---|---|---|
| `formatVersion` | integer | `1` (absent in the older `ardopcf` sidecars) |
| `frameName` | string | Upstream frame name, e.g. `4FSK.200.50S.E`; control frames with a parameter add it (`DataACK_Q80`) |
| `frameType` | integer | Frame type byte |
| `kind` | string | `data`, `data-rs-correctable`, `data-rs-excess` (a data frame with bytes corrupted in every RS block before modulation: at the correction limit, or one past it), `control` (short 2-byte frames, ACK/NAK), `special` (ID, ConReq, ConAck, Ping, PingAck), `noisy` or `channel` (an impaired copy of `cleanVector`) |
| `sessionIdentifier` | integer | Session ID used to encode. ARDOP_Win's unconnected/FEC session ID is **0xFF** (`InitializeConnection`); ardopcf's FEC frames use 0x3F. |
| `payloadHex`, `payloadLength` | string, integer | Application payload (data frames); empty for control frames |
| `encodedHex` | string | Bytes handed to the modulator (header, data, CRC, RS parity) |
| `sampleRate`, `sampleCount` | integer | 12000; samples in the WAV |
| `samplesSha256` | string | SHA-256 of the 16-bit little-endian samples, for bit-exact comparison |
| `leaderMs` | integer | Leader length (240 ms = 12 symbols) |
| `parameters` | object | Modulation, carriers, baud, data/RS lengths, or the control frame's arguments. RS variants add `rsBlocks`, `byteErrorsPerBlock`, `corruptedOffsets` (indexes into `encodedHex`, each XOR 0x5A) and, for `data-rs-correctable`, `nominalCorrectablePerBlock` |
| `cleanVector` | string | `noisy`/`channel` only: the clean vector (`ardop_win/<FRAME>`) the impairment was applied to |
| `channel` | object | `noisy`: `snDb`, `rndSeed` (Rnd(-rndSeed) before the noise), `level` (`pass`, `fail`, `margin`, `anomaly` or `sweep`), `thresholdPassDb`/`thresholdFailDb`. `channel`: `condition`, `snDb` (above 30: no noise), `offsetHz`, `clockPpm`, `fading` (profile name or null), `seed` (SplitMix64) |
| `source`, `recorded`, `upstreamCommit` | string | Generator, runtime and ARSFI/ARDOP commit; ISO date |
| `expected` | object | What ARDOP_Win's own receiver reported: `decodeOK`, `statusText` (the window's "Rcv frame" label), `quality` (the figure `Update4FSKConstellation`/`UpdatePhaseConstellation` posts), `lastRcvdFrameQuality`, `frames` (impaired vectors: frames the receiver reported, 0 when nothing was detected), `hostData` (hex of what reached the host, e.g. `464543…` = "FEC" + payload) |
| `notes` | string | Free text |

## RS decode table (`tests/vectors/ardop_win_rs/rs_decode_cases.json`)

`ardopwin-harness rs-table` runs `ReedSoloman8.RSDecode` on corrupted
codewords for every (t, codeword length) ARDOP uses (and a few others):
0 to t + 4, 2t and 3t byte errors, three seeds each, one random received
word per configuration, and two rejected lengths. Each case has `t`,
`errors`, `messageHex` (null when not from a codeword), `receivedHex`,
`decodedHex` (what RSDecode returned) and `corrected` (blnCorrected).
Past t the decoder sometimes reports success with a wrong message; a port
must reproduce those too, since the CRC is what catches them.

## Receive trace (`tests/vectors/ardop_win_trace/receive_trace.json`)

`ardopwin-harness trace` over every `ardop_win`, `ardop_win_noisy` and
`ardop_win_channel` WAV (297 files). Per file, `events` in order, each with
`block` (0-based 1024-sample capture block, counting 0.5 s of leading
silence) and `event`:
- `leader`: `rptr`, `offsetBits` (dblOffsetHz as IEEE-754 hex), `snDb`;
- `symbolSync`: `ok`, `mfsReadPtr`, `filteredLength`, `filteredSha`;
- `frameSync`: `mfsReadPtr`, `leaderRcvdMs`, `filteredLength`, `filteredSha`;
- `frameSyncTimeout`: `mfsReadPtr`;
- `frameType`: `frameType` (-1 = none), `mfsReadPtr`, `filteredLength`,
  `filteredSha`, `lastRcvdFrameQuality`;
- `decode`: `mfsReadPtr`, `filteredLength`, `filteredSha` (before
  DecodeFrame), `ok`, `dataHex`, `lastRcvdFrameQuality`.

`filteredSha` is SHA-256 of intFilteredMixedSamples as Int32 little-endian.
A port matches a stage when every field matches (the offset within 1e-9 Hz:
ARDOP_Win's own runtimes differ in its last bits); the hash pins the whole
mixer/filter output, not only the decision.

## Busy detector (`tests/vectors/ardop_win_busy/busy_cases.json`)

`ardopwin-harness busy-table`: 72 cases (4 frames x S:N +10/0/-8 dB x ARQ
bandwidth 500, 2000, or 200 switching to 1000 at block 40 x BusyDet 5/10).
Input: `ardop_win/<frame>.wav` with 1 s of zeros before and 7 s after, then
upstream's pink noise over the whole (`rndSeed`, as `ardop_win_noisy`),
clamped to Int16; a port regenerates it with
`ardop::channel::addUpstreamNoise`. Per 1024-sample block: `raw`
(BusyDetect3's blnBusy), `busy` (its return), and the Static
`avgNarrowBits`/`avgWideBits` as IEEE-754 hex. Detector time is capture
time. A port matches when the decisions are exact and the averages agree
within 1e-9 (libm's `sin` in the FFT and `pow` vs `x * x` may move the last
bits).

## Encoder table (`tests/vectors/ardop_win_encoder/encoder_cases.json`)

`ardopwin-harness encode-table` runs ARDOP_Win's byte encoders, with no
audio, on edge cases the frame vectors don't cover:
- data frames with partial, full and oversized payloads, and other session IDs;
- all 256 `Encode4FSKControl` codes;
- DataACK/DataNAK at Q -5..105;
- ConAck timings;
- PingAck S:N and quality;
- ConReq/Ping callsign pairs and bandwidth strings;
- ID frames with every grid length;
- callsign and grid packing round trips.

Each row holds the inputs and either `encodedHex` (or `compressedHex` /
`decompressed`), or null with `error` set to `Nothing` or the exception
type. Ports must produce the same bytes, and fail where upstream fails.

The `ardopcf` captures (2026-11-11) have only `frameName`, `frameType`,
`sessionIdentifier`, `payloadHex`, `payloadLength`, `sampleRate`, `source`,
`recorded` and `notes`.

## FEC sender (`tests/vectors/ardop_win_fec/fec_cases.json`)

`ardopwin-harness fec-table` drives the unmodified `StartFEC` and
`GetNextFrame` the way `MainPoll` does after each playback, on 48 cases:
six modes (4FSK.200.50S, 4PSK.200.100, 16QAM.500.100, 8PSK.1000.100,
4PSK.2000.100, 4FSK.2000.600S) x FECRepeats 0/2 x FECId off/on with two
frames and a bit of data, plus per mode one exactly full frame, two
sessions (the second continues the parity), an abort after two plays, and
an empty `StartFEC` followed by a real one. Each case has the `startFec`
results, every play (`name`, and `sha`: SHA-256 of the samples as Int32
little-endian), `threw` (a `GetNextFrame` raised; `MainPoll` logs it and
nothing more is sent), the host commands and `finalState`. Payload byte i
of session s is (37 i + 11 s + 5) mod 256. The shim's `KeyPTT` sends no
PTT commands, so ports compare without them.

## ARQ script (`tests/vectors/ardop_win_arq/arq_cases.json`)

`ardopwin-harness arq-script` drives one unmodified ARDOP_Win TNC through a
scripted exchange with no audio: decoded frames go straight into
`ProcessRcvdARQFrame` (by reflection, after setting the demodulator's
`intLastRcvdFrameQuality`, `intLeaderRcvdMs` and `intRmtLeaderMeasure`),
`next` calls `GetNextFrame` as `MainPoll` does when a playback ends, and
host actions call `SendARQConnectRequest`, `AddDataToDataToSend`, `Break`,
`Abort` or set `blnARQDisconnect` (the DISCONNECT command, only in IDLE,
IRS, ISS and IRStoISS). Every case starts from a fresh TNC in DISC with VB
`Rnd` reset to its initial seed. The 12 cases: the IRS side of a session
(a repeated ConReq, duplicates, NAKs, a late ConAck, IDLE, a queued BREAK
turnover, BREAK from IDLE, DISC); the ISS side at 200/500/1000/2000MAX and
2000MAX with FM tuning range 0 (ConAck, a long transfer with ACK/NAK
patterns that shift up and down, IDLE, BREAK, then the IRS side's
DISCONNECT and DISC repeats running out); an ISS DISCONNECT answered by
END; ConRejBW and ConRejBusy; ConReq repeats running out; DISCONNECT while
calling; and an IRS in DISC seeing ConRejBW, calls to others, monitored ID
and data frames, a failed decode, an answered call and ABORT.

After every step: `result`, the host `commands` and `hostData` (tag and
bytes, hex) since the previous step, the `frames` given to `SendFrame`
(`name`, `sha` of the Int32 samples, `delay`), and the protocol state
(`state`, `arqState` as the enum's index, `interval`, `repeat`,
`connected`, `pending`, `framePending`, `sessionId`, `sessionBw`,
`calcLeader`, `frameType`, `avgQuality`, `rmtLeaderMeas`, `queued`). Data
payload byte i of seed s is (29 i + 13 s + 3) mod 256. STATUS text that
ends in `@ <UTC time>` is compared without the time; the shim sends no PTT
commands. `negotiation` is `IRSNegotiateBW`'s reply and session bandwidth
per setting and ConReq type; `sessionIds` is `GenerateSessionID` on
upper/lower case, padded, SSID and empty callsigns.


## Host commands (`tests/vectors/ardop_win_host/host_cases.json`)

`ardopwin-harness host-script` runs upstream's own `ProcessCommandFromHost`
and `CheckGSSyntax` (extracted verbatim by `extract-upstream.sh` into
`upstream/HostCommands.vb`, with `Radio.strSupportedRadios` in
`upstream/RadioModels.vb`) on one TNC per case, with no TCP: the shim's
`SendCommandToHost` records the wire text (`Trim.ToUpper`, CR not shown).
Steps are a host line (`cmd`), a protocol state set first (`state`) or data
queued (`queue`). The TNC starts from the INI defaults with MYCALL W1AW,
GRIDSQUARE FN31pr and PROTOCOLMODE FEC; Main's codec, ID, two-tone and
radio members are recording stubs (`calls`), with two fixed capture and
playback device names. After every step: `wire`, `exception` (what
ProcessCommandFromHost threw: upstream swallows it and the line stays in
its buffer), `calls`, `frames` (SendFrame labels), the host-visible
`settings` (MCB and RCB fields; `displayFreq` as `Double.ToString("R")`),
`state`, `listen`, `monitor`, `queued`, `arqDisconnect`, `codecStarted`
and `closing`. The 50 cases cover every command upstream recognises, its
query and set forms, the edges of each range and bad syntax.
## Comparison rules

- Decoded frame type, payload bytes and accept/reject decisions: **exact**.
  `expected.decodeOK` is the accept/reject decision, including for the RS
  variants: a port must correct every `data-rs-correctable` frame and
  reject every `data-rs-excess` frame without passing data to the host.
- Encoded waveforms: **bit-exact** (`samplesSha256`). SwiftARDOP's
  encoder already matches all 36 `ardop_win` data frames sample for sample.
  (RS variants are modulated from a corrupted `encodedHex`, so only the
  `data` kind is compared against an encoder.) The C++ `Modulator`
  reproduces all 137 WAVs from their `encodedHex`, RS variants and control
  frames included (`tests/modulator_tests.cpp`).
  The Windows x86/.NET 3.5 run (the shipped runtime) and the .NET 10 run
  produce identical files (checked 2026-12-06), so either can regenerate
  the corpus. If they ever differ, the .NET 3.5 x86 output is the reference.
- Quality figures: equal to `expected.quality`; a deliberate receiver
  deviation (docs/PORTING.md) may justify ±1–2.
- Impaired vectors: `expected.decodeOK` is true only when ARDOP_Win accepted
  the frame with the clean frame's status text and, for data frames, the
  exact payload. A port must reach the same accept/reject outcome; near a
  threshold a deliberate receiver deviation (PORTING.md) can flip one, and
  that has to be argued case by case. The C++ `FrameReceiver` reaches
  ARDOP_Win's outcome on all 297 vectors (frames, accept/reject, quality,
  host data; `tests/frame_receiver_tests.cpp`) with no deviation enabled. The impairment itself is
  reproducible: `ardop::channel::addUpstreamNoise` regenerates every
  `ardop_win_noisy` WAV bit-exactly (and the .NET 3.5 x86 harness makes the
  same files), and `ardop::channel::apply` regenerates `ardop_win_channel`
  exactly on macOS and within 1 LSB elsewhere (libm in the fading and
  frequency shift).
- `ardop_win_noisy/thresholds.json` records, per frame, every whole S:N
  from +25 to −20 dB at which ARDOP_Win decoded (one noise seed per step),
  the pass/fail threshold and isolated failures above it. One realisation
  per step: a regression reference, not a threshold measurement.
