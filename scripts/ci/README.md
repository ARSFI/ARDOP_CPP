# Local CI

GitHub Actions is not available to this repository at present, so the jobs
in `.github/workflows/ci.yml` are run by hand before a merge or a release.
These scripts run the build jobs. The workflow is unchanged and still
describes the full set.

| CI job | Run it with | Where |
|---|---|---|
| Linux (GCC 14), (Clang 19), (ASan + UBSan), (TSan) | `scripts/ci/linux-docker.sh` | any machine with Docker |
| macOS (universal) | `scripts/ci/macos.sh` | a Mac with Xcode 16 or later |
| Windows (MSVC x64) | `scripts\ci\windows.cmd` | a Windows PC with Visual Studio 2022 17.10 or later |

Each script configures, builds and runs `ctest` for the same CMake presets
as the workflow, prints one line per preset, and exits non-zero if any
failed. The logs are under `build/`.

## Linux

```bash
scripts/ci/linux-docker.sh                 # the four jobs
scripts/ci/linux-docker.sh asan tsan       # some of them
scripts/ci/linux-docker.sh --platform linux/amd64 gcc14
```

- The containers build **the commit that is checked out, not uncommitted
  changes**. Commit first.
- The image is Ubuntu 24.04, as CI's runner (`Dockerfile`). It is built on
  first use.
- On an Apple silicon Mac the containers are arm64. `--platform linux/amd64`
  runs under emulation and is much slower.
- The first configure in each container downloads miniaudio and doctest.
  `ARDOP_CI_DEPS=<a build's _deps folder>` uses local copies instead (the
  pinned SHA-256 is then not checked).

## macOS

```bash
scripts/ci/macos.sh                        # macos-universal, asan, tsan
scripts/ci/macos.sh macos-universal
```

## Windows

```bat
scripts\ci\windows.cmd
```

Run it in a checkout on the Windows PC. It finds Visual Studio with
`vswhere` and runs the `ci` preset.

## Packages

The five packages of a release, each with its `.sha256` and SBOM. For a
release, check out the tag first: a package is named after `git describe`.

| Package | Run | Where |
|---|---|---|
| `…-macOS-universal.dmg` | `ARDOP_QT=<Qt> scripts/ci/package-macos.sh <folder>` | a Mac |
| `…-Windows-x64.zip` | `set ARDOP_QT=<Qt>` then `scripts\ci\package-windows.cmd <folder>` | the Windows PC |
| `…-Linux-x86_64.tar.gz` and `.AppImage` | `scripts/ci/linux-docker.sh package-gui` | Docker; output in `build/ci-docker/package-gui/dist` |
| `…-Linux-aarch64.tar.gz` | `scripts/ci/linux-docker.sh package` | Docker on an arm64 host; output in `build/ci-docker/dist` |

Each script builds the package and then makes the checks of the workflow's
GUI job: the window drawn offscreen, the package unpacked and its programs
started, the notices present, and the SBOM compared with the files
(`check-sbom.py`). It copies the package to the output folder only after
the checks.

- **Qt** is Qt's own 6.10.2 binaries, as in CI (`aqtinstall`: `aqt
  install-qt mac desktop 6.10.2 clang_64`, or `windows desktop 6.10.2
  win64_msvc2022_64`). The Linux image downloads it when first built.
  Homebrew's Qt will not do for macOS: it is for one architecture.
- **macOS signing:** without more the app is signed ad hoc, as CI's. For a
  release set `ARDOP_SIGN_IDENTITY` (the Developer ID) and
  `ARDOP_NOTARY_PROFILE`; the script then notarizes and staples the DMG.
- **The x86_64 Linux packages on an Arm host** are built under emulation,
  which is slow. An AppImage cannot start there as it is, so the script
  works on copies without the AppImage marker bytes and restores them in
  the released file (`package-linux-gui.sh` explains).
- **The Linux job also starts the AppImage with `LANG=de_DE.UTF-8`** and
  checks that the host still gets `DISPLAY 7102.500`.

Put all fifteen files in one folder for
`scripts/release/draft-release.sh`.  It also needs
`ardop-cpp-<version>-sources.tar` and its `.sha256`, the source of the LGPL
libraries, which CI's "GUI Linux" job makes with
`scripts/ci/release-sources.sh`.

## Not covered yet

These are still done by hand for a release:

- signing the Windows package (it is not signed);
- an ARQ session between two packaged TNCs over a loopback sound device
  (`tools/interop/interop.py`);
- the nightly fuzzing and threshold sweep (`fuzz.yml`, `thresholds.yml`).
