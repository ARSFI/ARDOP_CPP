# Porting log: ARDOP_Win → ardop (C++)

**Upstream:** [ARSFI/ARDOP](https://github.com/ARSFI/ARDOP) (private), `ARDOP_Win/`
(VB.NET, Phil Sherrod). Local clone: `~/Developer/Winlink/ARDOP`.

**Base release: ARDOP_Win 1.0.2.9, commit `bc11cb3` (2026-07-20)**, the last
classic-only release and the same base SwiftARDOP uses. It is also the base
`ardop::kUpstreamVersion` / `kUpstreamCommit` report (set in the top-level
`CMakeLists.txt`). Port from that tree, not from `main`, which has
laboratory changes inside classic functions:

```bash
mkdir -p /tmp/ardop-1029 && git -C ~/Developer/Winlink/ARDOP archive bc11cb3 ARDOP_Win | tar -x -C /tmp/ardop-1029
```

**Readable reference:** SwiftARDOP (`~/Developer/XCode/SwiftARDOP`,
ARSFI/SwiftARDOP) already ports most classic routines with every quirk below.
Read the VB first, then the Swift, then write the C++. SwiftARDOP is frozen
at classic parity; this file now carries its porting tables.

**Not ported until upstream freezes them:** OFDM, LDPC, negotiation, reliable
sessions, Burst, guarded startup, high latitude, crest reduction (everything
after `bc11cb3`, 1.0.3.x). See "Upstream watch items".

## Numeric model of the 1.0.2.9 build

From `ARDOP_Win.vbproj` at `bc11cb3`:

| Setting | Value | Consequence for the port |
|---|---|---|
| Target framework | .NET Framework **3.5**, `PlatformTarget` x86 | Run by the 32-bit legacy JIT, which uses x87 floating point. Windows sets x87 to 53-bit precision, so results normally match IEEE double, but double rounding and extended exponent range are possible in long expressions. Waveform comparisons use a tolerance (see docs/VECTORS.md); decoded bytes and decisions must match exactly. |
| `Option Strict` | **Off** | Double → Integer/Short/Byte assignments convert implicitly with **ties-to-even** rounding. Use `ardop::vb::cint/cshort/cbyte` at every such site; `-Wconversion` reports the ones missed. |
| `RemoveIntegerChecks` | true in Debug only; **checks on in Release** | Integer overflow throws `OverflowException` in the shipped build. C++ signed overflow is undefined: widen, or clamp with a recorded deviation, wherever upstream could overflow. |
| `Optimize` | true | – |

## File map (bc11cb3)

| ARDOP_Win file | Lines | C++ module | Milestone | Status | Swift reference |
|---|---:|---|---|---|---|
| `DemodulateDecode12K.vb` | 3710 | core | M2 | Done for the classic modes. Receive front end done (`demodulator.*`): Goertzel variants, `SearchFor2ToneLeader3`, `MixNCOFilter`/`FSMixFilter2000Hz`, `Filter75Hz`/`EnvelopeCorrelator`, symbol framing, `AcquireFrameSyncRSB`, `Acquire4FSKFrameType`/`MinimalDistanceFrameType`; matches `ardop_win_trace` stage by stage on all 297 WAVs. `DecodeFrame` with the 4FSK bodies (`demodulator_fsk.cpp`: ConReq, Ping, ID, ConAck, PingAck, 50/100 baud data on 1-4 carriers, 600 baud with its block memory) and the PSK/16QAM bodies (`demodulator_psk.cpp`: `DemodPSK`/`Demod16QAM`, `Track1CarPSK`, `CorrectPhaseForTuningOffset`, `DecodePSKData`/`Decode16QAMData` with their memory ARQ, `UpdatePhaseConstellation`'s quality) match all 284 traced decodes: ok, data and quality. Driven by `FrameReceiver` (see `ARDOPprotocol.vb`). **Done.** `CorrectRawDataWithRS` in `frame_decoder.*` | Goertzel, ReceiveFrontEnd, FSK/PSK demodulators, LeaderAcquisition, FrameReceiver, FrameDecoder, ControlFrames |
| `EncodeModulate.vb` | 1777 | core | M2 | Byte encoders (`frame_encoder.*`) and modulators/transmit filters (`modulator.*`) done, bit-exact on all 137 vectors; `Mod4FSKFrameID` and CW ID not started | FrameEncoder, FSKFrameIdentifierModulator, FSKTransmitFilter, PSKModulator, ControlFrames, CWIdentifier |
| `FrameInfo.vb` | 497 | core | M2 | Done (`frame_info.*`) | FrameCatalog |
| `ReedSoloman8.vb` | 903 | core | M2 | Done (`reed_solomon.*`): encoder, and a literal decoder that matches RSDecode on all 999 `rs-table` cases (35 of them upstream miscorrections past t). `CorrectRawDataWithRS` in `frame_decoder.*` | ReedSolomon (correction never validated in Swift; validate here against M1 vectors). Keep the Rockliff notice. |
| `FFT.vb` | 406 | core | M3 | Replaced (`fft_ooura.*`, from 1.9.0.595's `FFTOoura.vb`): `FFT.vb`'s routine is Murphy McCauley's and states no licence; Takuya Ooura's permits any use.  Same sign convention and output to rounding; a deliberate deviation from 1.0.2.9 | – |
| `Globals.vb` | 856 | core / protocol | M2 | Partly done: `vb.hpp` (VB numeric semantics), `crc.*` (CRC16), `callsign.*` (callsign/grid packing, syntax check) | CRC16, CRC8, Callsign |
| `ARDOPprotocol.vb` | 2368 | protocol | M3 | `ProcessNewSamples`/`DiscardOldSamples` done in core (`frame_receiver.*`, M2): the receive state machine, with the protocol's decisions (FECSend discard, the four intercepts before a decode: IRS disconnect, host BREAK, and in IRStoISS a data frame answered with BREAK and an ACK turning over to ISS (until 2026-12-07 the IRStoISS two ran after a full decode, which filled the memory ARQ with the repeated frame: review 2026-12-07 I1), FEC/ARQ dispatch) behind `FrameReceiver::Listener`. It reaches ARDOP_Win's outcome on all 297 vectors and the 10 ardopcf captures. Protocol skeleton done (`protocol/*`, M3 slice 2): `SetARDOPProtocolState`, `Listen`, `Monitor`, `ResetReceiveBuffersAfterCodecRestart`, the outbound queue (`AddDataToDataToSend`, `GetDataFromQueue`, `RestoreDataToQueue`, `ClearDataToSend`, `RestoreBuffer`), `GetNextFrame` dispatch, `PollARQTimeout`, `ComputeInterFrameInterval` and the timers (`tmrSendTimeout`, `tmrIRSPendingTimeout`, `tmrFinalID`) on the poll tick. FEC and unconnected frames done (`protocol/modem_fec.cpp`, M3 slice 3): `StartFEC`, `GetNextFECFrame`, `Abort`, `SendID` (with `CWID`), `SendPING`, the FEC/ARQ receive dispatch, `ProcessRcvdFECDataFrame`, `ProcessUnconnectedConReqFrame`, `ProcessPingFrame`, `AddTagToDataAndSendToHost`, `IsCallToMe`; the sender matches all 48 `ardop_win_fec` cases frame by frame and the receiver hands the host the same data as ARDOP_Win on all 297 vectors. ARQ engine ported (`protocol/modem_arq.cpp`, M3 slice 4): `ProcessRcvdARQFrame` in every state, `SendData`, `IRSNegotiateBW`, `SendARQConnectRequest`, `GetNextARQFrame`, `CancelPendingARQConnection`, `CalculateOptimumLeader`, `GetNextFrameData`, `ComputeQualityAvg`, `Gearshift_9`, `CheckForDisconnect`, `Send10MinID`, `Break`, and the intercepts before a decode; checked end to end with two modems in memory (`tests/arq_tests.cpp`), over the channel simulator (`tests/arq_channel_tests.cpp`, M3 slice 6: frames and ACKs lost in fades, NAKs and a shift down in noise, Watterson fading, frequency offset and clock error, with SwiftARDOP's remaining `ARQSessionTests`) and step by step against the unmodified VB (`ardop_win_arq`, M3 slice 5: 12 scripted exchanges, 253 steps, 126 frames bit-exact with upstream's `strLastWavStream` labels (`DataACK_Q87`, `ConAck500_310 ms`, `ConReq500M_W1AW>K1ABC`); every host command, host data block and state field agrees except 17 field differences, all from the adopted IRS ConAck and ABORT fixes and listed in `tests/arq_conformance_tests.cpp`; `IRSNegotiateBW` for all 64 setting/ConReq pairs and `GenerateSessionID` exact) | ARQEngine (incl. the Main.vb MainPoll/SendFrame parts) |
| `BusyDetector.vb` | 180 | core | M3 | Done (`busy_detector.*`, with `UpdateBusyDetector`'s spectrum and tune lines): all 72 `ardop_win_busy` cases match block by block (raw and held decision; the averages within 1e-9, 99.8 % bit-exact). The DISC-only BUSY TRUE/FALSE messages are in `Modem` (slice 2) and follow the vectors' decisions through the whole capture path | BusyDetector |
| `Main.vb` (status/monitor, capture handler, MainPoll) | 2411 | protocol / apps | M3, M5 | Protocol half done (`protocol/modem.*`): `ProcessCapturedData` (no capture while playing, receive, busy), `UpdateBusyDetector` with BUSY TRUE/FALSE, `MainPoll` (playback end, PTT, the repeat branches with VB `Rnd`), `SendFrame`, `CreateWaveStream`, `PlaySoundStream`, `AbortSoundStream`, `KeyPTT`, codec start/stop state. Status queue done as the monitor feed (`protocol/monitor.*`, M3 slice 7): typed events posted where upstream queues `queTNCStatus` (lblState, lblOffset, lblRcvFrame with DecodeFrame's labels, lblXmtFrame with `strLastWavStream`, lblQuality and the constellation symbols, mnuBusy activity and Channel Busy, waterfall/spectrum lines with the tuning-line colours, prgReceiveLevel with its 5-block cadence and 0.9 decay). Graphics and status poll done as `src/display` (M5 slice 1, no Qt): `UpdateWaterfall` (circular rows, newest on top; drawn finer than upstream, see the `UpdateWaterfall` / `UpdateSpectrum` resolution row), `UpdateSpectrum` (smoothing, fast-attack slow-release scale; drawn as a trace), `Update4FSKConstellation`/`UpdatePhaseConstellation` plots, `pnlWaterfall_MouseClick` TUNE offset, and `tmrPoll`'s label and colour rules (lblState by state, lblRcvFrame Khaki/LightGreen/LightSalmon, lblXmtFrame, prgReceiveLevel bands, mnuBusy). The form done in Qt (`apps/ardop-gui`, M5 slices 2 and 4): the engine on a worker thread (`EngineThread`, `EventQueue`), the labels, receive level, waterfall/spectrum and constellation painted from `src/display`, the Graphics menu, Send ID Frame / 50 Baud Two tone Test / CWID (FSK) / Abort with upstream's confirmations and enabling, the waterfall click's TUNE to the host; File > Virtual TNC Setup (`SetupDialog` over `tnc::Setup`, slice 5), About and Close; the Logs menu; the Graphics mode and the window's Top/Left (and, the port's, its Width/Height) kept in the INI file. Test mode, the T>R latency label, statistics and device recovery not ported | Monitor, ARDOPModem |
| `HostInterfaceNoIPWorks.vb` | 1430 | host | M4 | `ProcessCommandFromHost` and `CheckGSSyntax` ported (`host/command_processor.*`, M4 slice 1): every command, its replies and faults, checked step by step against the unmodified VB (`ardop_win_host`: 50 cases, 359 steps; wire text, settings, state, queue and frames agree, apart from the three exception cases and one adopted ABORT fix listed in `tests/host_tests.cpp`). The TCP link ported (`host/host_link.*`, `host/tcp_server.*`, M4 slice 2): `EnableHostLink`, `tmrTCPListen_Elapsed`, `objTCPIPCmd_OnDataIn`/`objTCPIPData_OnDataIn` framing, `SendCommandToHost`, `SendDataToHost`, `HostConnected`, `TerminateHostLink`; serial and Bluetooth (unfinished upstream) are not ported | ARDOPHostInterface (behaviour); TCP is new here. Spec: `ARDOP_Win/Documentation/ARDOP TNC Interface Specification.pdf` |
| `Channel.vb` | 162 | tools/tests | M2 | Done (`tools/channel`, test-only): reproduces upstream's noise bit-exactly with VB `Rnd`; fading, offset and clock error ported from SwiftARDOP | ARDOPChannel (with Watterson fading, offset, clock error) |
| `WaveTools.vb` | 330 | tools/tests | M1 | Partly done (`tests/support/wav.hpp` reads vectors; `tools/ardopwin-harness` writes them) | – |
| `Main.vb` DirectSound, `PortAudioVB.vb`, `CMedia.vb` | – | audio | M4 | Replace. M4 slice 3: the `AudioPort` interface with start/stop, and `PacedAudioPort` (null audio, and an in-memory loopback pair on any clock); the headless TNC (`apps/ardop-tnc`: `Engine` runs the host sockets, capture, playback and `MainPoll` on one thread; `Main_Load`'s `TCPIP <port> <address>` command line and `InitializeFromIni`'s INI keys; `tmrStartCODEC`; the drive level applied as DirectSound's volume law). The sound card (M4 slice 4): `DevicePort` on miniaudio (WASAPI/DirectSound/WinMM, Core Audio, PulseAudio/ALSA/JACK), `Resampler` (device rate to and from 12 kHz), `SpscRing` between the device callbacks and the TNC thread; `StartCodec`/`StopCodec` device selection (`InParen`), `EnumerateCaptureDevices`' `-n` tags, the playback-failure and "10 seconds with no sound card samples" restarts | ARDOPAudio (drive-level law: attenuation = 50 − 0.5·level dB) |
| `Radio.vb` | 2608 | rig | M4 | PTT on a serial port's RTS/DTR done (`rig/radio_ptt.*`, `rig/serial_port.*`, M4 slice 5): `InitRadioPorts`, `PTT`/`PTTRTSDTR`, the 8 s `tmrPTTWatchdog` and its second unkey, `CloseRadio`'s unkey; [Radio] INI keys (`GetRadioSettings`). CAT (`PTTCAT`, frequency, filter, mode, antenna, the Icom/Kenwood/Yaesu/… command sets) and C-Media PTT not ported. The form's PTT and port settings: `apps/ardop-tnc/radio_setup.*` and the GUI's Optional Radio Setup (M5 slice 7) | – |
| `TNCSetup.vb`, `Test.vb`, `About.vb`, `AddNoise.vb`, `Logs.vb`, `Settings.vb`, `INIFile.vb`, designers | – | apps/ardop-tnc, apps/ardop-gui | M5 | `INIFile.vb` and `TNCSetup.vb` done without Qt (M5 slice 3): `IniFile` (`Load`, `Flush`, `GetString`/`GetInteger`/`GetBoolean` with `GetRecord`'s empty-is-missing rule, `WriteRecord`; `applyIni` now reads through it), and `setup.*`: the form's fields, NumericUpDown ranges and combo items, `BasicSetup_Load` (live settings, plus the window's INI-only fields), `OK_Button_Click`'s checks, records and MCB updates, and Main's restart rule (devices changed, or 5 s with no samples) in `Engine::applySetup`; the Graphics menu's records. The dialog itself, `Logs.vb`, `About.vb` and the rest: Qt, slice 5 | ARDOPMonitorUI (drawing rules) |

## Findings from the ARDOP_Win harness (M1, 2026-12-06)

- **Unconnected/FEC session ID is 0xFF** in ARDOP_Win (`InitializeConnection`,
  `Globals.vb`). ardopcf sends FEC with 0x3F. ARDOP_Win's minimum-distance
  frame-type decoder still accepted all ten ardopcf frames.
- **The quality figure lives in the UI.** `Main.UpdatePhaseConstellation`
  and `Main.Update4FSKConstellation` compute the quality returned to the
  decoders (and the ACK/NAK quality) while drawing the constellation. Port
  the arithmetic into core; keep the drawing in the GUI.
- **Start-up order matters.** Before the first decode, `InitializeFromIni`
  calls `ClearTuningStats`, `ClearQualityStats` (which allocates the PSK
  statistics arrays) and `InitializeConnection`. Skipping it makes the
  first PSK quality calculation throw, and upstream swallows the exception.
- **The 600-baud demodulator is not error-free on a perfect channel.** The
  clean 4FSK.2000.600 frames already decode with residual byte errors
  (2–11 data bytes in a block, payload-dependent; RS corrects them, so the
  frames decode). That spends part of the RS margin: ARDOP_Win corrects at
  most 15 (600.E), 20 (600.O) and 24 (600S.E/O) injected errors per block,
  against a nominal 25. Every other classic frame corrects exactly to
  `rsLen \ 2` per block. SwiftARDOP behaves the same. This is an upstream
  property to keep, not to fix: the C++ port must reproduce the same
  accept/reject outcome on the `ardop_win` RS vectors. It also explains
  ARDOP_Win failing ardopcf's `4FSK.2000.600.E` capture.
- **ARDOP_Win's receiver is not monotonic in S:N.** With upstream's own
  pink noise (`ardop_win_noisy`, one seed per 1 dB step), isolated steps
  fail well above a frame's threshold: 16QAM.200.100 is not even detected
  at +25 dB but decodes from +2 dB; 4FSK.2000.600 fails at +9, +11, +16,
  +21 and +25 dB above a +4 dB threshold, and 4FSK.2000.600S never decodes
  five steps in a row. The thresholds otherwise match SwiftARDOP's
  measurements below (4FSK.200.50S −8, 4PSK.200 −3, 16QAM.200 +2 dB).
  Those failures are part of the expected behaviour the C++ receiver must
  reproduce.
- **ARDOP_Win's leader offset is not bit-stable across its own runtimes.**
  `ardopwin-harness trace` on .NET Framework 3.5 x86 (the shipped runtime,
  x87 floating point) and on .NET 10 (SSE2/NEON) gives leader offsets that
  differ in the last bits on 291 of 300 leaders, by at most 2.2e-13 Hz.
  Every later stage is identical: read pointers, the SHA-256 of the mixed
  and filtered samples, frame types and decodes. The trace test therefore
  compares the offset within 1e-9 Hz and everything else exactly.
  `bytLastARQSessionID` is never initialised upstream (0, not 0xFF as
  SwiftARDOP assumes); the C++ default follows upstream and the FEC trace
  depends on it.
- **No classic frame leaves 16-bit PCM.** All 137 harness frames (240 ms
  leader) stay within Int16, so 1.0.2.9's low-16-bit packing in
  `CreateWaveStream` never wraps.
- SwiftARDOP's encoder is bit-identical to ARDOP_Win's for every classic
  data frame. Its decoder matches ARDOP_Win's payloads and quality figures
  (see `tests/vectors/README.md`).

## Sync procedure

The base stays `bc11cb3` until ARSFI ships a new classic release. When
upstream `main` moves:

1. `git -C ~/Developer/Winlink/ARDOP pull`
2. `python3 -I tools/upstream_triage.py` (run from the ARDOP clone; see its header).
3. Review each classic candidate; record adopt / defer / not applicable in
   the triage table below.
4. Record anything in a shipped release that changes classic behaviour
   under "Upstream watch items".

### Triage 2026-12-06: `48f2ae5`…`98f3d21` (1.0.3.3 → 1.0.3.578)

`tools/upstream_triage.py` lists 61 classic candidates. The 40 dated on or
before 2026-11-05 were reviewed for SwiftARDOP (table below). The 21 since
then:

| Upstream change | Decision |
|---|---|
| 2026-11-22 `MinimalDistanceFrameType`: ignore a lone single-copy BREAK, or an ACK in a 2000 Hz session, while the ISS awaits the final ConAck | **Deferred**: changes receive decisions in a classic state. Ask Phil whether it fixes a classic misdecode or only Burst/2000 Hz calls. |
| 2026-11-13 `CreateWaveStream`: reject samples outside Int16 before packing | Not applicable: no classic frame exceeds Int16 (harness-checked). The port's encoder should assert the same. |
| 2026-11-15 `GoertzelRealImagHamming` secondary leader observation; 2026-11-15 `DemodDecode4FSKConReq` RS recheck of recovered control bytes; 2026-11-22 disputed ConAck timing byte; 2026-11-22 `Demod16QAM` paired short-frame recovery | Deferred: acquisition/recovery enhancements, not fixes |
| 2026-11-23 `DecodePSKData` missing-carrier reporting; 2026-11-23 `ProcessNewSamples` leader SNR and data-mode naming | Not applicable: diagnostics and reporting |
| `RestoreBuffer`, `ClearDataToSend`, `ProcessNewSamples` stream handoff and bootstrap, monotonic deadline, `GetNextARQFrame` contact phase and 4.5 s call limit, `tmrSendTimeout_Elapsed`, `tmrFinalID_Elapsed`, `SendARQConnectRequest` final-ID caller, CW element generator, host ARQCALL/Burst | Not applicable: Burst, lock ordering, final-ID and new host features |

The tables below were carried over from SwiftARDOP's PORTING.md
(2026-12-06). Type names are SwiftARDOP's; they apply to the C++ port
unchanged. Add the C++ location to a row once it is ported.

## Deliberate deviations

Labels such as "review 2026-12-07 I4" in this file, in code comments and in
test comments name the findings of a protocol review of that date. The review
itself is not in this repository; what each finding led to is here:

| Label | What it led to | Where |
|---|---|---|
| I1, P1 | In IRStoISS a data frame is answered with BREAK, and an ACK makes the station the ISS, from the frame type alone, before any decode. | `modem_arq.cpp` (`irsToIssFrame`); `tests/protocol_tests.cpp`, `tests/arq_channel_tests.cpp` |
| I2 | Safety departure: a frame still playing 2 s past its length releases PTT and restarts the codec. | `apps/ardop-tnc/engine.cpp`; `tests/tnc_tests.cpp` |
| I3 | A framer reset from inside its own handler (the host was dropped) discards the rest of the read. | `src/host/host_link.cpp`; `tests/host_link_tests.cpp`, `fuzz/fuzz_host_framers.cpp` |
| I4 | Safety departure: with `--keep-listening`, losing the host ends any session and turns LISTEN off. | `Engine::hostLost`, `Modem::abortNow`; `tests/tnc_tests.cpp` |
| P2 | A playback-device failure drops the frame waiting to be repeated, as ARDOP_Win does. | `Modem::playbackDeviceFailed`; `tests/protocol_tests.cpp` |
| P3 | The serial PTT watchdog has a backstop on its own thread. | `src/rig/radio_ptt.cpp`; `tests/rig_tests.cpp` |
| P4 | Each Send menu action tests the menu's gate again on the engine thread. | `Modem::sendMenuEnabled`; `tests/protocol_tests.cpp` |
| P5 | What a host can make the TNC hold is bounded. | `src/host/tcp_server.cpp`; `tests/host_link_tests.cpp` |

Receiver-internal choices that differ from ARDOP_Win.  None changes on-air
bytes, frame selection, timing or host-visible behaviour, except PINGACK
(the first row), which the user decided, and the host command rows (C++
`CommandProcessor`), where upstream throws or names itself.

| Where | Deviation | Why |
|---|---|---|
| C++ `Modem::frameReceived` (PINGACK) | Every PingAck decoded in DISC is reported to the host as `PINGACK sn q`. | Upstream's 5 s window after the last PING repeat compares local `Now` with `Date.UtcNow`, so whether it opens depends on the time zone (always west of UTC, never east of it). Decided 2026-12-07: always report. `tests/arq_channel_tests.cpp` checks a single-try PING. |
| C++ `protocol::Settings`, `tnc::Setup` (ARQ bandwidth default) | With no `ARQBandwidth` in the INI file, and before any host sends `ARQBW`, the ARQ bandwidth is 2000MAX. ARDOP_Win's `InitializeFromIni` defaults to 500MAX. | Decided by the user, 2026-12-08: 2000MAX is the right default for a new install. A saved setting and a host's `ARQBW` are unchanged, and Winlink Express and Pat send `ARQBW` before they connect. `tests/tnc_tests.cpp` checks the default. |
| C++ `host::CommandProcessor` (exceptions) | Where `ProcessCommandFromHost` throws, the port answers: `MYAUX` before any MYAUX gives `MYAUX` (upstream: NullReferenceException on `MCB.AuxCalls`); `DATATOSEND` with a non-numeric parameter gives `FAULT Syntax Err:` (upstream: InvalidCastException from `strParameters = 0`); RADIOCTRLDTR/RTS, RADIOPTTDTR/RTS and RADIOMODEL with no radio (RADIOCTRL FALSE) set the value and reply as with one (upstream: NullReferenceException on `objRadio`). | Upstream swallows the exception in `tmrTCPListen_Elapsed` but leaves the line in its command buffer, so it is parsed again on every read and the command port is jammed until the host reconnects. `tests/host_tests.cpp` lists the three recorded cases. |
| C++ `host::CommandProcessor` (VERSION) | `VERSION` reports `ARDOP_CPP_<version>` (`ARDOP_CPP_1.0.0-BETA.1` on the wire, upper-cased as every reply) unless `HostSettings::versionText` is set (the conformance test sets `ARDOP_Win_1.0.2.9`). | The TNC is not ARDOP_Win; hosts only log the text. Versions: 1.x is ARDOP 1, parity with ARDOP_Win 1.0.2.9; 2.0 is kept for ARDOP 2 (decided by the user, 2026-12-07). |
| C++ `host::CommandProcessor` / `rig::RadioPtt` (rig control) | Of the rig, only PTT on a serial port's RTS/DTR is driven: `RADIOCTRL TRUE`, `RADIOCTRLPORT`, `RADIOCTRLDTR/RTS`, `RADIOPTT` and `RADIOPTTDTR/RTS` re-initialise the ports as upstream's `InitRadioPorts` does, but no CAT is sent (`SetFilter`, `SetDialFrequency`, mode, antenna, `PTTCAT`); with `RADIOPTT CATPTT` the radio is not keyed (logged). `RADIOPTT` also takes a device path (`/DEV/TTYUSB0`), matched to the device's own case. `RADIOCTRL FALSE` unkeys and closes the ports (upstream drops `objRadio` and leaves them open until it is collected). The [Radio] INI keys are read at start whether or not radio control is on (upstream reads them only when it is, so a later `RADIOCTRL TRUE` sees `Nothing`). The watchdog runs on the engine loop, not a timer thread, and its 1 s wait before the second unkey does not block; a backstop thread on the real clock drops the lines 8.5 s after the last key if the engine loop has not (stuck in a device teardown or a blocked log), so a stuck loop cannot hold the radio keyed as upstream's timer thread ensures (review 2026-12-07 P3). Keying a PTT port that failed to open is logged (upstream: NullReferenceException). | Hosts do CAT themselves (Winlink Express, Pat, MacWinlink with SwiftRigControl); RTS/DTR keying is what a headless TNC needs from the rig, and COM names do not exist on macOS and Linux. Replies are upstream's. |
| C++ `host::TcpHostServer` | One thread, non-blocking sockets and `poll()` instead of a 50 ms timer and blocking streams; a reply the socket cannot take at once is queued rather than blocking the TNC. When the host's data connection closes it is closed here too, so the host is no longer `HostConnected` (upstream logs it and keeps the dead stream, so NEWSTATE goes on being "sent"). A new data connection closes the old one (upstream drops the reference). Losing the command connection is reported to the application (`Handler::hostLost`), which decides whether to exit as upstream does. What a host can make the TNC hold is bounded (review 2026-12-07 P5): a command line of more than 64 KiB with no CR drops the host, and so do more than 16 MiB of replies it is not reading (on the data port only that connection closes, as for a failed write); upstream's buffers grow and its writes block instead. | Same bytes on the wire in both directions; the differences are only in how a dead connection is cleaned up. |
| C++ `ardop-tnc` | No window, so the TNC never shows one: `SETUPMENU`, `RADIOMENU`, `DISPLAY` keep their values only. `--keep-listening` keeps the TNC up when the host leaves (ARDOP_Win exits; this is opt-in), with any session ended and LISTEN off until the next host (next row). `--ptt <port>` (with `--ptt-line rts|dtr|both`, default RTS) turns radio control on with that PTT port, as the INI file's [Radio] keys do. Settings are read from an INI file only when `--ini` names one, and are never written back (ARDOP_Win writes its window position on exit). Logs go to stderr or `--log`, not `Logs\ARDOPDebug*.log`. | A headless process; nothing on the air or on the host interface changes. |
| C++ `ardop-gui` (Keep running when the host disconnects) | **Host-visible departure, asked for by the user 2026-12-09.** ARDOP_Win always exits when its host closes the command connection. `ardop-gui` started by the user (no `TCPIP <port> <address>`) now stays up by default, with the `--keep-listening` safety behaviour of the next row, so a MacWinlink or Pat session that ends does not close the TNC window. Setup's Host Interface box has "Keep running when the host disconnects" (on by default), kept as `KeepRunningWhenHostLeaves` in the INI file after upstream's records; ARDOP_Win ignores the record. A host that launches the TNC with `TCPIP <port> <address>` (Winlink Express, through `use-ardop-cpp.ps1` or the launcher) still closes it, whatever the setting; `--keep-listening` still keeps it up. | MacWinlink 1.0.1 and Pat start the TNC once and connect to it per session; before this, every session closed the window. `tnc::exitWhenHostLeaves(hostLaunched, keepRunning)`; `tests/setup_tests.cpp`, `tests/tnc_tests.cpp`. |
| C++ `ardop-tnc` `Engine::hostLost` (`--keep-listening`) | **Safety departure, accepted by the user 2026-12-07 (review 2026-12-07 I4).** When the host's command connection is lost and the TNC stays up, it ends any session at once as ABORT does (`Modem::abortNow`: nothing pending or repeating, queue purged, DISC; a frame already playing finishes) and sets LISTEN off. When a host connects again, LISTEN goes back to what it was. | ARDOP_Win exits when its host goes, which ends a session by silence. A TNC that stayed up as before would go on ACKing data no one receives (the far station sees it delivered), send what a dead host queued, and answer calls for no one. Unlike the host's ABORT, `abortNow` leaves no ABORT flag set in DISC, so the next host's first call is not ended after its ConAck (an upstream quirk kept for ABORT itself). `tests/tnc_tests.cpp` drops the host mid-transfer. |
| C++ `ardop-tnc` `Engine` (playback deadline) | **Safety departure, accepted by the user 2026-12-07 (review 2026-12-07 I2).** A frame still playing 2 s after its own length (its samples at 12 kHz) counts as a stalled playback device: the codec is stopped (which sends `PTT FALSE` or drops the RTS/DTR line first, and goes OFFLINE) and started again 2 s later, as when the device reports a failure. | ARDOP_Win polls DirectSound's play status and turns any failure into an orderly recovery that drops PTT (`Main.vb` `HandlePendingPlaybackDeviceFailure`), and `SendFrame` waits at most 10 s for a sound. Through miniaudio, a device that stops taking samples without reporting it (a USB or Bluetooth output that suspends) would leave the radio keyed by the host with no watchdog, and the modem deaf, for good. No effect on a device that plays: the longest frame (the 5 s two-tone, or an ID with CW ID) ends well inside its deadline. `tests/tnc_tests.cpp` stalls a device mid-frame. |
| C++ `audio::DevicePort` (devices) | CAPTUREDEVICES/PLAYBACKDEVICES list the system's device names without DirectSound's `-XX` GUID suffix (there are no DirectSound GUIDs off Windows). A selection matches on the text in parentheses as `InParen` does, but ignoring case: upstream compares case-sensitively, so a host's CAPTURE (upper-cased like every command) could only match a device whose name is upper case. An empty selection opens the system default device; upstream faults ("not found"). | Hosts that send CAPTURE/PLAYBACK with the device's name or the part in parentheses get the device they named; a TNC with no settings still opens a sound card. |
| C++ `audio::Resampler` | The device runs at its own rate and the port converts to and from 12 kHz (Kaiser-windowed sinc, flat to 4 kHz, 80 dB stopband), the same on every platform; ARDOP_Win opens DirectSound at 12 kHz and Windows converts. | The modem's samples no longer depend on the OS's converter; ARDOP's band is passed within -60 dB of exact (`tests/audio_tests.cpp`). |
| C++ `ReceiveSettings::refine600BaudTiming` (default **off**) | SwiftARDOP's `refine600BaudTiming` (next row), ported as `core::refine600BaudTiming` and applied in `decode4Fsk600Data` when the setting is on. | Decided 2026-12-07: adopt behind a setting, off until checked. Checked the same day: on all 40 600 baud vector WAVs and captures it loses nothing ARDOP_Win decodes (same data) and adds three (`ardop_win_noisy` 600.E at +11 and +25 dB, and the ardopcf 600.E capture ARDOP_Win fails); in the threshold sweep all four 600 baud frames reach +8 dB, 10 of 10 tries at every step above, SwiftARDOP's figure. Default stays off until the user turns it on. |
| C++ `ReceiveSettings::confirmCrcWithParity` (core default **off**; `protocol::Settings` default **on**, so the TNC and GUI use it) | Upstream's 1.0.3.0 check (`8f6ebc5`, a "lab experiment"; ardopcf has done the same since 1.0.4.1.3, `9b07267`), applied to every classic data block: 4FSK in `correctRawDataWithRs`, PSK and 16QAM in `checkCarrier`. A block whose CRC checks is accepted only if it is a Reed-Solomon codeword (`ReedSolomon8::isCodeword` re-encodes its message); otherwise RS must correct it and the corrected block's CRC must check. A count byte larger than the data length also fails the block (1.0.2.9 delivers the CRC bytes as data, or throws). A failed block fails its carrier as any other does: an ARQ frame is NAKed and repeated, and memory ARQ is unchanged. No frame or byte on the air changes. The only effect a peer can see is a failed decode's: a NAK where 1.0.2.9 would have ACKed the frame, almost always because its data was damaged. | Decided 2026-12-08. 1.0.2.9 accepts a block on its CRC before Reed-Solomon, and ARDOP 1's CRC-16 (`intPoly = &H8810`) is weak. It is not CCITT, as its comment says, but x^4·(x+1)^5·(x^7+x^3+x^2+x+1): in effect a 12-bit check with period 1,016. Random symbol errors pass it about 1 time in 3,700, and two bit errors 1,016 bits apart always do. Two such blocks reached Winlink in the 2026-12-08 compatibility runs, and `tests/crc_guard_tests.cpp` has both. **Risk:** a Monte Carlo (`guardsim`, not in this repository) ran random blocks of every data shape with independent byte errors at 0.5–30 %: 200,000 blocks per shape and rate, and 2,000,000 for the three small shapes, 60.8 million in all. The guard never delivered wrong data where 1.0.2.9 delivered the right data, nor anything where 1.0.2.9 failed. Every block it delivered wrong, 1.0.2.9 delivered wrong too: RS miscorrections the CRC misses, in the 16- and 32-byte shapes only (397 blocks; 1.0.2.9 delivered 4,710 wrong). For blocks of 64 bytes and more the guard delivered no wrong data and failed nothing 1.0.2.9 delivered correctly, while 1.0.2.9 delivered wrong data in 0.05–4.2 of every 10,000 blocks it delivered at byte error rates of 0.5–10 %. The guard's one cost is in the small shapes (4FSK.200.50S 16/4, 4PSK.200.100S 16/8, 4FSK.500.100S 32/8): a block with intact data and more than t errors in its parity, which 1.0.2.9 delivers correctly and the guard fails, so ARQ repeats it. For 16/4 that is 0.15 of every 10,000 delivered blocks at 2 % byte errors, 1.1 at 5 %, 4.8 at 10 % and 17 at 20 %; at 5 % its wrong deliveries fall from 0.59 to 0.08 per 10,000. Up to 20 % byte errors, 16/8 loses at most 4.4 and 32/8 at most 1 per 10,000. Delivering wrong data where 1.0.2.9 was right would need such a block, then an RS miscorrection, then the CRC missing the changed data (about 1 in 4,096): never seen. **Cost:** `isCodeword` takes 2.2 µs (16/4) to 7.2 µs (128/64) per block in a release build, and whole frames through the receiver are 0.4–1.8 % slower (16QAM.2000.100: 12.46 → 12.69 ms). **Conformance:** all 248 vector WAVs and captures with a data frame decode the same with the guard on. |
| `ARDOPLeaderSearch` (C++: `Demodulator`) | "20 s since the last good frame-type decode" is measured on the 12 kHz sample clock, not the wall clock. C++: on an injected `Demodulator::Clock`; the frame receiver drives it from the sample count. | Identical in real time; deterministic in tests. |
| `ARDOPFrameTypeDecoder` (C++: `minimalDistanceFrameType`) | Non-matching-copy branches compare the two *minimum* distances. | 1.0.2.9 compared against the distance of the last candidate examined (`dblDistance1/2`), a bug upstream fixed on 2026-10-18 ("could prefer a weaker wrong type or reject a strong second copy"). |
| `ARDOPFSKDemodulator.refine600BaudTiming` | Before a 600 baud frame is demodulated, the data pointer is refined over one symbol period using the tone separation of the first 48 data symbols that carry energy; ties keep the unrefined pointer. | ARDOP_Win's envelope correlator peak is broad (0.3 % across ±8 samples) and the 1500 Hz phase check is ambiguous every 4 samples, so leader framing lands up to ±8 samples off.  Harmless at 50/100 baud; at 600 baud (20-sample symbols) it put ardopcf's own captures at the RS limit and one in two long frames failed.  ardopcf addresses the same weakness with a sliding-DFT tracker and has disabled `Track1Car4FSK600bd`.  Upstream's tracker is kept after the refined start.  Measured in pink noise (2026-11-17): 4FSK.2000.600 decodes from +8 dB with the refinement, +14 dB (600) and +30 dB (600S) without it; ardopcf needs +20 to +26 dB. |
| `ARDOPARQEngine` | Upstream's timers, `Thread.Sleep`s and `Now()` are deadlines on the caller's clock; `tick` stands in for the 100 ms MainPoll. | Determinism and testability; behaviour at 100 ms resolution is the same. |
| `ARDOPARQEngine` | `intRmtLeaderMeasure` (leader detect to frame type) is measured at capture-block granularity. | Upstream measures it on the capture thread at the same granularity. |
| `ARDOPARQEngine.sendFrame` | A frame sent while another is playing is held and applied when playback ends, instead of blocking the caller as upstream's `SendFrame` does. | No threads to block; same order on the air. |
| `ARDOPBusyDetector` | Power spectrum from Accelerate's DFT rather than `FFT.vb`. | Only magnitude ratios are used. |
| Classic fixes from 1.0.3.x | Eight bug fixes from Phil's experimental tree are applied to the 1.0.2.9 baseline; see the triage section. | Bug fixes, not protocol changes. |
| `ARDOPARQEngine` IRS `IRSConAck` | **Upstream fix adopted from 1.0.3.0** (`8f6ebc5`, 2026-10-10): the data modes are initialised *before* the ACK to the caller's ConAck is queued.  In 1.0.2.9 initialisation came after the ACK and cleared `blnFramePending`, cancelling it, so every incoming call cost one ConAck repeat (about 2.5–3 s). | A bug fix, not a protocol change: the caller's lost-ACK path is unchanged, and an immediate ACK is what an ardopcf IRS already sends to ARDOP_Win callers.  Phil applied the same reorder. |
| `ARDOPHostInterface` | CAPTURE/PLAYBACK keep the parameter's case; CAPTUREDEVICES/PLAYBACKDEVICES list CoreAudio device names; RADIO*, DISPLAY, SETUPMENU, DEBUGLOG and CMDTRACE are not recognised; VERSION reports `SwiftARDOP_<ARDOP.version>`. | CoreAudio UIDs are case-sensitive and there are no DirectSound GUIDs; rig control is SwiftRigControl's job and MacWinlink owns the UI. |
| `ARDOPHostInterface` | Command replies are emitted synchronously; engine events (NEWSTATE, BUFFER, PTT) arrive on the same line stream from the modem's event task, so their order relative to a reply is not fixed. | Upstream sends them from different threads with the same lack of ordering; hosts match replies by keyword. |
| `ARDOPGoertzel` | Window tables are precomputed for N = 240, 480, 1200. | Upstream rebuilds one cached window on each change of N; no numeric difference. |
| `ARDOPReceiveFrontEnd.mixedAndFiltered` | One-shot captures are padded with the filter delay plus 0.5 % of their length. | Stand-in for upstream's `SamplesToComplete` allowance in the non-streaming test paths. |
| `ARDOPAudioPort` | The modem runs on any audio port; `ARDOPModemAudio` (CoreAudio) is the production one and `ARDOPLoopbackChannel` joins modems in memory in real time (tests, host-app simulation).  `CODEC TRUE` restarts an injected port rather than opening devices. | Upstream is bound to DirectSound/WASAPI; no on-air or host-protocol change. |
| Monitor feed | One `transmittedFrame` label covers an ID frame and its CW (upstream relabels to "FSK CWID:  DE …" while the CW plays); the PingAck transmit label shows quality decoded back from the packed byte (steps of 10); the waterfall's busy colour uses the busy detector's state rather than running `BusyDetect3` a second time as `UpdateWaterfall` does. | Display only; nothing on the air or to the host changes. |

## C++ port: where it cannot mirror upstream exactly

The byte encoders (M2, 2026-12-06) match ARDOP_Win byte for byte on the 65
clean frame vectors and on 1726 edge cases from `ardopwin-harness
encode-table` (`tests/vectors/ardop_win_encoder`). These are the places
where they still differ, all on inputs a working TNC never produces.

| Where | Upstream | C++ |
|---|---|---|
| All encoders | Throw (`OverflowException`, `ArgumentOutOfRangeException`, `IndexOutOfRangeException`, `NullReferenceException`) or return `Nothing` on bad input. | Return `std::nullopt` in both cases. The encode table records which upstream did. |
| `EncodeConACKwTiming` | `CByte(Round(ms / 10))` runs before the range check, so a leader length below -5 ms throws. | Any length outside 0–2550 ms sends timing 0, which is what the range check intends. |
| `CheckValidCallsignSyntax`, `CompressCallsign` | `IsNumeric`/`CInt` on the SSID also accept `&H` hex, exponents, thousands separators and currency symbols. | Sign, digits and a decimal point only. |
| Callsign and grid strings | .NET UTF-16 strings, `Asc()` in the system code page. | ASCII; `compress*` reject bytes >= 0x80. |
| `ReedSoloman8.RSEncode` | Keeps `data()` between calls and relies on `MaxCorrections` re-zeroing it. | Stateless (leading zeros every call). Identical for every encoder, because each one sets `MaxCorrections` first. |
| `strFilename` / `strLastWavStream` | Encoders also build a display name. | Not in core; the GUI builds its own labels. |
| Modulators (`Mod4FSKData`, `Mod4FSK600BdData`, `ModPSK`, `ModQAM`) | Read the frame type and leader/trailer lengths from globals (`MCB`), write `intSamples` and queue playback; an unsupported baud or carrier count throws or indexes past a template. | `Modulator` returns the filtered samples for the bytes and an explicit `ModulationTiming`; unsupported frames give `std::nullopt`. The samples are identical: modulating every vector's `encodedHex` reproduces its WAV exactly, including ModPSK/ModQAM's one spare zero sample before the trailer. |
| `Mod4FSKFrameID`, `CWID` | Present; `CWID` builds Int32 samples. | `Mod4FSKFrameID` is unused by the protocol and not ported. `Modulator::cwId` gives the same samples as Int16 (they are within ±23400). |
| Receive front end: `FSMixFilter2000Hz`, `Filter75Hz`, `EnvelopeCorrelator`, `ComputeDecodeDistance`, `DemodFrameType4FSK` | Int32 accumulators and products are overflow-checked: past Int32 they throw, and `FSMixFilter2000Hz` then drops the whole block's output. | Accumulators clamp (`vb::cint`); products and tone sums are computed in 64 bits. Unreachable with 16-bit audio. |
| `SearchFor2ToneLeader3`, `MinimalDistanceFrameType`, `Acquire4FSKFrameType` | `Now` (wall clock). | `Demodulator::Clock`, injected. |
| `x ^ 2` in the demodulators | `Math.Pow(x, 2)`, i.e. the C runtime's `pow`. | `x * x`, correctly rounded on every platform. `pow(x, 2)` is not always `x * x` (macOS libm differs on one traced leader offset); see the runtime finding above. |
| `Filter75Hz` | Its prior-sample buffer is an untyped `Static` that `EnvelopeCorrelator` reinitialises on every call. | Always zero, which is what upstream computes. |
| `Update4FSKConstellation`, `UpdatePhaseConstellation` | Draws the constellation bitmap, queues status text and updates statistics, and sets the quality. | `fsk4Quality` / `phaseQuality` compute the quality; the demodulator keeps the symbols it computed them from (`takeConstellation`) and the Modem posts them with the quality to the monitor feed. A `phaseQuality` of 0 is taken as upstream's early return (no plot). Statistics not kept. |
| `DecodeFrame` and the control-frame decoders | Write status text, `strRcvFrameTag`, statistics and (Ping) the host `PING` notice and `stcLastPing`; PingAck clears the protocol's repeat flags. | `DecodedFrame` returns the decoded fields; the protocol layer does the rest. |
| `CorrectRawDataWithRS` callers, `DemodDecode4FSK*` | A short raw block or a bad count byte with a valid CRC throws out of `DecodeFrame`. | The block fails. |
| `Decode1CarPSK`, `Decode1Car16QAM` | A count byte longer than the block, after a false CRC match, throws out of `DecodeFrame` before it records the quality. | The frame fails and `lastReceivedFrameQuality()` is left unchanged; carriers that passed earlier in the call stay in the memory, as upstream's Statics do. |
| `Decode16QAMData` | `CShort(avg * n + mag) / (n + 1)` overflows Int16 (and throws) for large sums; fixed upstream on 2026-10-10. | Computed in Double: the same value wherever upstream does not throw. |
| `Demod1CarPSK` / `Demod1Car16QAM`, `Track1CarPSK` | Two routines, the 4PSK/8PSK one with an unused cyclic-prefix branch. | One `demod1CarPhase`; the tracker's Statics are one per-instance struct shared by PSK and 16QAM, as upstream's are. |
| `BusyDetector`, `UpdateBusyDetector` | `Date.UtcNow` / `Now` for the 5 s hold and the 10 s "busy detector disabled" update; `SyncLock`. | Injected clock; single-threaded on the modem worker, so no lock. |
| Threads (`ProcessCapturedData`, `MainPoll` on a 40 ms UI timer, `System.Timers.Timer` handlers, host commands) | Run concurrently under `SyncLock`s. | One thread: `Modem::capture()` per block, `Modem::poll()` per tick (timers fire there, at poll granularity), host calls in between. |
| `Thread.Sleep` and polled waits in timer handlers (`tmrSendTimeout`: up to 10 s for PTT to drop, then 2 s; `tmrIRSPendingTimeout`: 2 s) | Block a thread-pool thread while `MainPoll` keeps running. | The rest of the handler is a `Continuations` entry run by a later poll. |
| `Main.SendFrame` while sound is playing | Blocks the calling thread (up to 10 s) until playback stops, then prepares the frame and returns; the caller continues after that.  Whether `MainPoll`'s end-of-playback handling (which clears `blnFramePending` when nothing repeats) runs before or after is a race. | The frame, and the rest of the caller's handler, are held and applied by the poll that handles the end of playback, after its repeat decision, so the frame is never lost. |
| `CInt(Rnd(1) * 1000)` (repeat intervals) | `Single * Integer` on the x87 JIT. | `vb::Random` (VB's LCG from VB's seed; ARDOP_Win never calls `Randomize`), product in Double. |
| `TimestampEx` | `Date.UtcNow`. | `Modem::setWallClock`, system clock by default. |
| `PlaySoundStream` / DirectSound failures | `RecordPlaybackDeviceFailure` then an orderly codec restart from `MainPoll`. | `Transmitter::play` returns false and PTT is released; restart belongs to the audio module (M4). |
| `UpdateWaterfall` / `UpdateSpectrum` | With a display on, each also calls `BusyDetect3` in DISC (the spectrum one on its 0.2/0.8-smoothed magnitudes), so the detector runs twice per block in the GUI build. | Only the graphics-disabled `UpdateBusyDetector` path: once per block, on raw magnitudes. The GUI draws from the monitor feed. |
| `UpdateWaterfall` / `UpdateSpectrum` resolution | pnlWaterfall is a fixed 210 x 62 bitmap: one column per 11.719 Hz bin of the busy detector's 1024-point FFT (no window), one row per 1024-sample block (62 rows, 5.3 s), each bin coloured by thresholds into seven colours (Black, Navy, RoyalBlue, DeepSkyBlue, Cyan, Khaki, Orange) after an AGC on the line's average power. The spectrum is points on the same grid, smoothed 0.2 new / 0.8 old, the scale released by 0.9 per line. | Changed 2026-12-10 for today's high-resolution displays (the user's decision). The monitor feed has its own FFT (`monitor::SpectrumAnalyser`): Hann-windowed, 2048 points, a line every 512 samples, so 413 columns of 5.859 Hz over the same 293-2707 Hz and 124 rows, still 5.3 s. The waterfall's colours are a continuous gradient through the same seven, levelled against a noise floor tracked from each line's 10th percentile (noise near black, a signal 30 dB above it Khaki to Orange). The GUI's panel is resizable (`GraphWidget`, ARDOP_Win's size by default, down to half) and scales the image smoothly to the screen's pixels, with the centre and tuning lines drawn on top; the spectrum is an antialiased trace with a Gold fill, smoothed 0.1 / 0.9 and released by 0.95 per line (the same time constants at twice the line rate), its lines redrawn with every update. The constellation keeps square pixels at the largest whole scale that fits. The busy detector keeps its own 1024-point FFT and is unchanged. A click tunes to the finer column (`TUNE` offsets in 5.9 Hz steps rather than 11.7 Hz). Display only: nothing on the air changes. |
| `ProcessCapturedData` graphics gating; `MainPoll` graphics reset | No waterfall/spectrum for 1 s after the codec starts, a first-update `ClearSpectrum`, "Graphics Disabled" written every 21 blocks when both are off, and an hourly teardown of the graphics (a GDI+ leak workaround). | `display::StatusDisplay` draws every Spectrum event the mode selects and leaves the "Graphics Disabled" text to the GUI; no hold or hourly reset. Display only. |
| `tmrPoll` (40 ms) and the form's thread | The status queue is read by a 40 ms timer on the form's thread, which also runs the modem. | `apps/ardop-gui` runs the engine on a worker thread (as ardop-tnc runs it) and the window drains a bounded queue when it wakes on a new event, and every 100 ms. If the window falls behind, the oldest waterfall/spectrum lines are dropped first (at most 32 wait). Display only: nothing the modem or host sees changes. |
| `Main.vb` menus | File: Virtual TNC Setup, Optional Radio Setup, About, Close, and (in a Debug folder) Show Test Form, Add Noise, Show Sample Rate; Logs opens a file dialog on the Logs folder; Help: contents and index (a `.chm`). | File has Virtual TNC Setup, Optional Radio Setup, About and Close (macOS puts Setup and About in the application menu); Logs has "View Log File..." (Qt has no clickable top-level menu). No test items, no `.chm` help. The log also goes to a pane under the graphs. Each Send action tests the menu's gate (DISC, nothing playing: `Modem::sendMenuEnabled`) again on the engine thread, because the menu is enabled from display state that trails the engine; upstream's two-tone and CW ID handlers test only that nothing is playing, but run on the thread that refreshes the gate every MainPoll (review 2026-12-07 P4). |
| `Main_Load` files and `StartMinimized` | "ARDOP_Win TNC.ini" and the Logs folder beside the program; `StartMinimized` is read and never applied. | `ardop-gui` keeps "ARDOP_Win TNC.ini" and Logs in the user's application data folder (Application Support on macOS, `%LOCALAPPDATA%` or `~/.config` elsewhere), since a bundle or Program Files is not writable; `--ini` and `--log` choose others. The log is one file a day, `ARDOP_TNC_<yyyymmdd>.log` (UTC), with this port's lines; ARDOP_Win's debug log is written beside it (the `Logs.WriteDebug` row). `StartMinimized` starts the window minimised. The setup form's password field hides the text until edited. |
| Accessibility (Main.vb's form) | WinForms defaults: labels read their text, colours carry the frame status and the receive level's band, the waterfall takes mouse clicks only, nothing is announced. | Added, with no change to what is shown: each status label's accessible name is its caption and value ("State: DISC", "Received frame: Ping, decoded"), the receive level says low/good/high, the panels are graphics, the waterfall takes the keyboard focus (Left/Right move a marker 11.7 Hz, upstream's column, Shift ten times that, Home centres it, Enter sends the same TUNE a click does) and names the marker's frequency, and state changes and the status-bar item (Channel Busy, Calling, Pinging) are announced (Qt 6.8+). |
| `INIFile.Load` | A repeated `[section]`, or a record before the first section, throws (ARDOP_Win fails to start); a repeated key throws likewise. | A repeated section merges into the first, a record before any section is dropped, and the first of a repeated key stands. Records with more than one `=` are skipped, as upstream. |
| `TNCSetup` port and ranges | The port is `CShort` of the text: −32768 to 32767, though the message says "< 65536". `BasicSetup_Load` throws if a setting is outside its NumericUpDown's range. | The port is 0 to 65534, as the command line takes (the data port is one above). A setting outside its range is shown at the nearest end. |
| `TNCSetup` host interface | TCP/IP, serial or Bluetooth; OK writes the chosen one's records. `MCB.StartMinimized` is set from `nudSquelch` (always True); only the INI record, read at start, matters. `Version` is `Application.ProductVersion`. | TCP/IP only (no serial or Bluetooth host): OK writes `HostTCPIP=True`, `HostSerial=False`, `HostBlueTooth=False`. The squelch slip is not carried. `Version` is this port's version. The login password is kept and written; 1.0.2.9's host interface does not use it, nor does this one. |
| `Radio.vb` form (Optional Radio Setup) | Radio model, mode (USB, USB Digital, FM), Icom address, filter, antenna, tuner, internal sound card, the radio control port and PTT (CAT PTT, VOX/SignaLink, C-Media, or a COM port's RTS/DTR); Save checks the DTR/RTS sharing, the Icom address and the internal sound card, writes `WriteRadioSettings`' records and sends CAT (`SetRadio`, `SetFilter`). Opened with no radio, the form re-reads [Radio] into RCB. | The form shows radio control, PTT (VOX/SignaLink or a serial port's RTS/DTR) and the control port's baud rate and lines; the model is shown, not editable, and the control port group is enabled only with a model set, as upstream's. Save checks the DTR/RTS sharing only (the Icom address and internal sound card are not on the form) and writes all of `WriteRadioSettings`' records, the CAT ones as read. No CAT is sent. The form always shows the live settings (RCB), never re-reading the INI file. The PTT combo takes a typed device path on macOS and Linux; the port lists come from `rig::serialPortNames` (the registry key .NET reads on Windows, `/dev/cu.*` on macOS, `/sys/class/tty` devices on Linux). |
| `pnlWaterfall_MouseClick` under rig control | Retunes the radio's dial by the offset instead of sending `TUNE`. | No CAT control: the offset is always for `TUNE`. |
| `Main.SendFrame` with the Test form's S:N set | Adds noise to the transmitted frame. | Test form not ported. |
| `Acquire4FSKFrameType` | Sends `PENDING` to the host for ConReq and Ping frame types; accumulates tuning statistics. | The caller sends `PENDING` (a function of the returned type); statistics not kept yet. |
| `StartFEC` | Waits up to 1 s for data when called with none (the host may still be filling the queue), and blocks while sound plays (`While objMain.SoundIsPlaying: Thread.Sleep`) before starting. | With no data and nothing queued it refuses at once (the host interface queues data before it sends `FECSEND TRUE`). The validated start is held until playback stops, as `SendFrame`'s. |
| `GetNextFECFrame` first data frame after the ID | Modulates every 4FSK frame with `Mod4FSKData`, which throws for 600 baud (`IndexOutOfRangeException`); `MainPoll` logs it and nothing more is sent, leaving FECSend. | The modulator returns `std::nullopt` and `getNextFecFrame` returns false at the same point: the same frames on the air and the same state. |
| Ping and PingAck repeat status (`mnuBusy`, `stcStatus`) | Queued to the form. | Monitor feed: `Activity` "Pinging X", hidden when the repeats end. |
| `Send10MinID` | Blocks `SendData`'s caller (the capture thread) until PTT has gone on and off (4 s safety limit), sleeps 200 ms, then `SendData` sends the data frame. | The rest of `SendData` is a `Continuations` entry with the same waits. |
| `ProcessRcvdARQFrame` status and statistics (`queTNCStatus` "Connected …", latency label, `stcTuningStats`, `LogStats`) | Form and log file. | Link turnovers and shift counts kept as counters; "Connected X" and the timeouts' mnuBusy "FALSE" are monitor events; the latency label (an audio-level PTT measurement) is not ported. `stcTuningStats`, `stcQualityStats` and `LogStats` are ported (2026-12-08): the receive front end keeps its part in `core::ReceiveStats` (with "Accum Stats" on, as upstream gates it), and the modem hands each block to the application (`Modem::setSessionStatsSink`); see the `LogStats` row below. |
| `LogStats` / `Logs.WriteARQSession` (`ARDOP_WinTNC_ARQSession_<yyyyMMdd>.log`) | `Logs\` beside the program; time-tagged lines start `Format(UtcNow, "yyyy/MM/dd HH:mm:ss")`, where `/` is the culture's date separator, then `[Application.ProductVersion]` (`[1.0.2.9]`); the Session Bandwidth line ends `ARDOP_Win Virtual TNC Ver: 1.0.2.9`; each line opens the file and reads the clock. | Written by `ardop-gui` to its Logs folder (the install's `Logs` under Winlink Express with `--data-dir`), and by `ardop-tnc` beside the `--log` file (none without `--log`). The date separator is always `-` (what hf-modem-bench parses), the bracket has the version's numbers only (`[1.0.0]` for 1.0.0-beta.1: hfbench takes `[\d.]+`), and the line names `ARDOP_CPP Virtual TNC Ver: <full version>`. One time and one open per block, so a block is never split across two days' files. Otherwise line for line as upstream, UTF-8 with a byte order mark, CRLF; VB's `Format` rounding (half away from zero on 15 digits, "#" for nothing) is `protocol::vbFormatFixed`. As upstream, the IRS's block shows `Con Request S:N=0 dB,  Con Req Quality=0`: `InitializeConnection` on the ConReq it answers clears what the decode just measured. Also as upstream, a PSK or QAM frame whose computed quality is 0 is now plotted and counted (the port used to treat 0 as upstream's early return, which plots nothing). |
| `Logs.WriteDebug` (`ARDOP_WinTNC_Debug_<yyyyMMdd>.log`) | With `DebugLog` on (the default), about 180 lines from ARDOPprotocol, DemodulateDecode12K and Main: each frame type chosen (`[Frame Type OK]N`, its branch of `MinimalDistanceFrameType`, the distances and the leader's S:N), each decode (`[DecodeFrame] … PASS/FAIL, Quality=`), each frame sent, played and keyed (`SendFrame`, `PlaySoundStream`, `KeyPTT`, `Play stop. Length`), and the ARQ decisions (ConReq/ConAck, BREAK and turnover, ACK/NAK, quality average and gear shifts, timeouts); a few lines are gated on `CommandTrace` instead, and a few are unconditional. Buffered and written every 10 s, at the end of each transmission and on `WriteARQSession`; `" HH:mm:ss.fff "` UTC, CRLF, UTF-8 with a byte order mark; a run starts with a blank line and `[ARDOP_Win TNC <version>]`. | Added 2026-12-10, to diagnose on-air sessions. Written by `ardop-gui` to its Logs folder and by `ardop-tnc` beside the `--log` file (none without `--log`), with upstream's text at the same points (`Modem::setDebugLog`; the file is `tnc::DebugLog`). Differences: each line is written and flushed at once; the run's first line is `[ARDOP_CPP <version>]`; upstream's unconditional lines (`GetNextARQFrame intPingRpt=`, the PingAck S:N) follow `DebugLog` too. `[Frame Type OK]N` names the type returned (upstream names the first byte's candidate in branches 4, 8 and 12, which return the second's); the port's branches with the adopted fixes keep upstream's numbers. Upstream writes `[Frame Type Fail]` only where no branch applies (its other fail lines are commented out); this port writes it for every rejected type, with the closest candidate and distance for D1, D2 and D3. `Con Req Blocked by BUSY!` gives the busy intervals in ms, not the times of day (the busy detector keeps monotonic times). Not written: `CorrectPhaseForTuningOffset` (the adopted phase-ramp fix is off), the sounder, the T>R latency (not ported), `[Main.MainPoll3]` (test form), the waterfall click, `StartCodec`/`StopCodec`/`CaptureWaitThread` internals beyond success and failure, `FrameInfo.GetDataModes`, Radio.vb and the host interface (`CommandTrace` goes to the main log), the 16QAM `DataToSend(test)` dump (the `GetNextFECFrame` 16QAM row), the extra 4FSK.1000 `Decode` line (it prints the previous frame's quality), and `Failure to Decode 4FSKPing` (the port does not decode a Ping outside DISC with LISTEN on). The ConAck's reported leader also fills `stcConnection.intReportedLeaderLen` now, so the session log's `Remote Reported My Leader` is no longer 0. |
| `Globals.GenerateSessionID` | `GetBytes` uses `Asc` (system code page). | ASCII callsigns (`core::generateSessionId`). |

## Upstream quirks kept as-is

| Where | Quirk | Decision |
|---|---|---|
| `BusyDetect3` | After a bandwidth change the narrow average restarts and records the new tune lines, so the wide average's own restart test then passes and it is filtered instead of restarted.  `SortSignals2` divides the baseline sum by two fewer bins than it sums.  An ARQ bandwidth outside the four `Case`s leaves the previous raw decision. | Mirrored (the vectors cover a bandwidth switch). |
| `AddDataToDataToSend` and friends | Each stops `tmrPollOBQueue` (the "BUFFER 0 every 10 s" report), which nothing ever starts. | Timer not ported. |
| `AddDataToDataToSend` | `"BUFFER " & intDataToSend.ToString + bytARQDataBeingSent.Length` adds the string to the length as numbers. | The sum, as the other reports. `RestoreDataToQueue` reports only the queue (the being-sent buffer was just emptied). |
| `Listen = False` | Still sets `State = SearchingForLeader` and goes to DISC; the buffered audio is kept and searched again. | Mirrored (`FrameReceiver::searchForLeader`). |
| `CreateWaveStream` | A frame under 1000 samples is logged and dropped, so a pending play replays the previous frame. | Mirrored. |
| `DemodDecode4FSKData` | Memory-ARQ tone averaging resets on every call unless the executable runs from a path containing "debug", and its pass flags are a local, so production ARDOP_Win keeps no 4FSK memory between repeats.  `Decode4FSK600bdData` has the opposite test and does keep passed blocks. | Mirrored: no memory for 50/100 baud, block accumulation for 600 baud.  Re-check if a release changes it; ardopcf does average. |
| `DemodDecode4FSKConReq` | `Select Case bytFrameType ... Case 31` compares against decimal 31–34, so `intBW` is never set.  Callers derive bandwidth from the frame type instead. | Bandwidth taken from the frame type (`ARDOPConnectBandwidth(frameType:)`). |
| `CheckValidCallsignSyntax` | Single-letter SSIDs omit `G`; with an SSID only the length of the part before the dash is checked, not its characters. | Mirrored. |
| `EncodeARQConRequest`, `EncodePing` | Only one of the two callsigns has to be valid (`Or`); for `CQ` the caller must be. Bandwidth `200M`/`500M` match case-insensitively, the others case-sensitively, all as prefixes (`200MAX` is 200M). | Mirrored (encode table). |
| `EncodeFSKData` | Payload beyond the frame's capacity is silently dropped (`EncodePSK_QAM` returns Nothing instead). | Mirrored. |
| `EncodeDATANAK` / `EncodeDATAACK` | The 5-bit quality is not limited: above Q = 101 a NAK becomes a different frame type and an ACK overflows. | Mirrored (the ACK returns `std::nullopt`). Quality never exceeds 100. |
| `Encode4FSKIDFrame` | A `Nothing` grid square makes it return `Nothing` (the display name calls `Trim` on it); `""` sends eight spaces. | The C++ grid parameter is a plain string. |
| `DecodePSKData` / `Decode16QAMData` | Unlike `DemodDecode4FSKData`, these reset only when the frame type changes or when running from a "debug" path, so production ARDOP_Win does keep per-carrier memory ARQ (passed carriers plus phase/magnitude averaging) for PSK and 16QAM.  All decoders share one `bytLastDataFrameType`. | Mirrored in `ARDOPDataFrameMemory`. |
| `ModPSK` / `ModQAM` | The sample buffer is dimensioned one sample longer than it is filled, so every PSK/QAM frame ends with one zero sample before the trailer. | Mirrored; it is on the air. |
| `DemodDecode4FSKPing` / `PingACK` | Decoded only in DISC (and LISTEN on for Ping); `PENDING` sent to the host on ConReq/Ping frame type. | Gating belongs to the ARQ layer; the receiver reports every decode. |
| `GetNextFECFrame` 10 minute ID | The ID replaces the samples being repeated (`CreateWaveStream`, no `SendFrame`) and does not count as a send, so the frame being repeated goes out once and the ID fills all its repeats; the label still names the data frame. | Mirrored. |
| `StartFEC` parity | A session starts on the other parity from the last data frame sent by any earlier session (`bytLastDataFrameSent` starts at 0, so the first frame is `.O`). | Mirrored (the vectors cover a second session). |
| `ProcessNewSamples` FEC dispatch | Ping is answered only with `ProtocolMode = FEC`; in ARQ mode unconnected frames reach the host only in DISC with `blnMonitor` after a timeout. A data frame type moves FEC mode to FECRcv, which lasts until that frame decodes (or fails). | Mirrored. |
| `SendID` | Plays the ID at once (no `SendFrame`), and only if nothing is playing; the host gets the `IDF` text either way. | Mirrored. |
| `ProcessCommandFromHost` replies | `LISTEN`/`MONITOR` set replies `LISTEN NOW  TRUE` (two spaces) but `NOW FALSE`; a non-numeric `DRIVELEVEL` or `FECREPEATS` gets no reply at all; faults are `Syntax Err:` and the whole line, and MYCALL/MYAUX append the parameter again; an unknown command is `FAULT <cmd> not recoginized`; ARQCALL, PING, BREAK and CLOSE echo the line; `ARQCALL` accepts 2 to 15 repeats with the upper bound tested before rounding (`CInt(p < 16)`); LEADER/TRAILER store `20 * Round(CInt(p) / 20)` (ties to even); DISPLAY formats `#.000` (no leading zero) and `Dial: …KHz` echoes the parameter as typed. | Mirrored: hosts match these strings (`tests/vectors/ardop_win_host`). |
| `objTCPIPCmd_OnDataIn` / `objTCPIPData_OnDataIn` | Commands end at CR only (an LF after it begins the next line and `Trim` removes it); NUL bytes are dropped. The data parser looks for a block only while more than two bytes are held, so an empty block (count 0) waits for the next byte. Blocks to the host carry a 16-bit count that wraps above 65535 bytes. | Mirrored (`tests/host_link_tests.cpp`). Bytes 128-255 in a command pass through unchanged; upstream maps them through the ANSI code page before `ToUpper`, which only matters for non-ASCII letters. |
| `bytDataToSend` | A global in `Globals.vb`, shared by every protocol instance. | One queue per `Modem` (one TNC per process upstream, so the same). The harness empties it between cases. |
| `GetNextFECFrame` 16QAM debug line | `GetString` of the encoded frame calls `Chr()` on bytes ≥ 128 (with `DebugLog` on, the default), which needs the ANSI code page: on .NET (Core) without `CodePagesEncodingProvider` it throws and the second 16QAM frame is never sent. | .NET Framework has the code page, so ARDOP_Win sends it; the harness registers the provider (found 2026-12-06, `ardop_win_fec` recorded on .NET Framework 3.5). |

### Monitor feed notes (1.0.2.9)

| Upstream | What it does | Port |
|---|---|---|
| `DecodeFrame` lblRcvFrame | ConReq is labelled `ConReq500M W1AW>K1ABC` (the decoder's `_W1AW > K1ABC` tag is overwritten); PingAck `PingAck_S:N= 12db Q= 80`; Ping `Ping_W1AW>K1ABC S:N=12 Q=80`; a failed Ping/PingAck `… Q=n`; a PingAck outside DISC, or a Ping outside DISC or with LISTEN off, leaves the label empty. SwiftARDOP used the tag forms. | Upstream's texts. |
| `strLastWavStream` | ACK/NAK labels carry the quality the frame was asked to report (`DataACK_Q45`), not the 5-bit value sent; the ARQ timeout and final IDs are `IDFrame_CALL [grid]`. | Matched; the ARQ conformance test checks every label. |
| `UpdateWaterfall` tuning lines | Coloured by this block's busy decision (Fuchsia when busy in DISC or in any other state, Goldenrod with BUSYDET 0). | The Modem posts the line after its own busy update for the block, so the colour uses the same decision. |
| `lblOffset` | `Format(x, "#0.0").PadLeft(7)`: half away from zero, no `-0.0` on .NET Framework. | `monitor::offsetText`; exact .x5 ties in binary may round differently from .NET's 15-digit formatting (cosmetic). |

### ARQ quirks kept as-is (1.0.2.9)

| Where | Quirk | Effect |
|---|---|---|
| `SendData` | `If bytFrameToSend And &H1 = bytLastDataFrameSent And &H1` parses as `bytFrameToSend And (&H1 = x) And &H1` and is never true. | No toggle; odd/even comes from `GetNextFrameData`. |
| `Gearshift_9` | The 1000/2000 Hz "cancel the shift if the rest fits in one or two frames" cases hang off the outer `If`, so they never cancel a shift up. | Shift-ups at 1000/2000 Hz are not suppressed near the end of a transfer. |
| `SendPING` / `GetNextARQFrame` / `DecodeFrame` | `dttLastPINGSent` is only set when a ping is *repeated*, and PINGACK reaches the host only within 5 s of it. That test subtracts a `Date.UtcNow` from local `Now`, so the window really depends on the time zone: always open west of UTC, never east of it, 5 s only at UTC. | **Deviation (decided 2026-12-07):** the port reports every PingAck received in DISC, as ARDOP_Win does west of UTC, where most Winlink Express users are. `dttLastPINGSent` is not kept. |
| `IRS` repeated ConReq | `IRSNegotiateBW` sets the session bandwidth, then `InitializeConnection` clears it until the ConAck arrives. | None visible. |
| `GetNextARQFrame` | `ISS And ARQState = IRSConAck` branch is unreachable. | Not ported. |
| `SendData` | `Send10MinID` runs only from `SendData`, i.e. when the ISS moves on to a new frame; an ID due while a frame is being repeated waits. | Mirrored. |
| `ProcessRcvdARQFrame` IRS, IRSConAck | The pending timer is started with `Start()` (a no-op if running) on the first ConReq, but `Stop(): Start()` on a repeated one. | Mirrored. |
| `BusyDetect3` | After a bandwidth change the Narrow branch updates `intLastStart/Stop` first, so the Wide average is always smoothed, never re-initialised; `SortSignals2` divides the baseline by one less than its bin count. | Mirrored. |
| `Abort` in DISC | ABORT sets `blnAbort` in any state; in DISC nothing clears it, so the next incoming call is ended right after its first ConAck plays (`ProcessRcvdARQFrame` IRS, IRSConAck). | Mirrored for the host's ABORT: a host that sends ABORT as a general reset while idle makes the next caller fail once. The `--keep-listening` host-loss path uses `Modem::abortNow`, which leaves no flag (review 2026-12-07). |
| `tmrIRSPendingTimeout` | Not stopped when a pending call is cancelled, so a `DISCONNECTED` can follow 15 s later. | Mirrored (review 2026-12-07). |
| `tmrSendTimeout` / `tmrIRSPendingTimeout` handlers | Their 2 s tail (`Thread.Sleep(2000)`) forces DISC whatever has happened since. | Mirrored with a continuation (review 2026-12-07). |
| `Main_FormClosing` | The host link is closed before the codec stops, so a host that keys the radio gets no `PTT FALSE` at shutdown. | Mirrored: a host must take its closed socket as unkey (review 2026-12-07). |
| `RADIOCTRL` while keyed | Changing radio control while keyed sends the unkey down the other PTT path (`KeyPTT` reads `RCB.RadioControl` at the time). | Mirrored (review 2026-12-07). |
| Memory ARQ across a turnover | The PSK/QAM carrier memory is reset only by a data frame of another type or a ConAck, so carriers kept from a failed decode before a BREAK can complete a later frame of that type with new data. | Mirrored, inferred from the code (review 2026-12-07); the port no longer adds the whole-frame case (IRStoISS frames are no longer decoded). Resetting the memory at each role change would close it, as a recorded deviation. |

ARQ against ardopcf: `Tools/SwiftARDOPTools/Scripts/ardopcf_arq.py` runs real-time sessions over a shared BlackHole device in both directions (2026-11-16: 300 bytes at 500MAX and 2000 bytes at 2000MAX, both directions, all bytes intact; SwiftARDOP reached 8PSK.2000 sending and decoded ardopcf's 16QAM.500).

## Weak-signal measurements

`Tools/SwiftARDOPTools/Scripts/ardopcf_channel.py` passes every classic
frame, transmitted by each modem, through upstream's `Channel.vb` noise
(`ardop-b2b channel`) and decodes the same noisy WAV with both receivers.
Threshold = lowest S:N (0–3 kHz, 2 dB steps) at which at least 4 of 5 tries
decode at that point and every higher one — upstream's own criterion in
`GetShiftUpThresholds`.  2026-11-17, no offset or fading:

| Frames | SwiftARDOP RX | ardopcf RX |
|---|---|---|
| Control frames (ConReq, Ping, ID, ConAck, PingAck, ACK, NAK, BREAK, IDLE, DISC, END, ConRej*) | −8 dB (ConReq500M −6) | −6 to −8 dB |
| 4FSK.200.50S | −6 / −8 dB | −6 dB |
| 4FSK.500.100S, 4FSK.500.100 | −4 dB | −4 dB |
| 4FSK.2000.600S, 4FSK.2000.600 | +8 dB | +20 to +26 dB |
| 4PSK.200 / 8PSK.200 / 16QAM.200 | −4 / +2 / +2 dB | −4 / +2–4 / +2–4 dB |
| 4PSK.500 / 8PSK.500 / 16QAM.500 | 0 / +6 / +8 dB | 0 / +8–10 / +8–10 dB |
| 4PSK.1000 / 8PSK.1000 / 16QAM.1000 | +4 / +10 / +12–14 dB | +4 / +12–14 / +12–18 dB |
| 4PSK.2000 / 8PSK.2000 / 16QAM.2000 | +6–8 / +14–16 / +16–18 dB | +8 / +16–20 / +16–20 dB |

SwiftARDOP was never worse on ardopcf's transmissions, and worse by one
step on its own only for 4PSK.200.100S.O (within 5-try resolution).  Its
transmissions also decode 2–6 dB lower in ardopcf than ardopcf's own for
8PSK/16QAM (ardopcf's 16QAM.2000 decodes at quality 56 where SwiftARDOP's
reaches 67 at the same S:N).  A −90 Hz offset and +150 ppm clock error
cost neither receiver anything.  An apparent 2 dB ACK/NAK deficit at +60 Hz
was the 4-of-5 criterion sampling a point where both receivers sit near
80 %: over 100 seeds DataNAK decodes 81/100 in both at −8 dB (+60 Hz),
and at −10 dB SwiftARDOP leads 37–30 (+60 Hz) and 43–26 (−60 Hz).  Upstream's comment that 16QAM.2000 "decodes OK at 12 dB" was
measured on white noise; neither receiver reaches it on this channel.
`ChannelTests` holds decode floors about 2 dB above these thresholds.

With Watterson fading (SwiftARDOP transmissions, 5 tries, 2026-11-17) the
receivers agree within one 2 dB step either way: moderate (1 ms, 0.5 Hz)
4FSK.200.50S 0 vs +4 dB, DataACK −2 vs +2 dB, 4PSK.2000 +14 dB both,
16QAM.200 +18 vs +16 dB; poor (2 ms, 1 Hz) 8PSK.1000 +20 vs +24 dB,
4PSK.200 +10 vs +8 dB, ACK/NAK +8 dB both.  600 baud fails under any
multipath (1 ms is 60 % of a symbol; upstream offers it for FM only), and
under flutter (10 Hz spread) neither receiver decodes anything even
without noise — a classic-ARDOP limit that upstream's experimental
high-latitude work addresses.

### The C++ port (`ardop-thresholds`, 2026-12-06)

`tools/channel/thresholds.*` repeats SwiftARDOP's measurement in-process:
the same 50 frames (C++ transmissions, 240 ms leader, data frames on FEC
session 0xFF, control frames on session 0x5A), the same channel (`apply`,
Channel.vb pink noise, seeds 1-5), the same criterion, decoded by the C++
receiver (ARDOP_Win's, stage for stage). The whole sweep takes about 5 s
on 12 cores (`build/release/tools/channel/ardop-thresholds`; `--counts`
shows every step, `--offset`/`--ppm`/`--fading` add impairments,
`--phase-ramp-fix` turns on `ReceiveSettings::phaseRampFix`).

| Frames | ardop-cpp | SwiftARDOP RX |
|---|---|---|
| Control frames | −8 dB (ConReq500M −6) | −8 dB (ConReq500M −6) |
| 4FSK.200.50S | −6 dB | −6 / −8 dB |
| 4FSK.500.100S, 4FSK.500.100 | −4 dB | −4 dB |
| 4PSK.200.100 / 4PSK.200.100S | −4 dB (100S.O −2) | −4 dB |
| 8PSK.200 / 16QAM.200 | +2 / +4 dB | +2 / +2 dB |
| 4PSK.500 / 8PSK.500 / 16QAM.500 | 0 / +6 / +8 dB | 0 / +6 / +8 dB |
| 4PSK.1000 / 8PSK.1000 / 16QAM.1000 | +4 / +10 / +10–12 dB | +4 / +10 / +12–14 dB |
| 4PSK.2000 / 8PSK.2000 / 16QAM.2000 | +8 / +14 / +16 dB | +6–8 / +14–16 / +16–18 dB |
| 4FSK.2000.600 / 600S | +4–8 / +6, 600S.E +26 dB | +8 dB (with `refine600BaudTiming`) |

Every frame but 600 baud is within 2 dB (the M3 criterion); −90 Hz and
+150 ppm move none more than one step.  600 baud is not comparable:
SwiftARDOP's figure relies on its own timing refinement (its PORTING.md
deviation `refine600BaudTiming`; +14 dB for 600 and +30 dB for 600S
without it).  The port keeps ARDOP_Win's framing, which loses 1–3 tries
in 10 at every S:N up to +30 dB (the non-monotonic receiver above), so a
single failed step resets the threshold.  With the refinement on
(`ReceiveSettings::refine600BaudTiming`, `--refine600`)
all four reach +8 dB, SwiftARDOP's figure, with no failed try above it.
CI runs the edge of the criterion for nine representative frames
(`tests/threshold_tests.cpp`); `.github/workflows/thresholds.yml` runs the
whole sweep nightly.

## Classic-path fixes in the experimental tree (triage)

Phil's experimental commits (`8f6ebc5`…`48f2ae5`) also fix bugs in the
*classic* routines.  Rule: adopt a fix when it corrects 1.0.2.9 classic
behaviour without changing what a correct peer sees on the air; leave
experimental-mode features, Windows threading/TCP changes and new host
features alone until they ship.

Triage completed 2026-11-17 against `48f2ae5`.  300 dated changes touch the
classic files.  240 are inside code gated on experimental features
(guarded calling, OFDM, LDPC, negotiation, reliable sessions, high
latitude, compact controls, final CW, scan hold); 16 are in functions that
do not exist in 1.0.2.9; the other 44, plus 14 whose experimental gate was
only a weak keyword match, were reviewed by hand:

| Upstream change | Decision |
|---|---|
| 2026-10-10 IRS: initialise data modes before queuing the ACK to the caller's ConAck | **Adopted** |
| 2026-10-18 `MinimalDistanceFrameType` non-matching branches use the winning distances | **Adopted**, and extended to the pending branch, which still has the bug at `48f2ae5` |
| 2026-10-10 `CorrectPhaseForTuningOffset` ramp tests the count of usable symbols, not the signed sum (negative drift was never ramp-corrected) | **Deferred** (was Adopted): implemented behind `ReceiveSettings::phaseRampFix`, off.  On the trace (2026-12-06) it turns `ardop_win_noisy/16QAM_200_100_E_SNp2`, which ARDOP_Win decodes, into a failure and changes the quality of `ardop_win_channel/4PSK_1000_100_E_fading_flutter` (70, a failure either way); nothing else changes.  One noise realisation decides nothing, so a seed sweep followed (`ardop-thresholds --phase-ramp-fix`, 2026-12-06: ten PSK/16QAM frames, 20 seeds, 0/+60/−90 Hz, about 31,000 tries): no threshold moves and no frame gains or loses more than one decode, so 1.0.2.9 stays the default. |
| 2026-10-26 Pending: a single disagreeing header copy cannot yield ConRejBusy/ConRejBW (a ConAck misread as BUSY ended a call) | **Adopted** |
| 2026-10-27 Awaiting the ConAck: data frame types are not frame-type candidates | **Adopted** |
| 2026-10-30/31 Ending an active session (DISC or OFFLINE) always purges a non-empty outbound queue (LISTEN and other paths left old data to send on the next call) | **Adopted** |
| 2026-11-02 ABORT in ISS retires a frame that has not started playing; the abort path clears the pending frame | **Adopted** |
| 2026-10-13 ARQ timeout rechecks expiry before acting (a reply may arrive while waiting for PTT) | **Adopted** (C++: the expiry recheck only; upstream also cancels when not `Connected`, which would leave an unconnected ISS in ISSConAck silent forever instead of ending at the timeout) |
| ProcessNewSamples BREAK intercept (rule 3.4, host BREAK in IRSData): 1.0.2.9 sends BREAK but stays in IRS with the frame buffered, so every capture block sends BREAK again and IRStoISS is never entered; the experimental tree enters IRStoISS, reports `STATUS QUEUE BREAK`, enables repeats and restarts the search | **Adopted** (found porting M3 slice 4, 2026-12-06) |
| 2026-10-10 First FEC data frame after the automatic ID uses the 600 baud modulator | Already correct by construction |
| 2026-10-10 16QAM magnitude averaging widened to avoid Int16 overflow | Already correct by construction |
| 2026-10-22 Goertzel loops without the per-sample final-step branch | Mathematically identical; already this shape |
| 2026-10-27 `Encode4FSKIDFrame` "NO-GS" when no grid is set | Not adopted: changes on-air bytes (1.0.2.9 sends zeros) |
| 2026-10-29 Pending ConAck sync near-miss recovery (`RecoverPendingConAckSync`, `AcquireFrameSyncRSB`, sync-hypothesis resets) | Deferred: an acquisition enhancement, not a fix |
| 2026-11-01 ARQCALL accepts up to 30 attempts | Deferred: new host feature |
| 2026-11-01 SLOWCPU reports a fixed state | Deferred: policy change |
| 2026-10-20 Crest-factor reduction on data frames | Deferred: on-air change (see watch items) |
| Final-CW obligation, reply windows, scan hold, SN reporting, readiness, NEWCHANNEL, periodic-ID continuation, timer/lock ordering, TCP read sizes, Core Audio endpoint lists, statistics | Not applicable (new features, Windows threading or TCP) |

Re-run the triage (`Tools/SwiftARDOPTools/Scripts/upstream_triage.py`: dated comments after
2026-07-21, enclosing function present at `bc11cb3`, experimental-keyword
filter, then review) whenever upstream `main` moves.

## Upstream watch items

Changes in the experimental tree (after `bc11cb3`) that alter *classic*
behaviour.  None is in a shipped release; only the RS-first check is ported,
behind a setting.  Re-check each when a release ships.

| First seen | Where | What | Decision |
|---|---|---|---|
| `8190b31` (2026-10-29) | `EncodeModulate.vb` ModPSK/ModQAM/Mod4FSKData/Mod4FSK600BdData | Every classic data frame (0x40–0x7D) is passed through `CrestReduction.Process` after its transmit filter, changing the on-air waveform.  Commented as a "symmetric isolated CFR comparison". | Not ported.  Receiver-agnostic, but it is a transmit waveform change; port only if it ships. |
| `8f6ebc5` (1.0.3.0, 2026-10-13) | `DemodulateDecode12K.vb` `CorrectRawDataWithRS`, `Decode1CarPSK`, `Decode1Car16QAM` | "LAB EXPERIMENT": every data block goes through RSDecode, and is accepted only if RS reports success, the result's CRC checks and its count is no larger than the data; 1.0.2.9 accepts a block on its CRC before RS. | **Adopted 2026-12-08 behind a setting**: `ReceiveSettings::confirmCrcWithParity`, under Deliberate deviations. |
| after `c603e1a` | `DemodulateDecode12K.vb` Goertzel routines | Loop restructured to drop the per-sample final-step branch. | Mathematically identical; Swift port already has that shape. |
| `0ae23b8`–`034acdd` | `EncodeModulate.vb` `Encode4FSKIDFrame` | `strGridSquare = "NO-GS"` fallback when the host has not set GRIDSQUARE; 1.0.2.9 sends six zero bytes (decodes as an empty grid). | Not adopted: it changes on-air bytes.  `ARDOPControlFrameEncoder.identification` sends zeros for a nil grid as 1.0.2.9 does. |
| `8190b31` | `BusyDetector.vb` | Rewritten, then restored to the 1.0.2.9 decision thresholds with impulse/ringing qualification added. | Port the 1.0.2.9 file. |
| `8190b31` | `ARDOP_Win/Documentation/ARDOP TNC Interface Specification.pdf` | Source-reviewed host interface spec (68 commands). | Reference for the `ARDOP` API layer. |
