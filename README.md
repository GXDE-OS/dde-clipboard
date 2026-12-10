# gxde-clipboard

`gxde-clipboard` (formerly `dde-clipboard`) is the clipboard manager component for GXDE OS, built with Qt 6, Qt Quick, [GXTK7](https://github.com/GXDE-OS/GXTK7) (`QtQuick.Controls.Gxde`), and [gxde-bernese](https://github.com/GXDE-OS/gxde-bernese).

## Features

- Native `org.gxde.Clipboard1` (`/org/gxde/Clipboard1`) D-Bus interface with full backwards compatibility for `org.deepin.dde.Clipboard1` (`/org/deepin/dde/Clipboard1`) (`Toggle`, `Show`, `Hide`, `IsShown`, `clipboardVisible`, and `clipboardVisibleChanged`) and `/usr/bin/dde-clipboard` symlink
- Seamless integration with `gxde-clipboard-daemon` (`org.deepin.dde.ClipboardLoader1`) plus direct `QClipboard` fallback
- Clipboard history for plain text, HTML/rich text, images (with thumbnails and original restoration), and single/multiple files
- Deduplication, pin/unpin ordering, in-list drag-to-reorder, drag-out paste to external apps/inputs (`QDrag` with full `QMimeData`), double-click to replace current clipboard, search and type filtering, long-text expand/collapse, single-item delete, clear unpinned/all, and full keyboard navigation
- Native GXDE side-drawer placement and background blur via `gxde-bernese`

## Drawer theme

The drawer uses a dark theme by default, like Control Center. Use `gxde-clipboard --theme light` for light mode or `--theme auto` to follow system theme changes.

An explicit `--theme` takes precedence over `GXDE_CLIPBOARD_THEME`, then the legacy `DDE_CLIPBOARD_THEME`. All three accept `dark`, `light`, or `auto`.

## Dependencies

### Build dependencies

- CMake >= 3.20
- Qt 6 (`Core`, `Gui`, `Qml`, `Quick`, `QuickControls2`, `DBus`, `Test`) and `lrelease` (`qt6-l10n-tools`)
- `libgxde-bernese-qt6-dev` (`GxdeBerneseQt6` >= 0.1.1)
- `libwayland-dev`

### Runtime dependencies

- `qml6-module-qtquick-controls-gxde` (GXTK7)
- `libgxde-bernese-qt6-0`

See `debian/control` and `arch/PKGBUILD` for the complete dependency lists.

## Build & Install

```bash
cmake -B build -G Ninja -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
ctest --test-dir build --output-on-failure
sudo cmake --install build
```

## License

`gxde-clipboard` is licensed under [GPL-3.0-or-later](LICENSE).
