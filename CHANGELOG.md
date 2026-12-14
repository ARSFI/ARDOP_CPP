# Changelog

What changed in each release of ARDOP_CPP, newest first. Versions are
explained in [README.md](README.md): 1.x is ARDOP 1, at parity with
ARDOP_Win 1.0.2.9. Every deliberate difference from ARDOP_Win is in
[docs/PORTING.md](docs/PORTING.md), and [docs/BETA.md](docs/BETA.md) has
the notes for testers.

Add an entry here in the pull request that makes the change, under
"Unreleased"; the release commit renames that heading to the version.

## Unreleased

### Fixed

- The Windows package's `.sha256` ends its line with LF, not CRLF, so
  `shasum -a 256 -c` and `sha256sum -c` on macOS and Linux can read it.

## 1.0.0-beta.6 (2026-12-13)

No change to frames, timing or modes since beta.4.

### Changed

- The licence is now the PolyForm Noncommercial License 1.0.0, with an added
  permission for LGPL libraries (`LICENSE-EXCEPTION.md`), in place of MIT.
  Versions published earlier under MIT remain available under it.

## 1.0.0-beta.5 (2026-12-12)

No change to frames, timing or modes since beta.4.

### Changed

- The busy detector and the waterfall use Takuya Ooura's FFT (from
  ARDOP_Win's `FFTOoura.vb`) in place of the routine from `FFT.vb`, which
  states no licence. Its results are the same to rounding.
- The Windows package no longer holds Mesa's software OpenGL, the Direct3D
  and DXC shader compilers, `icuuc.dll` or the Visual C++ redistributable
  installer, none of which the TNC needs.
- The Linux AppImage carries the ICU and LGPL-2.1 licence texts, and the
  notices name the libraries it includes.
- A release has a `-sources.tar` file: the source of Qt and of the Linux
  libraries in the AppImage.

## 1.0.0-beta.4 (2026-12-11)

No change to frames, timing or modes since beta.3.

### Added

- **ARDOP_Win's debug log.** With "Enable TNC debug logging" on in Setup
  (the default, `DebugLog=True`), the TNC writes
  `ARDOP_WinTNC_Debug_<date>.log` in its `Logs` folder, as ARDOP_Win does:
  every frame heard (its type, how close the match was, whether it decoded
  and its quality), every frame sent and how long it played, PTT, and each
  ARQ decision (ACK, NAK, BREAK, mode shifts, timeouts), in ARDOP_Win's own
  words and with millisecond times. `ardop-tnc` writes it beside its
  `--log` file. This is what to send with a report of a session that
  connects and then stalls. The differences from ARDOP_Win's are in
  docs/PORTING.md.

### Changed

- **GUI: a clearer waterfall, and a window that can be made smaller.** The
  waterfall and spectrum now show twice the frequency detail (5.9 Hz
  instead of 11.7 Hz) and twice as many lines, drawn at the screen's full
  resolution instead of in large blocks. The waterfall's colours are a
  smooth gradient through ARDOP_Win's own, with the noise kept dark, and the
  spectrum is a smooth trace. The window can be resized, mostly to make it
  smaller beside other programs; the waterfall and constellation shrink
  with it, and the size is remembered. A click on the waterfall tunes to
  the finer column. Nothing sent on the air changes.

### Fixed

- The ARQ session log's "Remote Reported My Leader" was always 0; it now
  shows the leader length the other station reported in its ConAck, as
  ARDOP_Win does.

## 1.0.0-beta.3 (2026-12-09)

No change to frames, timing or modes since beta.2.

### Changed

- GUI: **ARDOP TNC stays open when its host disconnects, if you started it
  yourself.** Closing a MacWinlink or Pat session no longer closes the TNC;
  the next session connects to the same window. Any session is ended and
  LISTEN is off until a host connects again, as with `ardop-tnc
  --keep-listening`. Setup > Host Interface > "Keep running when the host
  disconnects" (on by default) turns it off. A host that starts the TNC with
  `TCPIP <port> <address>` (Winlink Express) still closes it, as ARDOP_Win
  does. Not upstream: see docs/PORTING.md.

### Fixed

- GUI on Linux and macOS: in a locale that writes decimals with a comma
  (German, French and many others), numbers sent to the host and written to
  the ARQ session log used the comma, and a number from the host lost its
  decimals: `DISPLAY` answered `7102,000` for 7102.5. The TNC's numbers are
  now the same in every locale. The headless `ardop-tnc` was not affected.
- Windows: a settings or log path with characters outside ASCII (a Windows
  user name such as Jürgen, or `--data-dir`, `--ini`, `--log` naming one)
  was read in two encodings, so the files could go to a wrongly named folder
  or not be written. The programs now use UTF-8 for such paths (Windows
  10 version 1903 or later). Settings a beta saved in a wrongly named
  folder are not moved.
- `ardop-tnc`: closing its terminal (SIGHUP) or its Windows console window,
  logging off or shutting Windows down now closes the TNC down properly,
  releasing PTT, as Ctrl-C does. Under `nohup` it keeps running as before.
- An internal error on the TNC's worker no longer ends the program at once:
  the TNC closes down, releasing PTT, and the log says why.
- GUI: a settings dialog opened as the TNC closes no longer waits 2 seconds.

### Build and release

- `scripts/ci`: the CI build jobs as local scripts (Linux in Docker, macOS,
  Windows), and the Arm Linux package.
- `draft-release.sh` uploads the Arm Linux package when it is present.
- `scripts/ci`: the release packages as local scripts too (macOS DMG,
  Windows ZIP, Linux x86_64 tarball and AppImage), with the checks CI's
  GUI job makes of each.

## 1.0.0-beta.2 (2026-12-09)

### Changed

- **ARQ bandwidth defaults to 2000MAX**, not ARDOP_Win's 500MAX. The default
  applies only when no bandwidth is saved and before a host sends `ARQBW`.
  An `ARDOP_Win TNC.ini` saved by beta 1 keeps `ARQBandwidth=500MAX`.
- GUI: the waterfall shows only the part ARDOP_Win shows, with 1500 Hz in
  the middle.
- GUI on macOS and Linux: the setup forms say "Save Settings", not "Save to
  ini File".
- GUI on Linux: the app is named `ardop-tnc` to desktops, so docks find its
  icon.

### Added

- **ARQ session statistics log.** At the end of each ARQ session the TNC
  adds ARDOP_Win's statistics block to
  `ARDOP_WinTNC_ARQSession_<date>.log`, while "Accumulate Stats" is on (the
  default). `ardop-gui` writes it in its `Logs` folder; `ardop-tnc` writes
  it beside its `--log` file.
- An app icon, redrawn from ARDOP_Win's, on every platform.
- A headless package for 64-bit Arm Linux,
  `ardop-cpp-<version>-Linux-aarch64.tar.gz`.

### Fixed

- Windows: `use-ardop-cpp.ps1` now works in Windows PowerShell 5.1 when
  started with `powershell -File`. This was beta 1's known issue.

### Packaging

- macOS: the DMG is signed with ARSFI's Developer ID and notarized by Apple.

## 1.0.0-beta.1 (2026-12-08)

The first beta.

- The modem and protocol of ARDOP_Win 1.0.2.9 (classic modes only: no OFDM,
  LDPC or Burst), checked frame for frame against ARDOP_Win's own vectors.
- `ardop-tnc`, the headless TNC, and `ardop-gui`, the TNC with ARDOP_Win's
  window, menus, setup form and the PTT part of Optional Radio Setup.
- The standard ARDOP TCP host interface, for Winlink Express, Pat and
  MacWinlink. `VERSION` answers `ARDOP_CPP_<version>`.
- Sound cards through miniaudio; PTT by the host, or on a serial port's
  RTS/DTR lines. CAT rig control is not ported.
- Windows: `ARDOP_Win.exe` and `use-ardop-cpp.ps1`, to run ARDOP_CPP in place
  of ARDOP_Win in a Winlink Express install.
- Differences from ARDOP_Win 1.0.2.9, all listed in `docs/PORTING.md`. The
  main ones:
  - a received data block whose CRC passes must also agree with its
    Reed-Solomon parity (the receive guard);
  - a `PINGACK` is always reported to the host;
  - PTT is released if the sound card stops taking a frame, and by a
    separate timer if the TNC is stuck;
  - a host that sends an endless command line, or stops reading, is
    disconnected.
- Packages: macOS universal DMG, Windows x64 ZIP, Linux x86_64 tar.gz
  (headless) and AppImage (GUI), each with a SHA-256 file and a CycloneDX
  SBOM.
- Known issue: `use-ardop-cpp.ps1` fails in Windows PowerShell 5.1 when
  started with `powershell -File`.
