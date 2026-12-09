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

## The Arm Linux package

```bash
scripts/ci/linux-docker.sh package         # on an arm64 host
```

This builds `ardop-cpp-<version>-Linux-aarch64.tar.gz` with its `.sha256`
and SBOM into `build/ci-docker/dist`, and checks it as CI checks the x86_64
tarball. For a release, check out the tag first. Put the three files in the
folder given to `scripts/release/draft-release.sh`, which uploads them with
the others.

## Not covered yet

These parts of the workflow have no local script and are still done by hand
for a release:

- the GUI jobs: the Qt build, the offscreen snapshots and accessibility
  dumps, and starting each package;
- the Windows ZIP, the macOS DMG (see "Packages" in the top-level README for
  signing and notarization) and the Linux x86_64 tarball and AppImage;
- the strict CycloneDX schema check of the SBOMs;
- the nightly fuzzing and threshold sweep (`fuzz.yml`, `thresholds.yml`).
