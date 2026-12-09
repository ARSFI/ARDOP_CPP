# ARDOP_CPP code base review, 2026-12-09

Scope: structure, comments and documentation, code quality, tests and repo
hygiene. This is a review only: no source was changed.

**Reviewed revision:** `origin/main` at `577e20c` (tag `v1.0.0-beta.2`), in a
detached scratch worktree. All `file:line` references are to that revision.
The local `main` in this checkout is at `126d13c`, three merged PRs (#16, #17,
#18) behind `origin/main`, so line numbers will differ slightly until it is
pulled.

Sizes: **S** is under half a day, **M** is one to three days, **L** is a week
or more. **RISKY** marks anything that touches waveform, protocol or
host-visible output.

## Verdict

The code is in good shape for a beta. No Critical findings.

- It is well structured. The module layering in `CLAUDE.md` holds in the
  code: no module includes a header from a higher one (checked by include
  paths in every `src/` module).
- It is well commented at the routine level. Every ported routine names the
  VB routine it came from, and each deviation says why it exists.
- It builds with zero compiler warnings and passes every test, including
  under ASan+UBSan and TSan (details below).

The work worth doing is mostly outside the modem:

1. The release and test process now lives only in GitHub Actions workflows
   that cannot run.
2. Two portability defects in the apps (locale on Linux/macOS GUI, non-ASCII
   paths on Windows). Neither was reproduced in the running GUI.
3. The README has fallen behind beta.2.
4. Some structural debt: two very large functions, an app directory that
   doubles as a library, and copied helper functions.

## What was run

| Check | Result |
|---|---|
| `debug` preset, Apple clang, `-Wall -Wextra -Wpedantic -Wconversion -Wdouble-promotion -Wshadow` | 0 compiler warnings; 2 linker warnings (duplicate libraries, see P8) |
| `ctest --preset debug` | 201 of 201 pass |
| `asan` preset (ASan + UBSan) | 201 of 201 pass |
| `tsan` preset | 201 of 201 pass, no race reports |
| Every ctest entry runs a test | 194 doctest cases, 194 ctest entries, each ran exactly 1 case; plus 3 script tests and 4 fuzz seed replays |

Not run: Linux (Docker), Windows (MSVC), the Qt GUI build, and the `fuzz`
preset. The GUI and Windows findings below come from reading the code.

## Critical

None.

## Important

### I1. The build, test and release process exists only as blocked CI workflows (M)

`.github/workflows/ci.yml` (341 lines) is the only executable description of
the compiler matrix, the GUI snapshot checks, the package start-up checks and
the SBOM checks. ARSFI's Actions are blocked by billing, so none of it runs.
The repo has no local equivalent: no Dockerfile, no Linux or Windows script.

The process actually used for beta.2 has already drifted from the repo:

- The beta.2 release has five packages, including
  `ardop-cpp-1.0.0-beta.2-Linux-aarch64.tar.gz`. `docs/BETA.md` lists it.
- `scripts/release/draft-release.sh:42` knows four platforms, its test
  (`tests/release/draft_release_test.sh:81`) checks for twelve files, and
  `README.md:86-89,105` says four packages.
- Nothing in the repo says how the aarch64 package was built.

Recommendation: add `scripts/ci/` with a Linux Docker script, a Windows MSVC
script and a macOS script that run the same steps as the workflow, and make
the workflow call them. Add aarch64 to the release script and its test.
No effect on TNC behaviour.

### I2. The GUI on Linux and macOS runs the modem in the user's numeric locale (S)

`QApplication` (`apps/ardop-gui/main.cpp:83`) calls `setlocale(LC_ALL, "")`
on Unix, which is Qt's documented behaviour. Nothing in the repo sets it
back. Several places in the modem then depend on the C locale:

| Site | Call | Effect in a comma-decimal locale |
|---|---|---|
| `src/host/command_processor.cpp:94` | `snprintf("%.3f")` | `FREQUENCY` replies carry `0,500` |
| `src/host/command_processor.cpp:83` | `strtod` | a host argument `1.5` parses as 1 |
| `src/core/callsign.cpp:63` | `strtod` | the same, for an SSID |
| `src/protocol/monitor.cpp:20` | `snprintf("%.1f")` | the offset label |
| `src/protocol/session_stats.cpp:22` | `snprintf("%.14e")` | the ARQ session log that hf-modem-bench parses |

I confirmed the C library effect on this Mac: under `de_DE.UTF-8`,
`snprintf("%.3f", 0.5)` gives `0,500` and `strtod("1.5")` gives 1. I did not
build the GUI, so the Qt half is from Qt's documentation, not observation.
The headless `ardop-tnc` never calls `setlocale` and is not affected.
`apps/ardop-tnc/ini_file.cpp:39` already parses in the classic locale.

Fix: `setlocale(LC_NUMERIC, "C")` straight after `QApplication` is
constructed, and a test that formats under a comma locale. This changes
host-visible text only where it is wrong today.

### I3. Windows: file paths with non-ASCII characters are handled in two encodings (S to M)

Paths travel as narrow `std::string`. On Windows they are read in two ways:

- Qt gives UTF-8 (`toStdString()`, `apps/ardop-gui/main.cpp:100,129`).
- `std::ifstream`, `std::ofstream` and `std::filesystem::path(std::string)`
  read the ANSI code page (`apps/ardop-tnc/ini_file.cpp:95,104`,
  `apps/ardop-tnc/session_log.cpp:64`, `apps/ardop-gui/main.cpp:134`).
- `argv` arrives in the ANSI code page and is then read back as UTF-8
  (`apps/ardop-gui/main.cpp:95,116`).

The default data folder is `%LOCALAPPDATA%\ARDOP TNC`, which contains the
user name. A Windows account such as `Jürgen` would get its INI and logs in a
wrongly named folder, or not at all. Not reproduced: I had no Windows build.

Fix (S): an application manifest with `activeCodePage` UTF-8 for
`ardop-gui.exe` and `ardop-tnc.exe`. Neither `.rc.in` has a manifest today.
The fuller fix (M) is to carry `std::filesystem::path` instead of strings.

### I4. README is behind beta.2, and there is no changelog (S)

- `README.md:25` says the Winlink Express check on Windows is still to run.
  `docs/INTEROP.md:122` records it as done on 2026-12-08.
- `README.md:51` says the first configure downloads doctest. It also always
  downloads miniaudio (`cmake/ArdopMiniaudio.cmake`).
- `README.md:86-89,105`: four packages, not five (see I1).
- `README.md:131-147`, the Layout table:
  - omits `src/rig`, `fuzz`, `packaging`, `scripts`, `tools/channel`,
    `tools/decode` and `tools/interop`;
  - puts busy detection in `src/protocol` (it is `src/core/busy_detector.cpp`);
  - describes `docs` without `BETA.md` or `INTEROP.md`.
- `README.md:149` points to `~/Developer/ARDOP/ardop-cpp-plan/`, a folder on
  one machine. 31 places in code, tests and docs cite "plan 05 item N" or
  "plan 16" from it, and 19 more cite "review 2026-12-07 I4" and the like. A
  reader of the repo cannot follow any of them.
- There is no `CHANGELOG.md`. Release notes exist only as the "New in beta 2"
  section of `docs/BETA.md` and the GitHub release text.

The CLI help matches the docs: every option named in `README.md` and
`docs/BETA.md` is parsed by `apps/ardop-tnc/options.cpp`, and the reverse.

### I5. Two very large functions and raw frame-type numbers (M to L, RISKY)

- `CommandProcessor::process`, `src/host/command_processor.cpp:161`, is 512
  lines: one `if / else if` chain over every host command.
- `Modem::processRcvdArqFrame`, `src/protocol/modem_arq.cpp:187`, is 440
  lines: a switch over protocol state with nested frame handling.
- `Modem` has about 95 data members (`src/protocol/include/ardop/protocol/modem.hpp:320-432`).
- Frame types are raw hex throughout: about 170 literals such as `0x29`,
  `0x2C`, `0x2D`, `0x2E`, `0x3E` across `src/core` and `src/protocol` (60 in
  `modem_arq.cpp` alone), each explained by a nearby comment or not at all.

All of this mirrors the VB on purpose, and that has real value while the port
is being checked against upstream line by line.

Recommendation, in two steps:

1. Named constants for the frame types (S to M). This is mechanical and
   cannot change behaviour if done as `constexpr` values.
2. One handler per command and per protocol state (M to L), after 1.0.0. The
   ARQ conformance vectors and the host command vectors must pass unchanged.

### I6. `apps/ardop-tnc` is both a program and a library (M)

`apps/ardop-tnc/CMakeLists.txt` builds `ardop_tnc_engine` from `engine`,
`engine_thread`, `ini_file`, `options`, `radio_setup`, `session_log` and
`setup`. The GUI and the tests link it, and it exports the app's source
folder as its include path, so they write `#include "engine.hpp"` with no
module prefix. It is the one place the "each module has its own include root"
rule does not hold.

Recommendation: move it to `src/tnc` with `include/ardop/tnc/`, leaving only
`main.cpp` in `apps/ardop-tnc`. No behaviour change.

### I7. Copied helper functions (S to M, part RISKY)

| Helper | Copies | Where |
|---|---|---|
| `upper` | 11 | `callsign.cpp:25`, `demodulator_fsk.cpp:26`, `command_processor.cpp:23`, `device_port.cpp:31`, `protocol/text.hpp:14`, `ini_file.cpp:25`, `options.cpp:23`, `setup.cpp:19`, two tests, plus `trimUpper` and `upperTrimmed` twice |
| `trim` | 8 | the same files, plus `launcher.cpp:9` |
| UTC time to text | 5 | `modem.cpp` (`timestampEx`), `session_log.cpp`, `engine.cpp:226`, `apps/ardop-tnc/main.cpp:27`, `apps/ardop-gui/main.cpp:54,67`; four carry their own `gmtime_s` / `gmtime_r` `#ifdef` |
| `12000` | 23 sites in 10 files | beside `audio::kModemSampleRate` and `channel::kSampleRate` |

The `trim` copies do not all behave the same: `protocol/text.hpp:20` trims
spaces only, the others trim all white space. Any merge must keep each call
site's rule, because the result reaches the host. That part is RISKY; the
time and sample-rate merges are not.

## Polish

### P1. The engine worker has no exception barrier (S)

`EngineThread::run` (`apps/ardop-tnc/engine_thread.cpp:114`) and
`EngineThread::call` (`engine_thread.hpp:96`) let any exception from an
action or from the modem reach `std::terminate`. The only `throw` in `src/`
is in the `Resampler` constructor, so this is a guard, not a known crash.

Also, an action posted after the loop's last pass is never run or dropped, so
`call()` blocks the GUI thread for its full timeout (2 s by default).

### P2. A discarded playback can clip the start of the next frame (S, RISKY)

`DevicePort::discardPlayback` (`src/audio/device_port.cpp:375`) sets a flag
that the audio callback acts on later (`:187`). If a new frame is written
before the callback runs, the callback clears the new frame's first samples
too. It needs `stop()` and `play()` within one audio period, so it is
unlikely. It affects transmit audio timing, not waveform content.

### P3. No clean shutdown when a terminal closes (S)

`apps/ardop-tnc/main.cpp:93-94` handles `SIGINT` and `SIGTERM` only. Closing
a Windows console window or a POSIX terminal (`SIGHUP`) ends the process
without `Engine::shutdown`, which is what releases PTT.

### P4. Host send queue is quadratic when backed up (S)

`Connection::flush` (`src/host/tcp_server.cpp:128`) erases from the front of
a vector on every partial send. The queue may hold up to 16 MiB.

### P5. Test hooks in the GUI's `main` (S)

`apps/ardop-gui/main.cpp:82` is a 151-line `main`, a third of which is the
`ARDOP_GUI_SNAPSHOT` and `ARDOP_GUI_A11Y_DUMP` hooks. Move them to their own
function.

### P6. Dormant receive options in the demodulator (S)

`ReceiveSettings::phaseRampFix` and `refine600BaudTiming`
(`src/core/include/ardop/core/demodulator.hpp:94-100`) are never set by the
TNC. Only `ardop-thresholds` and `ardop-decode` set them. Decide whether each
ships, and remove or document the other. Removing a flag that is off changes
nothing on air.

### P7. No licence line in source files (S)

`LICENSE.md` is MIT, and `src/core/reed_solomon.cpp:1-14` keeps Rockliff's
notice as it must. No other source file carries a copyright or SPDX line.
Add `SPDX-License-Identifier: MIT` to each.

### P8. CMake details (S)

- No preset builds the GUI or a package; the README gives raw `-D` flags.
- `tests/CMakeLists.txt:26` names libraries that already come in
  transitively, which gives the linker's "ignoring duplicate libraries"
  warning.
- `CMakeLists.txt:23`: option help text carries a milestone label.
- The `asan` and `tsan` presets are hidden on Windows, and there is no MSVC
  `/fsanitize=address` preset.
- No Linux arm64 or Windows arm64 preset, though an aarch64 package ships.

### P9. DSP constants are not explained in place (S to M)

Routine headers map to the VB very well. Inside the routines the numbers are
bare. For example `Demodulator::searchForLeader`
(`src/core/demodulator.cpp:165-235`) uses 1200 samples, 56 bins, and bin
offsets 122.5, 147.5 and 152.5 with no note that bins are 10 Hz wide and the
two leader tones sit at 1475 and 1525 Hz. A maintainer needs the VB open to
follow it. Comments only: no risk.

### P10. `docs/PORTING.md` table cells are too long to review (S)

Some cells run past 1,000 characters (for example `docs/PORTING.md:226`). A
change to one sentence shows as a whole-row diff. Split the long rows into
subsections.

### P11. Tests that drop out without saying so (S)

`tests/CMakeLists.txt:52-84` adds some tests only `if(TARGET ...)`,
`if(UNIX AND ARDOP_BASH)` or `if(Python3_Interpreter_FOUND)`. On Windows the
draft-release and Qt-notices tests do not exist, and nothing reports it. This
is the same class of problem as the earlier `;` in test names: print a
`message(STATUS ...)` for each test left out.

The earlier defect itself is fixed and guarded
(`tests/CMakeLists.txt:38-46`), and I found no other test that never runs.

### P12. The GUI has no automated test that can run today (M)

`src/display` is tested. `apps/ardop-gui` (about 1,600 lines) is covered only
by the workflow's snapshot steps, which are blocked (see I1).

### P13. Repo hygiene (S)

| Item | State | Suggestion |
|---|---|---|
| `origin/feature/logstats` | merged by PR #17 | delete the remote branch |
| local `feature/logstats`, `fix/beta1-feedback` | merged into `origin/main` | delete, with their worktrees |
| local `m6/sbom` | patch already upstream | delete, with its worktree |
| local `m6/appimage`, `m6/combined` | 1 commit each, 13 to 23 behind; the work landed through PR #11 and #17 in another form | confirm, then delete |
| local `m6/windows-arm64` | 1 unpushed commit: CI for Windows on Arm | decide: push as a PR, or drop |
| local `ardop2` | active ARDOP 2 work | leave |
| local `main` | 3 PRs behind `origin/main` | pull |
| `CLAUDE.md`, `tools/vectors/check_swiftardop.py:6`, `tools/upstream_triage.py:4` | cite paths under `~/Developer` | say "a clone of ARSFI/ARDOP" instead |

Nothing stray is tracked. `.gitignore` covers `build/`, `.cache/` and the
harness outputs. `tests/vectors` is 30 MB (307 WAV, 315 JSON), which is fine
for a conformance corpus but will keep growing; Git LFS is worth a thought
before ARDOP 2 vectors arrive. Vendored code is limited to test helpers
written for this repo (`tests/support/json.hpp`, `sha256.hpp`); miniaudio and
doctest are fetched and pinned by SHA-256.

## What is already right

- Real-time rule kept: the audio callbacks (`src/audio/device_port.cpp:177-200`)
  touch only the lock-free ring and atomics.
- Protocol state is single-threaded with an injected clock, and the two
  cross-thread queues are small and mutex-guarded.
- Serial PTT has a watchdog on its own thread (`src/rig/radio_ptt.cpp`).
- The host link bounds what a host can make the TNC hold, and the framers
  survive being reset from inside their own callbacks
  (`src/host/host_link.cpp:41-75`).
- No `TODO`, `FIXME`, `#if 0`, raw `new`/`delete` outside Qt parent
  ownership, or mutable globals beyond the signal flag.
- Platform `#ifdef`s are confined to five source files (`tcp_server.cpp`,
  `serial_port.cpp`, `engine.cpp` and the two `main.cpp`), plus the
  Windows-only launcher.

## Recommended order

Each step keeps on-air and host-visible behaviour as it is today unless
marked.

| # | Step | Finding | Size | Risk to bit-compatibility |
|---|---|---|---|---|
| 1 | Pull `main`; delete merged branches; decide `m6/windows-arm64` | P13 | S | none |
| 2 | Bring README up to beta.2; add `CHANGELOG.md`; replace private plan references | I4 | S | none |
| 3 | Local CI scripts (Docker, MSVC, macOS); aarch64 in the release script and its test | I1 | M | none |
| 4 | Pin `LC_NUMERIC` in the GUI, with a test | I2 | S | host text changes only where wrong today |
| 5 | UTF-8 code page manifest for the Windows programs | I3 | S | none |
| 6 | Exception barrier in the worker; `SIGHUP` and console-close handling | P1, P3 | S | none |
| 7 | Report tests left out at configure time; SPDX lines; CMake presets | P11, P7, P8 | S | none |
| 8 | Merge the time and sample-rate helpers; DSP constant comments | I7 (part), P9 | S to M | none |
| 9 | Move the engine library to `src/tnc` | I6 | M | none |
| 10 | Named frame-type constants | I5 step 1 | S to M | **RISKY**: must stay value-for-value; all vector tests must pass unchanged |
| 11 | Merge `upper` / `trim`, keeping each site's rule | I7 (part) | S | **RISKY**: host-visible text |
| 12 | Fix the playback discard race | P2 | S | **RISKY**: transmit audio timing |
| 13 | Decide the two dormant receive options | P6 | S | **RISKY** only if one is turned on |
| 14 | Split `process` and `processRcvdArqFrame` into handlers, after 1.0.0 | I5 step 2 | M to L | **RISKY**: protocol and host behaviour; conformance vectors are the gate |

Steps 1 to 9 can go before 1.0.0. Steps 10 to 14 should each be their own PR
with the full vector suite run on all three platforms, and 14 should wait
until 1.0.0 is out.
