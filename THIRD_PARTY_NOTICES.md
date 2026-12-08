# Third-party notices

The ARDOP code in this repository is under the MIT licence (`LICENSE.md`).
That licence covers the code written by its copyright holders, not the
third-party components below, which keep their own licences.

Keep this file in step with what the build actually uses. Only permissive
licences go into the core. Qt (LGPLv3) is linked dynamically and only by
the GUI app.

| Component | Used by | Licence | Status |
|---|---|---|---|
| ARDOP / ARDOP_Win protocol and algorithms | everything | MIT (this repository); Copyright 2014-2026 ARSFI and the ARDOP contributors, including Rick Muething, KN6KB | Ported from ARSFI/ARDOP `bc11cb3` |
| Reed-Solomon coder (Simon Rockliff, 1989/1991) | core (`src/core/reed_solomon.cpp`) | Rockliff permission notice (below) | In use |
| FFT (Murphy McCauley, VB FFT Release 2-B, 1999, based on Don Cross's `fourier.pas`; adapted in ARDOP_Win by Rick Muething, KN6KB) | core (`src/core/busy_detector.cpp`, the busy detector's `FourierTransform`) | Credited as ARDOP_Win credits it (below) | In use |
| miniaudio 0.11.26 (David Reid) | audio | Public domain (Unlicense) or MIT-0, at our choice: MIT-0 | In use (`cmake/ArdopMiniaudio.cmake`, pinned by SHA-256) |
| Qt 6 (Core, Gui, Widgets, and what `macdeployqt`/`windeployqt` deploy with them) | ardop-gui | LGPLv3, linked dynamically; the third-party code inside Qt keeps its own licences (below) | Shipped in the macOS and Windows packages |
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

## FFT (Murphy McCauley, after Don Cross)

ARDOP_Win's busy detector uses `FFT.vb`, "VB FFT Release 2-B" by Murphy
McCauley (10/01/99), "very, very heavily based on Don Cross's fourier.pas",
adapted by Rick Muething, KN6KB. The port's `fourierTransform`
(`src/core/busy_detector.cpp`) reproduces that routine so that the busy
detector decides exactly as ARDOP_Win's does. ARDOP_Win's Acknowledgments
credit it as above, and so does the port.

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
  packages use Qt 6.10.2) is at
  <https://download.qt.io/official_releases/qt/> and
  <https://code.qt.io/>.
- The ARDOP code itself is under the MIT licence (`LICENSE.md`); the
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

