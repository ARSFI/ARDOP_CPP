# Release plan: 1.0.0-beta.3

Written 2026-12-09 against `main` at `9bedb6d`. This is a plan only: nothing
here has been built, tagged, pushed or released.

## Summary

- **Beta.3 is a fixes release.** It carries three user-visible fixes and
  two robustness changes. Nothing on air changes.
- **Scope (decided by the user 2026-12-09):** `main` at `9bedb6d`, plus the
  packaging scripts (#27, section 2) and "Keep running when the host
  disconnects" (#25), both merged 2026-12-09 at `c5814cb`. No refactoring
  before the tag.
- **Everything is tested locally.** GitHub Actions is still blocked, so the
  tag's CI run will not build or draft anything.
- **Five packages, as beta.2:** macOS universal DMG (notarized), Windows x64
  ZIP, Linux x86_64 tarball and AppImage, Linux aarch64 tarball.
- **Four decisions are the user's** (section 5): the scope, the tag, the
  publish, and any announcement.

## 1. What is in main since beta.2

Eight pull requests, #19 to #25 and #27, merged 2026-12-09.

| PR | What | Changes a program? |
|---|---|---|
| #19 | The code base review (`docs/review-2026-12-09-codebase.md`) | no |
| #20 | README brought up to beta.2, `CHANGELOG.md` added, private plan references removed from comments | no (comments, two test names, one CMake error message) |
| #21 | `scripts/ci`: local CI scripts and the Arm Linux package; `draft-release.sh` uploads that package when present | no |
| #22 | GUI: numbers no longer follow the user's locale | yes: `ardop-gui` on macOS and Linux |
| #23 | Windows: UTF-8 as the programs' code page | yes: `ardop-tnc.exe`, `ardop-gui.exe` |
| #24 | Close down on SIGHUP, console events and worker exceptions; `call()` no longer waits out its timeout | yes: `ardop-tnc`, `ardop-gui` |
| #25 | GUI: keep running when the host disconnects, if the user started it (Setup option, on by default) | yes: `ardop-gui` |
| #27 | `scripts/ci`: the release packages as local scripts, with the GUI job's checks | no |

**On-air and protocol output:** unchanged by intent. The only edits under
`src/` are comments (8 files, checked line by line with `git diff`). The
program changes are all in `apps/`. The release checklist still proves this
with the threshold sweep (section 3, step 2).

**Host-visible changes:** two.

- Where the old output was wrong: in a comma-decimal locale the GUI
  answered `DISPLAY 7102,000`; it now answers `DISPLAY 7102.500`, as in
  every other locale.
- A deliberate departure (#25, `docs/PORTING.md`): `ardop-gui` started by
  the user stays up when its host disconnects. A host that launches it with
  `TCPIP <port> <address>` (Winlink Express) still closes it, as ARDOP_Win.

### What the CHANGELOG should say

The "Unreleased" section in `CHANGELOG.md` already has the right entries.
The release commit renames it to `## 1.0.0-beta.3 (<date>)`. One wording fix
first: the Windows paths entry has a line that was not re-wrapped.

### What the release notes and `docs/BETA.md` should say

A "New in beta 3" list for testers, in this order (most likely to matter
first):

1. **ARDOP TNC stays open when its host disconnects, if you started it
   yourself** (MacWinlink, Pat). Closing a session no longer closes the
   TNC. Setup > Host Interface > "Keep running when the host disconnects"
   turns it off. Winlink Express, which starts the TNC itself, still
   closes it.
2. **Comma-decimal locales (German, French, and many others), GUI on macOS
   and Linux.** Frequencies and other numbers sent to the host, and the ARQ
   session log, used a comma. Fixed. Anyone who saw a host misread the dial
   frequency should retest.
3. **Windows user names and folders with accented or non-Latin characters.**
   Settings and logs could go to a wrongly named folder or fail to save.
   Fixed on Windows 10 version 1903 and later. Upgrade note: settings a
   beta saved in the wrongly named folder are not moved, so an affected
   user sets up once more.
4. **PTT is released when the terminal or console goes away.** Closing the
   terminal (SIGHUP) or the Windows console window, logging off or shutting
   down now closes `ardop-tnc` properly.
5. **An internal error closes the TNC down instead of ending the program
   at once.** PTT is released and the log says why.
6. **GUI:** a settings dialog opened as the TNC closes no longer hangs for
   2 seconds.

Also say plainly: no change to frames, timing or modes since beta.2.

## 2. What is still open from the review

Steps 1 to 6 of the review's order are done. What remains:

| Finding | What | Size | Risk to on-air or host output | Recommendation |
|---|---|---|---|---|
| I1 (rest) | Package builds and GUI checks have no script in the repo | M | none | **Done before beta.3** (#27; the Windows scripts first run for the beta.3 package) |
| P11 | Tests left out at configure time are not reported | S | none | after beta.3 |
| P7 | No SPDX licence lines | S | none | after beta.3 |
| P8 | CMake: no GUI or package presets, duplicate-library warning | S | none | after beta.3 |
| I7 (part) | Merge the UTC-time and sample-rate helpers | S | none | after beta.3 |
| P9 | DSP constants without an explanation | S | none (comments) | after beta.3 |
| P4 | Host send queue is quadratic when backed up | S | none | after beta.3 |
| P5 | Test hooks in the GUI's `main` | S | none | after beta.3 |
| P10 | `docs/PORTING.md` cells too long to review | S | none | any time |
| P12 | The GUI has no automated test that runs locally | M | none | after beta.3; overlaps I1 |
| P13 | Stale local branches (see section 5) | S | none | any time, needs approval |
| I6 | Move the engine library from `apps/ardop-tnc` to `src/tnc` | M | none, but touches every build file | after beta.3 |
| I5 step 1 | Named constants for about 170 frame-type literals | S to M | **RISKY** | after the gate exists |
| I7 (part) | Merge `upper` and `trim` (11 and 8 copies, differing rules) | S | **RISKY**: host-visible text | after the gate exists |
| P2 | `DevicePort::discardPlayback` flag race | S | **RISKY**: transmit audio timing | after the gate exists |
| P6 | Dormant `phaseRampFix` and `refine600BaudTiming` | S | **RISKY** only if one is turned on | decide after 1.0.0 |
| I5 step 2 | Split `CommandProcessor::process` and `processRcvdArqFrame` | M to L | **RISKY**: protocol and host behaviour | after 1.0.0 |

### Why only I1 goes in before beta.3

- **The package builds depend on scripts that are not in the repo.** Beta.1
  and beta.2 were packaged with scripts in a session scratch folder under
  `/private/tmp`. A reboot can delete it. PR #21 brought in the build jobs
  and the Arm tarball, but not the DMG, the Windows ZIP, the x86_64 tarball
  and AppImage, or the GUI checks.
- **Recommendation:** add those to `scripts/ci` first, as its README already
  lists under "Not covered yet", and build beta.3 with them. That makes
  beta.3 the first release whose procedure is in the repo. It changes no
  program.
- **Everything else waits.** None of it is visible to a tester. A beta
  should differ from the last one by its fixes, so that a new report points
  at a small diff. I6 in particular moves many files for no user benefit.

### The bit-exact gate for the RISKY items

No RISKY item should merge until this gate exists and passes. Today the
pieces exist but are not one command:

| Check | Exists today? |
|---|---|
| Vector tests (`docs/VECTORS.md`) pass unchanged on macOS, Linux and Windows | yes, in `ctest` |
| `ardop-thresholds --counts`, and `--offset -90 --ppm 150`: output byte-identical before and after | yes, run by hand for beta.2 |
| Transmit audio for a fixed set of frames byte-identical before and after (`--write-wav`) | **no**: to be written |
| Host replies for a fixed command script identical before and after | **no**: to be written |

Proposed: one script that builds two commits and compares all four. The
last two rows are new work (size M) and are the real protection for P2 and
the `upper`/`trim` merge. This is work for after beta.3.

## 3. Release checklist

All testing is local. Replace `<date>` and hashes as they become known.

### Step 0: before starting

- [ ] Scope approved (section 5, decision 1).
- [ ] Packaging scripts merged, if that scope is chosen.
- [ ] The Windows build PC is reachable, with free disk space. Its
      address and account are deliberately not written in this repository.
- [ ] Docker is running; the notarization keychain profile is on this Mac.

### Step 1: version pull request (`release/beta3`)

- [ ] `CMakeLists.txt:14`: `ARDOP_VERSION_PRERELEASE "beta.3"`.
- [ ] `CHANGELOG.md`: rename "Unreleased" to `1.0.0-beta.3 (<date>)`; add a
      new empty "Unreleased".
- [ ] `docs/BETA.md`: "New in beta 3" (section 1), keeping "New in beta 2"
      below it.
- [ ] `README.md`: the examples that name beta.2 (lines 19, 95 and 107).
- [ ] Local check: macOS build, `ctest`, and `ardop-tnc --version` says
      `1.0.0-beta.3`.

A tag that does not match the version stops the configure step, so the bump
must merge before the tag.

### Step 2: full local test of the commit to be tagged

| Platform | Command | Expect |
|---|---|---|
| macOS universal, ASan, TSan | `scripts/ci/macos.sh` | 207 of 207 each |
| Linux GCC 14, Clang 19, ASan+UBSan, TSan (arm64 containers) | `scripts/ci/linux-docker.sh` | 207 of 207 each, 0 warnings |
| Linux GCC 14, amd64 (emulated) | `scripts/ci/linux-docker.sh --platform linux/amd64 gcc14` | 207 of 207; **never run yet** |
| Windows MSVC x64 | `scripts\ci\windows.cmd` on the Windows build PC | 203 of 203, 0 compiler warnings |

Then the proof that nothing on air changed:

- [ ] `ardop-thresholds --counts`, and `--offset -90 --ppm 150`, built from
      `v1.0.0-beta.2` and from the release commit on the same machine: the
      outputs are byte-identical.
- [ ] One ARQ session between two copies of the built `ardop-tnc` over a
      loopback device (`tools/interop/interop.py`, 2000MAX): PASS.

### Step 3: tag

- [ ] Annotated tag `v1.0.0-beta.3` on the version PR's merge commit, pushed.
      **Needs the user's go-ahead.**

### Step 4: build the five packages from the tag

Each from a clean checkout of the tag (`git describe --exact-match` must say
`v1.0.0-beta.3`), with Qt 6.10.2 as before.

| Package | Where | Checks |
|---|---|---|
| `…-macOS-universal.dmg` | this Mac | signed with ARSFI's Developer ID at install; `scripts/release/notarize-macos.sh`: accepted, stapled, `spctl` accepts the DMG and the app; every Mach-O is universal; packaged GUI starts |
| `…-Windows-x64.zip` | Windows build PC, MSVC | packaged `ardop-gui.exe` starts (**first build with the UTF-8 manifest merged into a Qt program**); launcher round trip with `powershell -File` and with `&`; icons present |
| `…-Linux-x86_64.tar.gz` | amd64 container (emulated) | unpacks, `--version` runs, glibc 2.38 or lower |
| `…-Linux-x86_64.AppImage` | amd64 container | pinned linuxdeploy; starts under xvfb; AppImage marker bytes restored after the emulation workaround |
| `…-Linux-aarch64.tar.gz` | `scripts/ci/linux-docker.sh package` | as the x86_64 tarball |

For all five: the `.sha256` matches, the SBOM passes the strict CycloneDX 1.6
schema, and the SBOM inside equals the one beside the package.

Known traps from beta.2:

- The Windows build PC's network drops long transfers. Qt had to be
  downloaded on the Mac and sent in 40 MB pieces, each checked by SHA-256.
- Archives made on macOS for Windows need `COPYFILE_DISABLE=1 tar …`, or
  Windows unpacks thousands of `._*` files and `windeployqt` fails.
- The macOS package is universal (Apple silicon and Intel), not arm64 only.

### Step 5: checks that are new for beta.3

These are the open items from this round of fixes. Each one is small.

- [ ] **GUI under a comma-decimal locale on Linux:** start the AppImage
      under xvfb with `LANG=de_DE.UTF-8`, send `DISPLAY 7102.5` then
      `DISPLAY`, expect `DISPLAY 7102.500`. (Done on macOS only so far.)
- [ ] **Windows console window close:** start `ardop-tnc.exe --log x.log` in
      a console, close the window, and look for `Closed` at the end of the
      log. **Needs someone at the Windows PC**: it cannot be done over SSH.
- [ ] **Windows non-ASCII path in the real programs:** run
      `ardop-tnc.exe --data-dir` with a folder named `Jürgen-Ω`, and check
      the INI lands there.
- [ ] **The aarch64 tarball on a real Raspberry Pi:** `--version`, then one
      loopback session if a Pi is to hand. Beta.2's was never run on a Pi.

### Step 6: draft, verify, publish

- [ ] `scripts/release/draft-release.sh v1.0.0-beta.3 <folder>` with all 15
      files (5 packages, each with `.sha256` and `.cdx.json`). It now uploads
      the aarch64 package itself and marks the draft as a pre-release.
- [ ] Extend the draft's notes with "New in beta 3", the upgrade note, and
      how it was built and tested.
- [ ] GitHub's digests match the 15 local files.
- [ ] Publish as a pre-release. **Needs the user's go-ahead.**
- [ ] Download all 15 again: each package matches its `.sha256`; the DMG is
      stapled and Gatekeeper accepts it.

### Step 7: clean up

- [ ] Temp folders on the Windows build PC removed; no TNC left running.
- [ ] No containers left; scratch worktrees and the `release/beta3` branch
      removed (the remote branch only with approval).

## 4. Exit criterion for 1.0.0

Proposed. The numbers are a starting point for the user to adjust.

**Promote to 1.0.0 when all of these hold:**

1. **Time.** At least 14 days after beta.3 is published with no open report
   of a difference from ARDOP_Win 1.0.2.9 in frames, timing or host
   behaviour.
2. **Field use on each platform, over a real radio.** At least one tester
   report of completed sessions for each row:

   | Platform | Host | Peer |
   |---|---|---|
   | Windows | Winlink Express | a Winlink gateway running ARDOP_Win |
   | macOS | MacWinlink | any ARDOP 1 station |
   | Linux or Raspberry Pi | Pat | any ARDOP 1 station |

   `docs/INTEROP.md` today records loopback and channel-simulator runs. I
   found no over-the-air section in it.
3. **No RISKY change since the last beta.** If any of the RISKY items in
   section 2 merges, another beta (or a release candidate) follows it.
4. **The open checks below are closed**, or accepted in writing as known
   limits.

**Open risks today:**

| Risk | State | Closes when |
|---|---|---|
| Windows console window close, logoff, shutdown | code path never exercised; only Ctrl-Break was | step 5 manual check |
| `ardop-gui.exe` with the UTF-8 manifest | never built | step 4 Windows package |
| GUI locale fix on Linux | reasoned, not run | step 5 AppImage check |
| Windows older than 10 version 1903 | untested; expected to behave as beta.2 | a tester report, or stated as unsupported |
| aarch64 tarball on real hardware | never run on a Pi | step 5 |
| Windows and Linux packages are not code-signed | Windows warns on first run | a decision: sign for 1.0.0, or document |
| No CI | every check is by hand | Actions restored, or local CI accepted for 1.0.0 |
| Damaged messages with ARDOP 1's CRC under noise | known, shared with ARDOP_Win, guarded on receive (`docs/INTEROP.md`, `docs/PORTING.md`) | already documented; restate in the 1.0.0 notes |
| CAT rig control, the test form and help are not ported | documented in `docs/BETA.md` | a decision: 1.0.0 without them, as now |

## 5. What the user must do or approve

| # | Decision or action | When |
|---|---|---|
| 1 | ~~**Scope**~~ Decided 2026-12-09: `main` plus the packaging scripts (#27) and #25 | before step 1 |
| 2 | Merge the version pull request | step 1 |
| 3 | **Go-ahead to tag** `v1.0.0-beta.3` and push the tag | step 3 |
| 4 | Confirm the Developer ID identity and notarization profile are still the ones used for beta.2 | before step 4 |
| 5 | Allow use of the Windows build PC, including sending Qt to it | before step 4 |
| 6 | **Close a console window on the Windows PC** for the manual check, or name someone who will | step 5 |
| 7 | Run the aarch64 tarball on a Pi, if one is available | step 5 |
| 8 | **Go-ahead to publish** the draft as a pre-release | step 6 |
| 9 | Announce to testers (where, and in whose name): not drafted here | after publishing |
| 10 | Agree or change the 1.0.0 exit criterion in section 4 | any time before 1.0.0 |

Not part of the release, but waiting on a yes: deleting the local branches
that are now merged (`ci/local-scripts`, `docs/readme-beta2`,
`docs/review-2026-12-09`, `fix/gui-numeric-locale`, `fix/windows-utf8-paths`,
`fix/engine-barrier-signals`, `feature/logstats`, `fix/beta1-feedback`), and
the decision on `m6/sbom`, `m6/appimage`, `m6/combined` and
`m6/windows-arm64`.
