# The app icon

Redrawn from ARDOP_Win's `ARDOP.ico` (ARDOP_Win 1.0.2.9, ARSFI), a single
32×32 image: "ARDOP" in yellow, a constellation on a red crosshair, "Win"
in cyan and a waterfall strip. The redraw keeps its 32-pixel grid, its
letterforms and its colours; the cyan word is "CPP".

| File | Used for |
|---|---|
| `ardop-tnc.icns` | macOS: `ARDOP TNC.app` (`CFBundleIconFile`) |
| `ardop-tnc.ico` | Windows: `ardop-gui.exe` and the `ARDOP_Win.exe` launcher |
| `ardop-tnc.png` | Linux: the AppImage, and the window icon |
| `ardop-tnc-1024.png` | the full-size picture, for documents |

They are made by `scripts/packaging/make-icons.py` (Python 3 and Pillow;
on macOS it uses `iconutil` for the `.icns`). The build only uses the
files here. `make-icons.py --variant 2` draws ARDOP 2's icon, with "2" in
place of "CPP", as `ardop2-tnc.*`.
