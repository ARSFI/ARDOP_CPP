# Interop runs

Two ARDOP TNCs on a loopback sound device, each driven over its TCP host
interface: ardop-tnc (`cpp`) against itself or against
[ardopcf](https://github.com/pflarue/ardop) (`cf`), and
[Pat](https://getpat.io) peer-to-peer over either. These are manual checks
(real time, real sound devices); the unit tests cover the same paths on a
virtual clock.

| Script | What it does |
|---|---|
| `interop.py` | One case: `arq` (call, data both ways, disconnect), `fec` (FECSEND to the other), or `ping`. Prints `RESULT ... PASS/FAIL`. `arq --disc-mid` disconnects while B is still sending, so A's DISC answers a data frame. |
| `pat_p2p.py` | Pat A (W1AW) on TNC A dials Pat B (K1ABC) on TNC B; each has a message for the other. PASS when both arrive. |
| `pi-matrix.sh` | The whole matrix on Linux: ARQ at 200/500/1000/2000 MAX both ways, disconnect repeats (`disc`, `discmid`) with both TNCs recording, FEC in five modes, PING, Pat for all four TNC pairings. `CASES=<group>` runs one group. |

The host that answers queues its data after `CONNECTED` (ardopcf drops
data queued before an incoming call), and FEC data is sent only once the
TNC reports it queued (`BUFFER n`): the data port is a separate socket.

## macOS (BlackHole)

Both TNCs share one BlackHole 2ch device (each hears itself too, which the
protocol ignores while it transmits).

```bash
python3 tools/interop/interop.py --a cpp --b cf --cf /path/to/ardopcf \
    --device "BlackHole 2ch" --logdir /tmp/run arq --bw 500MAX
```

## Linux (snd-aloop)

`sudo modprobe snd-aloop`, then wire the loopback so each station hears
only the other, in `~/.asoundrc`:

```
pcm.ardopA_tx { type plug; slave.pcm "hw:Loopback,0,0"; hint.description "ARDOP A TX" }
pcm.ardopB_rx { type plug; slave.pcm "hw:Loopback,1,0"; hint.description "ARDOP B RX" }
pcm.ardopB_tx { type plug; slave.pcm "hw:Loopback,0,1"; hint.description "ARDOP B TX" }
pcm.ardopA_rx { type plug; slave.pcm "hw:Loopback,1,1"; hint.description "ARDOP A RX" }
```

ardopcf takes the ALSA names (`ardopA_tx`); ardop-tnc needs
`--audio-backend alsa` (miniaudio otherwise prefers PulseAudio/PipeWire)
and lists them by description (`ARDOP A TX`). `pi-matrix.sh` expects the
layout under `~/ardop-interop` that its header describes.

## Looking at the audio

`ardop-tnc --write-wav <dir>` records what the TNC hears (`rx-*.wav`, one
per codec start) and every frame it sends (`tx-*-<n>-<frame>.wav`), at
12 kHz; ardopcf's `-w`/`-T` do the same (`interop.py --cf-args=-w`).
`ardop-decode` runs any recording (any rate, first channel) through the
receiver and prints each leader, frame type and decode:

```bash
build/debug/tools/decode/ardop-decode --session W1AW K1ABC --iss rx-20261207-130000.wav
```

Frames sent inside an ARQ session carry its session ID, so give the two
calls (caller first) to find their types; `--iss` limits the types to those
an ISS or IDLE station listens for.

## Results

See `docs/INTEROP.md`.
