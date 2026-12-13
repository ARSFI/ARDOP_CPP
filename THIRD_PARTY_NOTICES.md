# Third-party notices

The ARDOP code in this repository is under the PolyForm Noncommercial License
1.0.0 (`LICENSE.md`), with the additional permission in `LICENSE-EXCEPTION.md`.
That licence covers the code written by its copyright holders, not the
third-party components below, which keep their own licences.

Keep this file in step with what the build actually uses. Only permissive
licences go into the core. Qt (LGPLv3) is linked dynamically and only by
the GUI app.

| Component | Used by | Licence | Status |
|---|---|---|---|
| ARDOP / ARDOP_Win protocol and algorithms | everything | PolyForm Noncommercial 1.0.0 (this repository); Copyright 2014-2026 ARSFI and the ARDOP contributors, including Rick Muething, KN6KB | Ported from ARSFI/ARDOP `bc11cb3` |
| Reed-Solomon coder (Simon Rockliff, 1989/1991) | core (`src/core/reed_solomon.cpp`) | Rockliff permission notice (below) | In use |
| Real FFT (Takuya Ooura, General Purpose FFT Package `fft4g.c`, 1996-2001; ported to VB.NET in ARDOP_Win's `FFTOoura.vb`) | core (`src/core/fft_ooura.cpp`: the busy detector, the waterfall) | Ooura's notice (below) | In use |
| miniaudio 0.11.26 (David Reid) | audio | Public domain (Unlicense) or MIT-0, at our choice: MIT-0 | In use (`cmake/ArdopMiniaudio.cmake`, pinned by SHA-256) |
| Qt 6 (Core, Gui, Widgets, and what `macdeployqt`/`windeployqt` deploy with them) | ardop-gui | LGPLv3, linked dynamically; the third-party code inside Qt keeps its own licences (below) | Shipped in the macOS and Windows packages |
| ICU 73 (Unicode, Inc.), as Qt distributes it | the Linux AppImage | Unicode licence (`licenses/ICU.txt`) | Shipped in the AppImage |
| Libraries from Ubuntu 24.04 (below) | the Linux AppImage | Each its own; several LGPL-2.1 | Shipped in the AppImage |
| Microsoft Visual C++ runtime | the Windows package (DLLs beside the programs) | Redistributable under the Visual Studio licence's distributable-code terms | Shipped in the Windows package |
| doctest 2.4.12 | tests only, not shipped | MIT | In use |
| ardopcf test captures | tests only, not shipped | MIT (ardopcf: Rick Muething, John Wiseman, Peter LaRue) | In use |

## Reed-Solomon (Simon Rockliff)

ARDOP_Win's `ReedSoloman8.vb` retains this notice, and so must the port:

> This program may be freely modified and/or given to whoever wants it.
> A condition of such distribution is that the author's contribution be
> acknowledged by his name being left in the comments heading the program,
> however no responsibility is accepted for any financial or other loss which
> may result from some unforseen errors or malfunctioning of the program
> during use.
> Simon Rockliff, 26th June 1991

## Real FFT (Takuya Ooura)

ARDOP_Win 1.9's `FFTOoura.vb` is a VB.NET port of `rdft()` and its helpers
from Takuya Ooura's General Purpose FFT Package (`fft4g.c`); the port's
`src/core/fft_ooura.cpp` translates that port. The original notice, which
upstream retains, is retained here:

> Copyright(C) 1996-2001 Takuya OOURA
> You may use, copy, modify this code for any purpose and without fee.

## Qt (LGPLv3)

The ARDOP TNC GUI (`ARDOP TNC.app`, `ardop-gui.exe`, the Linux AppImage)
uses the Qt toolkit, Copyright (C) The Qt Company Ltd. and other
contributors, under the GNU Lesser General Public License version 3. The LGPLv3 and the GPLv3 it builds
on are in `licenses/LGPL-3.0.txt` and `licenses/GPL-3.0.txt` in each
package.

- Qt is linked dynamically and is unmodified. The Qt libraries in the
  package (the frameworks inside `ARDOP TNC.app/Contents/Frameworks`, the
  `Qt6*.dll` files and plugin folders beside `ardop-gui.exe`, and
  `usr/lib` and the plugins inside the AppImage, which
  `--appimage-extract` unpacks) can be replaced with a compatible build of
  the same Qt version.
- The source of the Qt version shipped (File > About names it; the CI
  packages use Qt 6.10.2) is in the `ardop-cpp-<version>-sources.tar` file
  of the same release, and at
  <https://download.qt.io/official_releases/qt/> and
  <https://code.qt.io/>.
- The ARDOP code itself is under `LICENSE.md` and `LICENSE-EXCEPTION.md`; the
  LGPL applies to Qt only.
- The third-party components inside the Qt libraries and plugins
  (FreeType, HarfBuzz, libpng, PCRE2, zlib and others, each under its own
  licence) are listed with their licences and copyrights in
  `licenses/Qt-third-party.md` in each GUI package. It is generated from
  the SBOM documents of the Qt that was deployed, which are in
  `licenses/qt-sbom/` (`cmake/ArdopQtNotices.cmake`).
- The GUI uses only Qt modules that Qt offers under the LGPL. Packaging
  fails if a module that open-source Qt offers only under the GPL is
  deployed (`cmake/ArdopCheckQtModules.cmake`).

## Libraries in the Linux AppImage

Besides Qt and ICU, `usr/lib` in the AppImage holds unmodified libraries
from Ubuntu 24.04 that not every desktop has, among them GLib, libsystemd,
libgcrypt and util-linux's libmount and libblkid (LGPL-2.1 or later), and
D-Bus, Kerberos, the XCB libraries, libxkbcommon, libpng, PCRE2, Brotli,
zstd and XZ.

- Each library's copyright and licence are in
  `usr/share/doc/<package>/copyright` in the AppImage, which
  `--appimage-extract` unpacks. The LGPL-2.1 text is in
  `licenses/LGPL-2.1.txt` beside this file's licence texts.
- Their source, as Ubuntu source packages of the exact versions shipped, is
  in the `ardop-cpp-<version>-sources.tar` file of the same release.
- They are linked dynamically: any of them can be replaced in the unpacked
  AppImage with a compatible build.
