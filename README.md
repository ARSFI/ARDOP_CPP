# ARDOP Cross Platform Project (CPP) – cross-platform ARDOP TNC (C++)

The name reads two ways. **CPP** is C++, the language it is written in,
and **CPP** is Cross-Platform Project, what it is for: one ARDOP TNC,
built from one source, for Windows, macOS and Linux.

ARDOP_CPP is a C++ port of ARSFI's ARDOP_Win TNC, with a Qt 6 GUI and a
headless mode. Hosts (Winlink Express, Pat, MacWinlink) connect over the
standard ARDOP TCP host interface. Downloads are to be hosted on
winlink.org.

- **Upstream spec:** ARDOP_Win **1.0.2.9** (ARSFI/ARDOP `bc11cb3`), classic
  modes only. OFDM/LDPC/Burst waits until upstream freezes them.
- **Versions:** 1.x is **ARDOP 1**, a parity version of today's
  ARDOP_Win 1.0.2.9: the betas are 1.0.0-beta.1, beta.2, ..., then 1.0.0
  and 1.0.x fixes. 2.0.0 is kept for **ARDOP 2**, once Phil's new work is
  in. The TNC says which it is in the About box, its log, and the host's
  `VERSION` reply (`ARDOP_CPP_1.0.0-BETA.5`); release and beta tags are
  `v<version>` (`v1.0.0-beta.5`). [CHANGELOG.md](CHANGELOG.md) lists what
  each one changed.
- **Status:** milestones M0 to M3 are done: the modem and protocol
  reproduce ARDOP_Win 1.0.2.9 frame for frame (`tests/vectors` holds
  ARDOP_Win's own frames, noisy and channel cases, and scripted ARQ
  exchanges). M4, the headless TNC `ardop-tnc`, interoperates with
  ardopcf and Pat on Linux and macOS, and on Windows with ARDOP_Win
  1.0.2.9 in Winlink Express, over real audio through a channel simulator
  ([docs/INTEROP.md](docs/INTEROP.md)). M5, the Qt GUI
  `ardop-gui`, has ARDOP_Win's window, menus, setup form and the PTT part
  of its Optional Radio Setup; the live screen-reader checks are still to
  run. M6 has started: CI builds unsigned packages (below); a release's
  macOS DMG is signed with ARSFI's Developer ID and notarized; no
  installers, and no signed Windows builds yet. Deviations from upstream
  are in
  [docs/PORTING.md](docs/PORTING.md).
- **Beta testers:** [docs/BETA.md](docs/BETA.md) covers installing the
  packages, using the TNC with Winlink Express, Pat and
  MacWinlink, and what to send with a report. Beta packages include it.

## Build

Requires CMake ≥ 3.25 and a C++23 compiler: MSVC 2022 17.10+, GCC 14+,
Clang 19+ or Apple clang 16+ (Xcode 16+).

```bash
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

Other presets: `release`, `ci` (warnings as errors), `macos-universal`,
`asan`, `tsan`, and `fuzz` (libFuzzer targets for the host link, Reed-Solomon
and the receive path; Clang with libFuzzer, see `fuzz/CMakeLists.txt`; every
test build replays their seed corpus). The first configure downloads
miniaudio (the sound card layer) and, for the tests, doctest; both are
pinned by SHA-256.

GitHub Actions is not running for this repository at present. The CI build
jobs are run locally instead: `scripts/ci/linux-docker.sh` (GCC 14, Clang
19, ASan + UBSan and TSan in Docker), `scripts/ci/macos.sh` and
`scripts\ci\windows.cmd`. The release packages have scripts there too. See
[scripts/ci/README.md](scripts/ci/README.md).

The GUI needs Qt 6.5 or later (Widgets), linked dynamically. With
Homebrew's Qt on macOS:

```bash
cmake -S . -B build/gui -DARDOP_BUILD_GUI=ON -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt
cmake --build build/gui --target ardop-gui
```

`ardop-gui` takes the same command line, INI file and host interface as
`ardop-tnc`. It keeps its settings in `ARDOP_Win TNC.ini` (ARDOP_Win's
format, so an existing file can be copied in) and a log a day in `Logs`,
both in the user's application data folder (`~/Library/Application
Support/ARDOP TNC` on macOS, `%LOCALAPPDATA%\ARDOP TNC` on Windows,
`~/.config/ARDOP TNC` on Linux); `--data-dir <dir>` keeps both in
`<dir>` instead (as ARDOP_Win keeps them beside its program), and `--ini`
and `--log` choose others.

`ARDOP_GUI_SNAPSHOT=<file.png>[:<seconds>]` saves the window after that
many seconds (default 5) and quits; with `ARDOP_GUI_SNAPSHOT_SETUP=1` the
setup form is saved too, as `<file>-setup.png` (`=radio`: the Optional
Radio Setup form, as `<file>-radio.png`), and
`ARDOP_GUI_A11Y_DUMP=<file.txt>` writes what screen readers are given
(roles, names, values). With
`QT_QPA_PLATFORM=offscreen` this checks the window without a display.

### Packages

`cpack` (or the `package` target) makes the download packages, unsigned
(ad hoc on macOS) unless a Developer ID is configured (below). CI's GUI jobs
build the first four as artifacts:

| Platform | Package | Contents |
|---|---|---|
| macOS | `ardop-cpp-<version>-macOS-universal.dmg` (e.g. `ardop-cpp-1.0.0-beta.5-macOS-universal.dmg`) | `ARDOP TNC.app` (Qt frameworks inside, by `macdeployqt`), `bin/ardop-tnc`, notices |
| Windows | `ardop-cpp-<version>-Windows-x64.zip` | `bin/ardop-gui.exe` and `bin/ardop-tnc.exe` with the Qt (`windeployqt`) and MSVC runtime DLLs beside them; `bin/ARDOP_Win.exe` and `bin/use-ardop-cpp.ps1`, to run ardop-cpp in place of ARDOP_Win in Winlink Express ([docs/INTEROP.md](docs/INTEROP.md)); notices |
| Linux | `ardop-cpp-<version>-Linux-x86_64.tar.gz` | `bin/ardop-tnc`, a systemd user unit (`share/ardop-cpp/systemd`), notices |
| Linux | `ardop-cpp-<version>-Linux-x86_64.AppImage` | `ardop-gui` with its Qt libraries and the X11 (xcb) platform plugin, by Qt's own deployment and `linuxdeploy` (`scripts/packaging/make-appimage.sh`, not CPack); runs on Wayland desktops through XWayland; notices |
| Linux | `ardop-cpp-<version>-Linux-aarch64.tar.gz` | as the x86_64 tarball, for the Raspberry Pi and other 64-bit Arm Linux (headless). Not built by CI: `scripts/ci/linux-docker.sh package` on an arm64 host ([scripts/ci/README.md](scripts/ci/README.md)) |

```bash
cmake --preset release -B build/package -DARDOP_BUILD_GUI=ON -DARDOP_BUILD_TESTS=OFF -DCMAKE_PREFIX_PATH=<Qt>
cmake --build build/package
cpack --config build/package/CPackConfig.cmake -B build/package/packages
```

A build of a release or beta tag (`v1.0.0-beta.5`) must match the version
in CMakeLists.txt, `project(VERSION)` plus `ARDOP_VERSION_PRERELEASE`
(configure stops otherwise); other builds are named
`<version>-<git describe>`. Each package has a `.sha256` beside it, and a
CycloneDX SBOM (`.cdx.json`: every file in the package with its SHA-256,
the Qt modules, and the third-party code compiled in), which is also
inside the package (`cmake/ArdopSbom.cmake`).
Pushing a release or beta tag makes CI, once every job has passed, put
the four packages CI builds and their `.sha256` and `.cdx.json` files in a draft
GitHub release (a pre-release for a beta), with their checksums in its notes;
the Arm Linux package is included when it is in the folder
(`scripts/release/draft-release.sh`); someone with write access then
publishes it by hand.
Homebrew's Qt makes a working but larger bundle (its plugins pull in more
of Qt); the CI packages use Qt's own binaries.

On macOS, CI's packages are signed ad hoc, so a download gets Gatekeeper's
warning. A release's DMG is made on a Mac that has ARSFI's Developer ID
certificate and a notarytool keychain profile:

```bash
cmake --preset macos-universal -B build/signed -DARDOP_BUILD_GUI=ON -DARDOP_BUILD_TESTS=OFF -DCMAKE_PREFIX_PATH=<Qt> \
  "-DARDOP_MACOS_SIGN_IDENTITY=Developer ID Application: Amateur Radio Safety Foundation, Inc. (646DQ8SSBX)"
cmake --build build/signed
cpack --config build/signed/CPackConfig.cmake -B build/signed/packages
scripts/release/notarize-macos.sh build/signed/packages/ardop-cpp-<version>-macOS-universal.dmg \
  "Developer ID Application: Amateur Radio Safety Foundation, Inc. (646DQ8SSBX)" "<notarytool profile>"
```

Installing signs `ARDOP TNC.app` (each Qt framework and plugin, then the
app) and `bin/ardop-tnc` with that identity, the hardened runtime and the
sound card input entitlement (`scripts/packaging/codesign-macos.sh`,
`packaging/macos/ardop-tnc.entitlements`), before the SBOM is made.
`notarize-macos.sh` signs the DMG, has Apple notarize it, staples the
ticket and writes its `.sha256` again. The notary profile is made once
with `xcrun notarytool store-credentials "<profile>" --team-id 646DQ8SSBX`.

## Layout

| Path | Contents |
|---|---|
| `src/core` | DSP and framing: modulators, demodulators, Reed-Solomon, CRC, the busy detector. Pure and deterministic. `vb.hpp` holds VB.NET numeric semantics. |
| `src/protocol` | The modem: ARQ, FEC, the monitor feed and session statistics. Single-threaded, with an injected clock. |
| `src/host` | Host command interpreter and TCP interface |
| `src/audio` | `AudioPort` interface, the 12 kHz resampler, and sound cards on miniaudio |
| `src/rig` | Serial ports, and PTT on their RTS/DTR lines |
| `src/display` | The GUI's graphics and status (waterfall, spectrum, constellation, label rules) as plain images, traces and text, without Qt |
| `apps/ardop-tnc` | Headless TNC, and the engine, settings and INI code the GUI shares |
| `apps/ardop-gui` | Qt 6 GUI: ARDOP_Win's window over the same engine as ardop-tnc |
| `apps/ardop-win-launcher` | `ARDOP_Win.exe` for a Winlink Express install: starts ardop-cpp with that install's INI and logs (Windows) |
| `tests` | doctest unit and vector tests; `tests/vectors` is the shared corpus ([format](docs/VECTORS.md)) |
| `fuzz` | libFuzzer targets and their seed corpus; every test build replays the seeds |
| `tools/ardopwin-harness` | ARDOP_Win 1.0.2.9 run headless: makes and decodes the vectors |
| `tools/channel` | Test-only HF channel simulator, `ardop-channel` and the weak-signal sweep `ardop-thresholds` |
| `tools/decode` | `ardop-decode`: decodes WAV recordings, such as those `--write-wav` makes |
| `tools/interop` | Scripts that drive two TNCs through their host ports ([docs/INTEROP.md](docs/INTEROP.md)) |
| `tools/vectors`, `tools/upstream_triage.py` | Vector checks against SwiftARDOP; triage of upstream commits |
| `cmake` | Compiler options, version, dependencies, packaging, SBOM and Qt notices |
| `packaging` | Icons, the macOS `Info.plist` and entitlements, the Linux desktop file and systemd unit |
| `scripts` | Local CI (`scripts/ci`), packaging (signing, AppImage, SBOM), release (draft release, notarization) and the Winlink Express switch for Windows |
| `docs` | [PORTING.md](docs/PORTING.md) (porting log and every deviation), [VECTORS.md](docs/VECTORS.md) (vector format), [INTEROP.md](docs/INTEROP.md) (interop results), [BETA.md](docs/BETA.md) (notes for testers) |

## Licence

[PolyForm Noncommercial 1.0.0](LICENSE.md): free for noncommercial use, including amateur radio. Commercial use needs
ARSFI's permission.
[LICENSE-EXCEPTION.md](LICENSE-EXCEPTION.md) adds the permission the LGPL
requires for Qt and other LGPL libraries. Versions published earlier under the
MIT licence remain available under it.

Third-party code and libraries keep their own
licences: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). The GUI uses Qt
under the LGPLv3.
