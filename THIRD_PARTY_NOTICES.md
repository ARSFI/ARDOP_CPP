# Third-party notices

Keep this file in step with what the build actually uses. Only permissive
licences go into the core. Qt (LGPLv3) is linked dynamically and only by
the GUI app.

| Component | Used by | Licence | Status |
|---|---|---|---|
| ARDOP / ARDOP_Win protocol and algorithms | everything | MIT (this repository); Copyright 2014-2026 ARSFI and the ARDOP contributors, including Rick Muething, KN6KB | Ported from ARSFI/ARDOP `bc11cb3` |
| Reed-Solomon coder (Simon Rockliff, 1989/1991) | core | Rockliff permission notice (below) | Arrives in M2 |
| doctest 2.4.12 | tests only, not shipped | MIT | In use |
| ardopcf test captures | tests only, not shipped | MIT (ardopcf: Rick Muething, John Wiseman, Peter LaRue) | In use |
| pocketfft | core | BSD-3-Clause | Planned (M2) |
| miniaudio 0.11.26 (David Reid) | audio | Public domain (Unlicense) or MIT-0, at our choice: MIT-0 | In use (M4 slice 4; `cmake/ArdopMiniaudio.cmake`, pinned by SHA-256) |
| Qt 6 (Core, Gui, Widgets) | ardop-gui | LGPLv3, linked dynamically | Planned (M5) |

## Reed-Solomon (Simon Rockliff)

ARDOP_Win's `ReedSoloman8.vb` retains this notice, and so must the port:

> This program may be freely modified and/or given to whoever wants it.
> A condition of such distribution is that the author's contribution be
> acknowledged by his name being left in the comments heading the program,
> however no responsibility is accepted for any financial or other loss which
> may result from some unforseen errors or malfunctioning of the program
> during use.
> Simon Rockliff, 26th June 1991
