# Interop results

ardop-tnc and ardop-gui (`cpp`) against ARDOP_Win 1.0.2.9 (`win`),
[ardopcf](https://github.com/pflarue/ardop) 1.0.4.1.3 (`cf`) and
[Pat](https://getpat.io) 1.1.0, all in real time.

- **2026-12-07:** loopback sound devices, run with the scripts in
  `tools/interop` (how to run them is in `tools/interop/README.md`).
- **2026-12-08:** real USB sound cards wired through an IONOS HF channel
  simulator, with Winlink Express and MacWinlink as the hosts as well as
  the scripts.

In the `tools/interop` tables, "A" calls or sends; "B" answers or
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

ardop-cpp writes ARDOP_Win's `ARDOP_WinTNC_ARQSession_<yyyyMMdd>.log`
session statistics (`LogStats`, with "Accum Stats" on, the default) to the
same `Logs` folder, in the format hf-modem-bench pairs with Winlink Express's
session logs. Its time-tagged lines always use `-` in the date and only the
version's numbers in the brackets (`2026-12-08 14:03:11 [1.0.0] ...`), and the
Session Bandwidth line names `ARDOP_CPP Virtual TNC Ver:` (docs/PORTING.md).

## Windows: against ARDOP_Win 1.0.2.9 in Winlink Express (2026-12-08)

**Setup:**
- Two Winlink Express 1.8.6.5 installs on one Windows PC, each with its
  own USB sound card.
- The two sound cards are wired through an IONOS HF channel simulator: a
  3 kHz channel with no fading and white Gaussian noise (WGN) at 40 dB and
  at 10 dB S:N.
- Station 2 calls station 1 peer-to-peer and sends ten messages, each
  with a 5 KB attachment, within 30 minutes.
- Both stations used 2000 Hz (`ARQBandwidth=2000MAX`). ardop-cpp was the
  Windows package at 2b4209f, so before the receive guard below. It ran
  as ardop-gui through the launcher above.

| Sender → receiver | WGN 40 | WGN 10 |
|---|---|---|
| win → win (reference) | 10/10, 1,717 b/s per message | 8/10 in 30 min, net 154 b/s |
| cpp → win | 10/10, 1,717 b/s per message | 8/10 in 30 min, net 155 b/s |
| win → cpp | 10/10, 1,717 b/s per message | 7 delivered, then 1 damaged; session dropped |
| cpp → cpp | 5 delivered at 1,714–1,716 b/s, then 1 damaged; session dropped | 8/10 in 30 min, net 155 b/s |

- **Compatibility:**
  - Every pairing connected, changed over and moved mail at both noise
    levels, at the reference's speed.
  - Every pairing chose the same modes: 16QAM.2000.100 at 40 dB and
    4PSK.500.100 at 10 dB.
  - Each TNC rated the other's signal as it rated its own: ACK quality
    37–40 at 40 dB, with no NAKs.
- **Delivered data:** every delivered attachment was byte-identical to
  the one sent.
- **The two damaged messages:** both had ardop-cpp receiving, and
  Winlink's own checks caught both. The cause is ARDOP 1's CRC, and
  ARDOP_Win 1.0.2.9 would have accepted the same blocks (see Findings).

## Mac ↔ Windows through the channel simulator (2026-12-08)

**Setup:**
- A MacBook Air (macOS) with a USB sound card took station 2's place on
  the same simulator, at WGN 40 and 10, against station 1 above.
- The Mac's output level was not calibrated to the bench, so the actual
  S:N may have been better than the setting.

**MacWinlink 1.0.0 with its bundled ardopcf 1.0.4.1.3,** sending
peer-to-peer to Winlink Express at station 1:
- Mail went one way, Mac → Windows: Winlink Express could not import
  peer-to-peer messages to send the other way.
- ardop-cpp was the Windows package at 54e9dde, with the receive guard.

| Station 1 TNC | WGN 40 | WGN 10 |
|---|---|---|
| ARDOP_Win 1.0.2.9 | PASS: 2 messages, 9,163 B in 3:49 | PASS: 1 message, 4,558 B in 1:49 |
| ardop-cpp (ardop-gui) | PASS: 2 messages, 9,133 B in 2:33 | PASS: 1 message, 4,570 B in 8:01 |

Every attachment arrived byte-identical.

**ardop-tnc on macOS against ardop-tnc.exe at station 1,** both driven by
`tools/interop` over SSH-forwarded host ports:
- The macOS ardop-tnc was a universal build of the code now on main,
  with the receive guard.
- ARQ sends 1200 bytes and 600 back in one session. FEC sends 1200 bytes.
- "Mac → Win" means the Mac calls or sends.
- Times run from the call to `DISCONNECTED` on both sides (ARQ), or are
  the send (FEC).

| Case | WGN | Mac → Win | Win → Mac |
|---|---|---|---|
| PING | 40 | PASS (S:N 25, quality 98) | PASS |
| PING | 10 | – | PASS |
| ARQ 2000MAX | 40 | PASS (56 s) | PASS (69 s) |
| ARQ 2000MAX | 10 | PASS (61 s) | PASS (120 s) |
| ARQ 500MAX | 40 | PASS (89 s) | PASS (83 s) |
| ARQ 500MAX | 10 | PASS (103 s) | PASS (135 s) |
| FEC 16QAM.2000.100 | 40 | PASS (16 s) | PASS (16 s) |
| FEC 4PSK.500.100 | 10 | PASS (94 s) | PASS (95 s) |

On macOS, a program started over SSH gets no microphone (TCC denies
it). The Mac's ardop-tnc was therefore wrapped in an ad hoc signed app
bundle with a microphone usage string, and started with `open`.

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

### ARDOP 1's CRC can pass a damaged block (guarded in the port)

The two damaged Winlink messages on the Windows bench were both blocks
with errors the CRC cannot see.
- **win → cpp, WGN 10:** six symbol errors in one 4PSK carrier.
- **cpp → cpp, WGN 40:** two bit errors exactly 1,016 bits apart. One
  turned the count byte from 128 into 129, so a CRC byte reached the host
  as data.

**Why the CRC misses them:**
- Upstream's CRC-16 polynomial (`&H8810`, shared with ardopcf) is in
  effect a 12-bit check.
- ARDOP_Win 1.0.2.9 trusts it before Reed-Solomon, so it would accept the
  same blocks from the same audio.
- ardopcf (since 1.0.4.1.3) and ARSFI's 1.0.3.x tree run Reed-Solomon
  first.

**The guard:** ardop-tnc and ardop-gui now also check that a block whose
CRC passes is a Reed-Solomon codeword. It only changes what is received,
and is documented in `docs/PORTING.md`. It was in every ardop-cpp
station of the 2026-12-08 Mac ↔ Windows runs. The ten-message bench runs
above have not been repeated with it.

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
the same frames at the same times. That test has not been run in this
form. On 2026-12-08, MacWinlink's ardopcf on macOS, with its own USB sound
card, completed every session with both ARDOP_Win 1.0.2.9 and ardop-cpp
(above). But there ardopcf was the caller, not the case that failed here.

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
