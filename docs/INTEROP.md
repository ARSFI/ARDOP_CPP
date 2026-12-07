# Interop results

ardop-tnc (`cpp`) against [ardopcf](https://github.com/pflarue/ardop)
1.0.4.1.3 (`cf`) and [Pat](https://getpat.io) 1.1.0, run in real time over
loopback sound devices with the scripts in `tools/interop` (how to run
them is in `tools/interop/README.md`). "A" calls or sends; "B" answers or
receives. ARQ cases send 1200 bytes A→B and 600 bytes B→A in one session,
then A disconnects. FEC cases send 400 bytes. Every PASS below had all
bytes delivered intact, except `--disc-mid`, which disconnects partway
through B's data on purpose: there, PASS means both sides reported
`DISCONNECTED`.

## Linux: Raspberry Pi 3B, snd-aloop (2026-12-07)

Debian 13 (arm64). Loopback wired A tx → B rx and B tx → A rx, so each
station hears only the other. ardop-tnc ran with `--audio-backend alsa`.
ardopcf was built from the local fork (`git archive HEAD`).

| Case | cpp → cf | cf → cpp |
|---|---|---|
| ARQ 200MAX | PASS (106 s) | PASS (105 s) |
| ARQ 500MAX | PASS (74 s) | PASS (68 s) |
| ARQ 1000MAX | PASS (52 s) | PASS (52 s) |
| ARQ 2000MAX | PASS (52 s) | PASS (52 s) |
| FEC 4FSK.500.50S | PASS | PASS |
| FEC 4PSK.500.100 | PASS | PASS |
| FEC 8PSK.1000.100 | PASS | PASS |
| FEC 16QAM.2000.100 | PASS | PASS |
| FEC 4FSK.200.50S | PASS (135 s) | PASS |
| PING | PASS | PASS |

ARQ times are from the call to `DISCONNECTED` on both sides. The cpp → cf
2000MAX disconnect was repeated three more times (PASS 3 of 3). Each
pairing was also run three times with `--disc-mid`, where A disconnects
while B is still sending: PASS 3 of 3 each way.

Pat peer-to-peer: Pat A (W1AW) on TNC A runs `connect ardop:///K1ABC`
to Pat B (K1ABC), which listens on TNC B. Each has a message for the
other, and the bandwidth is 500MAX. PASS means both messages arrived and
`pat connect` exited 0.

| TNC A → TNC B | Result |
|---|---|
| cpp → cf | PASS (112 s) |
| cf → cpp | PASS (108 s) |
| cpp → cpp | PASS (114 s) |
| cf → cf (reference) | PASS (89 s) |

Pat logs ardop-tnc as `ARDOP TNC (ARDOP_CPP_0.1.0) initialized`.

The cf → cf run is about 20 s faster because of where each TNC starts
sending. ardopcf sent its message as 8PSK.500.100 from the first frame.
ardop-tnc sent ten 4PSK.200.100 frames and never shifted up. ardop-tnc
does what ARDOP_Win 1.0.2.9 does: it starts at the third mode for the
bandwidth (4PSK.200.100 at 500 Hz) and shifts up only after two ACKs
above the threshold (`Gearshift_9`, checked step by step against the VB
in `ardop_win_arq`). Pat's short B2F exchanges rarely give it that run.
ardopcf has its own gear shifting.

## macOS: BlackHole 2ch (2026-12-07)

Both TNCs share one BlackHole device, so each one also hears itself.

| Case | cpp → cf | cf → cpp |
|---|---|---|
| ARQ 200MAX | PASS | PASS |
| ARQ 500MAX | PASS | PASS |
| ARQ 1000MAX | PASS | PASS |
| ARQ 2000MAX | 4 of 7 PASS (see Findings) | PASS |
| ARQ 2000MAX `--disc-mid` | 3 of 3 PASS | 3 of 3 PASS |
| FEC 4FSK.500.50S | PASS | PASS |
| FEC 4PSK.500.100 | PASS | PASS |
| FEC 8PSK.1000.100 | PASS | PASS |
| FEC 16QAM.2000.100 | PASS | PASS |
| FEC 4FSK.200.50S | timed out at 120 s (352/400) | timed out at 120 s (240/400) |
| PING | PASS | PASS |

4FSK.200.50S is not a failure. At about 2 bytes a second with repeats,
400 bytes need more than the 120 s that run allowed; on the Pi, with
300 s, it passes.

Pat was tested on the Pi only.

## Windows: in place of ARDOP_Win in Winlink Express

Winlink Express starts `ARDOP_Win.exe TCPIP <port> <address>` from its
own install folder. The Windows package's `bin` has a launcher of that
name (`apps/ardop-win-launcher`) and `use-ardop-cpp.ps1`, which puts it in
an install and takes it out again:

```powershell
& 'C:\ardop-cpp\bin\use-ardop-cpp.ps1' -Install 'C:\RMS Express', 'C:\RMS Express 2'
& 'C:\ardop-cpp\bin\use-ardop-cpp.ps1' -Restore 'C:\RMS Express', 'C:\RMS Express 2'
```

`-Install` keeps the install's own `ARDOP_Win.exe` as
`ARDOP_Win.exe.before-ardop-cpp` (once), copies the launcher in and
writes `ardop-cpp.target` naming the program to start (`-Program`;
default `ardop-gui.exe` beside the script). The launcher starts it with
Winlink Express's arguments and `--data-dir <the install folder>`, so
each install keeps its own `ARDOP_Win TNC.ini` (the same file ARDOP_Win
uses, so its sound devices carry over) and `Logs` (`ARDOP_TNC_<date>.log`),
as ARDOP_Win does. The program runs in a job object: if Winlink Express
ends the launcher, the program ends too. `-Restore` copies the original
back and removes `ardop-cpp.target`; the INI and logs stay. Both refuse
while ARDOP_Win or ardop-cpp runs. CI runs the pair in a stand-in folder.

ardop-cpp does not yet write ARDOP_Win's `ARDOP_WinTNC_ARQSession_*.log`
session statistics (`LogStats`).

## Findings

### Fixed in the port

- **The host `PING caller>target sn q` notice was missing.**
  Upstream's `DemodDecode4FSKPing` sends it when a Ping decodes in DISC
  with LISTEN on. ardopcf's host showed nothing when it pinged ardop-tnc.
  `Modem::frameReceived` now sends it (`tests/fec_tests.cpp`).
- **ardop-tnc could not use ALSA devices on a PipeWire system.**
  miniaudio prefers PulseAudio/PipeWire, and snd-aloop's plug PCMs are
  only visible through ALSA. `--audio-backend <name>` picks the backend
  (names compared ignoring case and punctuation).

### Open (not a port bug): ardopcf on macOS sometimes misses a quick reply

In 3 of 7 Mac runs where ardop-tnc called at 2000MAX, the session did not
close cleanly. ardopcf never decoded the DISC ardop-tnc sent after the
host's DISCONNECT. ardop-tnc then did what ARDOP_Win does: five DISC
repeats, then `STATUS END NOT RECEIVED CLOSING ARQ SESSION WITH K1ABC`
and `NEWSTATE DISC` (with no `DISCONNECTED`, as upstream). ardopcf stayed
in IDLE until its own ARQ timeout. The data in those runs was delivered
intact.

What one failed run's recordings show (`--write-wav` on ardop-tnc, `-w`
on ardopcf, run through `ardop-decode`):

- ardop-tnc was the IRS and ardopcf the ISS. ardop-tnc ACKed ardopcf's
  last data frame 340 ms after it ended. That DataACK is clean in
  ardopcf's own receive recording (quality 97), but ardopcf's log shows no
  decode of it, and ardopcf repeated the frame.
- The host's DISCONNECT had arrived by then, so ardop-tnc answered the
  repeat with DISC. As upstream does, it skipped decoding the frame
  (`CheckForDisconnect` in the IRS intercept), so the DISC started about
  260 ms after the frame ended. It is also clean in ardopcf's recording
  (quality 96), and ardopcf missed it too.
- From there, ardop-tnc's DISC repeats and ardopcf's data repeats
  overlapped on the shared device (S:N −13 and −7 dB in ardopcf's
  recording) until ardop-tnc's five tries ran out.

So the DISC is not special: ardopcf on macOS sometimes misses a frame
that starts soon after it stops transmitting, and in the failed runs that
happened during the disconnect. In two runs that passed, ardopcf's log
shows one or two repeated data frames, the same miss recovered; in the
failed runs it repeated 16 to 20 times. ardopcf's macOS audio stops
capture while it transmits; once playback has drained, `StartCapture()`
discards the buffered input and goes back to leader search, so the start
of a quick reply can be lost there. This is a likely cause, not a proven
one.

Evidence that ardop-tnc's side is right:

- Its reply timing is upstream's (100 ms `intARQDefaultDlyMs`). Its
  control frames were the same length (390 to 400 ms) in passing and
  failing runs.
- `interop.py arq --disc-mid` disconnects while B is still sending, so the
  DISC must answer a data frame. It passed 3 of 3 runs each way on both
  the Pi and the Mac, and in every cpp → cf run ardopcf decoded the first
  DISC.
- On the Pi, where each TNC has its own loopback device, the cpp → cf
  2000MAX disconnect passed 4 of 4 times. ardopcf decoded the first DISC
  each time (there it answered an IDLE).

ARDOP_Win against ardopcf on macOS would confirm it, since upstream sends
the same frames at the same times. That test has not been run.

Related difference, not a bug in either: when END never comes, ardopcf
sends `DISCONNECTED` to its host. ARDOP_Win (1.0.2.9, and still in
current upstream's `FinishUnansweredDisconnect`) sends only the STATUS
line and `NEWSTATE DISC`, and ardop-tnc follows upstream. `interop.py`
waits for `DISCONNECTED`, so it reports these runs as FAIL, which is
right: the link did not close cleanly.

### Behaviour the scripts allow for

- ardopcf as IRS does not answer the next data frame with DISC after its
  host's DISCONNECT, as ARDOP_Win does. It keeps ACKing until the ISS
  runs out of data and goes IDLE. In the cf → cpp `--disc-mid` runs,
  ardop-tnc sent four more data frames after ardopcf's DISCONNECT, so
  those disconnects took about 25 s against about 10 s for cpp → cf.
- ardopcf drops data its host queued before an incoming call, so the
  answering host queues its data after `CONNECTED`.
- The data port is a separate socket, so FEC data is sent only after the
  TNC reports it queued (`BUFFER n`); otherwise `FECSEND` can start with
  nothing to send.
