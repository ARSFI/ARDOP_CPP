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

## Sidecar fields

| Field | Type | Meaning |
|---|---|---|
| `formatVersion` | integer | `1` (absent in the older `ardopcf` sidecars) |
| `frameName` | string | Upstream frame name, e.g. `4FSK.200.50S.E`; control frames with a parameter add it (`DataACK_Q80`) |
| `frameType` | integer | Frame type byte |
| `kind` | string | `data`, `data-rs-correctable`, `data-rs-excess` (a data frame with bytes corrupted in every RS block before modulation: at the correction limit, or one past it), `control` (short 2-byte frames, ACK/NAK) or `special` (ID, ConReq, ConAck, Ping, PingAck) |
| `sessionIdentifier` | integer | Session ID used to encode. ARDOP_Win's unconnected/FEC session ID is **0xFF** (`InitializeConnection`); ardopcf's FEC frames use 0x3F. |
| `payloadHex`, `payloadLength` | string, integer | Application payload (data frames); empty for control frames |
| `encodedHex` | string | Bytes handed to the modulator (header, data, CRC, RS parity) |
| `sampleRate`, `sampleCount` | integer | 12000; samples in the WAV |
| `samplesSha256` | string | SHA-256 of the 16-bit little-endian samples, for bit-exact comparison |
| `leaderMs` | integer | Leader length (240 ms = 12 symbols) |
| `parameters` | object | Modulation, carriers, baud, data/RS lengths, or the control frame's arguments. RS variants add `rsBlocks`, `byteErrorsPerBlock`, `corruptedOffsets` (indexes into `encodedHex`, each XOR 0x5A) and, for `data-rs-correctable`, `nominalCorrectablePerBlock` |
| `source`, `recorded`, `upstreamCommit` | string | Generator, runtime and ARSFI/ARDOP commit; ISO date |
| `expected` | object | What ARDOP_Win's own receiver reported: `decodeOK`, `statusText` (the window's "Rcv frame" label), `quality` (the figure `Update4FSKConstellation`/`UpdatePhaseConstellation` posts), `lastRcvdFrameQuality`, `hostData` (hex of what reached the host, e.g. `464543…` = "FEC" + payload) |
| `notes` | string | Free text |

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
