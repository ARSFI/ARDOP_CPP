# ARDOP_CPP beta: notes for testers

Thank you for testing. ARDOP_CPP is a cross-platform port of ARSFI's
ARDOP_Win TNC. The 1.0.0 betas aim at **parity with ARDOP_Win 1.0.2.9**:
the same frames, timing and host interface, so Winlink Express, Pat and
MacWinlink can use it in place of ARDOP_Win. If you find something it
does differently from ARDOP_Win, please report it. That is exactly what
the beta is for.

This is beta software. Watch your transmitter the first few times, and
keep your usual TNC at hand.

## New in beta 6

No change to frames, timing or modes since beta 4.

- **New licence:** PolyForm Noncommercial 1.0.0, free for noncommercial use,
  including amateur radio, in place of MIT. `LICENSE.md` and
  `LICENSE-EXCEPTION.md` are in every package.

## New in beta 5

No change to frames, timing or modes since beta 4.

- **The busy detector computes its spectrum with a different FFT**, for
  licensing. It should decide exactly as before. **Please report a channel
  called busy, or clear, when beta 4 or ARDOP_Win would say otherwise.**
- **Smaller Windows package:** files the TNC never used are gone.
- **Licence notices and source code:** the notices are complete, and each
  release has a `-sources.tar` file with the source of the libraries.

## New in beta 4

No change to frames, timing or modes since beta 3.

- **ARDOP_Win's debug log.** The TNC now writes
  `ARDOP_WinTNC_Debug_<date>.log` in its `Logs` folder, as ARDOP_Win does:
  every frame heard and sent, PTT, and each ARQ decision, with millisecond
  times. It is on by default (**Enable TNC debug logging** in **File >
  Virtual TNC Setup**); the headless `ardop-tnc` writes it beside its
  `--log` file. **Please send it with any report of a session that
  connects and then stalls.** See [Reporting a problem](#reporting-a-problem).
- **A clearer waterfall, and a window that can be made smaller.** The
  waterfall and spectrum show twice the frequency detail, drawn at your
  screen's full resolution in smooth colours instead of large blocks, and
  the spectrum is a smooth trace. Drag the window's edge to make it smaller
  beside your other programs; the size is remembered. A click on the
  waterfall tunes in finer steps. Nothing sent on the air changes.
- **The ARQ session statistics log:** "Remote Reported My Leader" was
  always 0. It now shows what the other station reported, as ARDOP_Win
  does.

## New in beta 3

No change to frames, timing or modes since beta 2.

- **ARDOP TNC stays open when its host disconnects, if you started it
  yourself** (for MacWinlink or Pat). Closing a session no longer closes
  the TNC: the next session connects to the same window. To turn it off,
  clear **Keep running when the host disconnects** in **File > Virtual TNC
  Setup** (Host Interface). Winlink Express, which starts the TNC itself,
  still closes it, as with ARDOP_Win. See
  [When the host disconnects](#when-the-host-disconnects).
- **Comma-decimal locales (German, French and many others), GUI on macOS
  and Linux.** Frequencies and other numbers sent to the host, and the ARQ
  session log, used a comma. Fixed. If a host misread the dial frequency,
  please test again.
- **Windows user names and folders with accented or non-Latin
  characters.** Settings and logs could go to a wrongly named folder or
  fail to save. Fixed on Windows 10 version 1903 and later. Settings a
  beta saved in a wrongly named folder are not moved, so if you were
  affected, set up once more.
- **PTT is released when the terminal or console goes away.** Closing the
  terminal or the Windows console window, logging off or shutting down now
  closes `ardop-tnc` properly, as Ctrl-C does.
- **An internal error closes the TNC down** instead of ending the program
  at once. PTT is released and the log says why.
- **GUI:** a settings dialog opened as the TNC closes no longer hangs for
  2 seconds.

## New in beta 2

- **ARQ bandwidth defaults to 2000MAX.** ARDOP_Win's default is 500MAX.
  The default only applies when no bandwidth is saved. **If you saved
  settings in beta 1**, your `ARDOP_Win TNC.ini` keeps
  `ARQBandwidth=500MAX`. Choose 2000MAX under **ARQ Bandwidth** in
  **File > Virtual TNC Setup**, or let your host set it (`ARQBW`).
  Winlink Express and Pat send `ARQBW` before they connect.
- **The ARQ session statistics log.** At the end of each ARQ session, the
  TNC adds ARDOP_Win's statistics block to
  `ARDOP_WinTNC_ARQSession_<date>.log` in its `Logs` folder, as ARDOP_Win
  does. It does so while **Accumulate Stats** is on in Setup, the
  default. The headless `ardop-tnc` writes it beside its `--log` file.
- **An app icon**, redrawn from ARDOP_Win's, on every platform.
- **macOS:** the DMG is signed with ARSFI's Developer ID and notarized by
  Apple.
- **Windows:** `use-ardop-cpp.ps1` now also works in Windows PowerShell
  5.1 when started with `powershell -File`. That was beta 1's known issue.
- **The window:**
  - the waterfall shows only the part ARDOP_Win shows, with 1500 Hz in
    the middle;
  - on macOS and Linux the setup forms say **Save Settings**, not "Save to
    ini File".

## What is in each package

| Package | Contents |
|---|---|
| `ardop-cpp-<version>-macOS-universal.dmg` | `ARDOP TNC.app` (the TNC with its window), `bin/ardop-tnc` (headless, for Terminal), the licence and notices |
| `ardop-cpp-<version>-Windows-x64.zip` | `bin\ardop-gui.exe` (the TNC with its window), `bin\ardop-tnc.exe` (headless), `bin\ARDOP_Win.exe` and `bin\use-ardop-cpp.ps1` (for Winlink Express, below), the Qt and Visual C++ runtime DLLs, the licence and notices |
| `ardop-cpp-<version>-Linux-x86_64.tar.gz` | `bin/ardop-tnc` (headless), a systemd user unit, the licence and notices |
| `ardop-cpp-<version>-Linux-x86_64.AppImage` | the TNC with its window (`ardop-gui`) and its Qt libraries, in one file |
| `ardop-cpp-<version>-Linux-aarch64.tar.gz` | as the x86_64 tarball, for the Raspberry Pi and other 64-bit Arm Linux (headless) |

Each package has a `.sha256` file beside it. To check a download:
`shasum -a 256 -c <file>.sha256` on macOS, `sha256sum -c <file>.sha256` on
Linux, or `Get-FileHash <file>` in PowerShell, comparing by eye.

## Installing

The macOS package is signed with ARSFI's Developer ID and notarized by
Apple, so it opens like any other download. The Windows and Linux
packages are **not code-signed yet**, so Windows warns the first time.

### macOS (13.3 or later, Apple silicon or Intel)

1. Open the DMG and drag **ARDOP TNC** to Applications.
2. Open it. macOS asks once whether to open an app downloaded from the
   internet: choose **Open**.
3. On first use, macOS asks whether ARDOP TNC may use the **microphone**.
   That is how a TNC hears the radio: allow it. If you decline, the TNC
   hears silence. You can change it later in **Privacy & Security >
   Microphone**.

To use `bin/ardop-tnc` from Terminal, copy it somewhere on your PATH. Run
it from Terminal the first time, so the microphone prompt is for Terminal.

(Beta 1's DMG was not signed: macOS said it could not verify the app, and
it had to be allowed under **System Settings > Privacy & Security > Open
Anyway**.)

### Windows 10 or 11 (x64)

1. Before unpacking the ZIP, right-click it, choose **Properties**, tick
   **Unblock** and click OK. Otherwise Windows marks every file inside as
   downloaded.
2. Unpack it to a folder of its own, for example
   `C:\Program Files\ARDOP_CPP` or `C:\ARDOP_CPP`.
3. If SmartScreen says "Windows protected your PC", click **More info**,
   then **Run anyway**.

### Linux (x86_64, and arm64 headless)

The Linux packages need glibc 2.38 or newer, for example Ubuntu 24.04,
Debian 13 or Fedora 39. Raspberry Pi OS Bookworm (glibc 2.36) is too old.

For the window, make the AppImage executable (`chmod +x` it) and run it.
On Wayland desktops it runs through XWayland.

For the headless TNC, unpack the tarball and put `bin/ardop-tnc` on your PATH (the systemd unit
expects `~/.local/bin/ardop-tnc`). If the sound devices you expect are
missing, list what it sees with `ardop-tnc --list-devices`. Use
`--audio-backend alsa` to get ALSA devices where PipeWire or PulseAudio is
the default. The unit file in `share/ardop-cpp/systemd/` runs it as a user
service. Edit its `ExecStart` for your sound card first.

## Using it with your host program

The TNC listens for its host on **127.0.0.1, command port 8515** (data
port 8516), like ARDOP_Win. It answers `VERSION` with
`ARDOP_CPP_<version>`, which is how hosts can tell it apart.

### Winlink Express (Windows)

Winlink Express starts `ARDOP_Win.exe` from its own install folder. The
package's script puts ARDOP_CPP in its place, and can put ARDOP_Win back:

1. Close Winlink Express.
2. In PowerShell, in the package's `bin` folder, run
   `.\use-ardop-cpp.ps1 -Install 'C:\RMS Express'` (use your install
   folder).
   - It keeps the original as `ARDOP_Win.exe.before-ardop-cpp`.
   - From then on, Winlink Express starts ARDOP_CPP's window, with its own
     `ARDOP_Win TNC.ini` and `Logs` folder in the install folder, as
     ARDOP_Win does.
   - If scripts are blocked, first run
     `Set-ExecutionPolicy -Scope Process Bypass`.
3. Use Winlink Express as usual. The TNC window shows "ARDOP 1, parity with
   ARDOP_Win 1.0.2.9" in **File > About**.
4. To go back: `.\use-ardop-cpp.ps1 -Restore 'C:\RMS Express'`.

Winlink Express keeps its own ARDOP settings (bandwidth, drive level,
devices) and sends them to the TNC as it would to ARDOP_Win.

### Pat (macOS, Linux, Windows)

Pat expects a TNC that is already running and stays running. Start the
headless TNC with `--keep-listening`:

```
ardop-tnc --keep-listening --capture "USB Audio CODEC" --playback "USB Audio CODEC"
```

In Pat's configuration, `"ardop": { "addr": "localhost:8515", ... }` is
the default. A device name matches on the part in parentheses, ignoring
case. `ardop-tnc --help` lists every option.

### MacWinlink 1.0.1 and later

MacWinlink no longer includes its own ARDOP modem. Start ARDOP TNC
yourself, then in MacWinlink's **Settings > ARDOP** leave TNC Host empty
(this Mac) and Command Port `8515`. MacWinlink recognises ARDOP_CPP and
sends the drive level on Winlink Express's scale. (MacWinlink 1.2 test
builds had a **Managed by** picker; choose **Network** there.)

### When the host disconnects

- **You started ARDOP TNC** (from Finder, for MacWinlink or Pat): since
  beta 3 it stays open when the host disconnects, ready for the next
  session. Any session is ended at once and it stops answering calls until
  a host connects again. To close it with the host instead, as ARDOP_Win
  does, clear **Setup > Host Interface > Keep running when the host
  disconnects**.
- **A host started it** (Winlink Express, with `TCPIP <port> <address>`):
  it closes when the host disconnects, as ARDOP_Win does, whatever that
  setting says.
- The headless `ardop-tnc` exits when its host leaves unless you give it
  `--keep-listening`.

## Settings, devices and PTT

- **ARDOP TNC window:**
  - **File > Virtual TNC Setup** sets the sound devices, ports and drive
    level.
  - **File > Optional Radio Setup** sets PTT on a serial port's RTS/DTR.
  - Settings are kept in `ARDOP_Win TNC.ini`:
    - on macOS, in `~/Library/Application Support/ARDOP TNC`;
    - on Windows, in `%LOCALAPPDATA%\ARDOP TNC`;
    - beside `ARDOP_Win.exe` when Winlink Express starts it.
- **PTT:**
  - By default the TNC asks the host to key the radio (`PTT TRUE`), as
    ARDOP_Win does when radio control is off.
  - VOX and SignaLink-style interfaces need nothing.
  - Serial RTS/DTR keying works from Optional Radio Setup, or with
    `ardop-tnc --ptt COM3` (`/dev/ttyUSB0`, `/dev/cu.usbserial-...`).
  - **CAT keying and CAT rig control are not in the TNC.** Let your host
    program do CAT (Winlink Express, Pat and MacWinlink all can).
- **Drive level** uses ARDOP_Win's scale. Start from your ARDOP_Win setting
  and check your ALC.

## Where things are different from ARDOP_Win

These are known and deliberate. `docs/PORTING.md` in the source has every
one, with the reason.

- `VERSION` answers `ARDOP_CPP_<version>`, not `ARDOP_Win_1.0.2.9`.
- **Safety additions** (behaviour only when something has already failed):
  - If the sound card stops taking a frame, PTT is released 2 s after the
    frame should have ended and the sound card is restarted.
  - A serial PTT line is dropped by a separate timer even if the TNC is
    stuck.
  - A host that sends a command line with no end (over 64 KiB), or stops
    reading what the TNC sends (over 16 MiB), is disconnected.
- A `PINGACK` is always reported to the host. ARDOP_Win's 5 s window
  depended on your time zone.
- With no bandwidth saved, ARQ sessions use 2000MAX, not 500MAX.
- The waterfall and spectrum are finer and smoother than ARDOP_Win's, and
  the window can be resized. Only the display differs.
- The ARQ session statistics log names ARDOP_CPP and its version, and
  always writes dates as `2026-12-08`, whatever the computer's date
  format.
- **Not ported:**
  - CAT rig control;
  - the test form and the `.chm` help.
- No OFDM, LDPC or Burst modes: those belong to ARDOP 2.

## Reporting a problem

Please include:

1. **The version:** **File > About**, `ardop-tnc --version`, or the
   `VERSION` line in your host's log.
2. **The OS and audio set-up:** the sound card or radio interface, and how
   PTT is done.
3. **What happened, and what ARDOP_Win does in the same situation**, if you
   know.
4. **The TNC's log.**
   - **Logs > View Log File...** in the window. Files are named
     `ARDOP_TNC_<date>.log`, one per UTC day, in the `Logs` folder beside
     the settings.
   - Headless: run with `--log <file>`.
   - **The debug log**, `ARDOP_WinTNC_Debug_<date>.log` in the same
     folder (headless: beside the `--log` file). It shows every frame and
     ARQ decision, so it matters most for a session that stalls or fails.
5. **For a decoding or timing problem, a recording.**
   - Run `ardop-tnc` with `--write-wav <folder>`. It saves what the TNC
     hears (`rx-*.wav`) and each frame it sends (`tx-*.wav`).
   - Send the files around the problem. Recordings let us turn your problem
     into a test case.

Send reports to the beta coordinator, or as an issue on ARSFI/ARDOP_CPP if
you have access to it.
