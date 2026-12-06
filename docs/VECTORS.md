# Test-vector format v1

Shared by this repo and SwiftARDOP. The plan is to move the corpus into its
own `ardop-vectors` repository once the ARDOP_Win harness (M1) produces it.
Until then it lives in `tests/vectors/`.

## Layout

```
tests/vectors/<source>/<FRAME_NAME>.wav    12 kHz, 16-bit, mono PCM
tests/vectors/<source>/<FRAME_NAME>.json   sidecar
```

`<source>` is `ardop_win` (authoritative, from the M1 harness), `swiftardop`,
`ardop` (this port) or `ardopcf` (interop reference only).

## Sidecar fields

| Field | Type | Required | Meaning |
|---|---|---|---|
| `frameName` | string | yes | Upstream frame name, e.g. `4FSK.200.50S.E` |
| `frameType` | integer | yes | Frame type byte |
| `sessionIdentifier` | integer | yes | Session ID byte used to encode |
| `payloadHex` | string | yes | Payload, uppercase hex |
| `payloadLength` | integer | yes | Payload length in bytes |
| `sampleRate` | integer | yes | Always 12000 |
| `source` | string | yes | Generator, version and options |
| `recorded` | string | yes | ISO date |
| `upstreamCommit` | string | from v1 harness | ARSFI/ARDOP commit of the generating code |
| `leaderMs`, `driveLevel` | integer | from v1 harness | Encoder settings |
| `expected` | object | from v1 harness | Expected decode: `frameType`, `payloadHex`, `quality` range, `rsCorrections` |
| `notes` | string | no | Free text, e.g. "append silence before streaming" |

The 10 `ardopcf` captures (recorded 2026-11-11 for SwiftARDOP) have the
required fields only.

## Comparison rules

- Decoded frame type, payload bytes and accept/reject decisions: **exact**.
- Encoded waveforms: relative RMS error ≤ 1e-6 against the reference (the
  1.0.2.9 build ran on the x87 legacy JIT, so bit-exact samples are not
  guaranteed); sample count exact.
- Quality figures: within the range in `expected.quality`.
