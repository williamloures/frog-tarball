# Frog Tarball

Native Qt 6 + `libarchive` desktop manager for GitHub tarball applications and Steam Proton builds on Linux.

## Managed Software
- **Desktop Applications** (installed to your configurable apps folder, default `~/apps`, with `.desktop` entry and official SVG/PNG icon):
  - **Frog Tarball** (`williamloures/frog-tarball`) — self-installing and self-updating
  - **Ferdium** (`ferdium/ferdium-app`) — stable & nightly pre-releases
  - **Heroic Games Launcher** (`Heroic-Games-Launcher/HeroicGamesLauncher`) — stable & beta pre-releases
  - **Teams for Linux** (`IsmaelMartinez/teams-for-linux`) — unofficial Microsoft Teams desktop client
- **Steam Compatibility Tools** (installed into rolling unversioned folders in `~/.local/share/Steam/compatibilitytools.d/` with stable `compatibilitytool.vdf` IDs so Steam games automatically move to newer versions on update):
  - **Proton-GE** (`GloriousEggroll/proton-ge-custom`, `x86_64` — `GE-Proton-Latest` / **`GE-Proton (Latest)`**)
  - **Proton-CachyOS** (`CachyOS/proton-cachyos`, `x86_64_v3` Steam Linux Runtime — stable `-slr` & `-nightly` pre-releases — `Proton-CachyOS-Latest-x86_64_v3` / **`Proton-CachyOS Latest (x86_64-v3)`**)

## Features
- **No GitHub REST API required:** Checks releases via Atom feeds (`releases.atom`), `/releases/latest` redirect, and `/releases/expanded_assets/<tag>` with automatic **SHA-256** verification.
- **Master-detail native Qt UI:** Compact categorized package list on the left and focused contextual actions + installation/integration inspector on the right, plus a collapsible **Activity Log**.
- **Desktop integration health & repair:** Detects missing or outdated `.desktop` entries and icons, and lets you recreate desktop integration for any installed desktop app (or all of them at once).
- **Advisory shared-library dependency checks (`ldd`):** Asynchronously inspects installed desktop ELF binaries on startup/refresh, after installs/updates, and on demand (`Manage → Check Dependencies`) to warn about missing `.so` libraries or `glibc`/`libstdc++` version mismatches without trying to auto-modify system packages; also verifies staged Frog Tarball binaries before self-updates.
- **Pre-release channel detection:** Reads Electron `resources/app.asar` (`package.json`) and Steam Proton `version`/metadata files to detect whether the installed build is stable or pre-release, with contextual actions to install, update, switch channels, uninstall, or perform a full **Clean** wipe with exact path preview.
- **Safe atomic updates:** Checks `/proc` so running apps aren't overwritten, extracts via system `libarchive` (blocking path traversal and escaping symlinks), stages on the same filesystem, and swaps atomically with rollback on error.
- **First-run self-integration & self-updates:** Detects when launched from a download/extract directory or when `.desktop`/icon integration is missing, installs itself into your apps folder, and updates itself in-place.
- **Configurable folders & test sandbox:** Change install paths in **Settings**, or pass `--root <dir>` (or `FROG_TARBALL_ROOT`) to isolate everything for testing.

## Quick Start (Prebuilt Release)

1. Make sure the [Runtime Dependencies](#runtime-dependencies) below are installed on your system.
2. Download `frog-tarball-<version>-linux-x86_64.tar.gz` from [Releases](https://github.com/williamloures/frog-tarball/releases).
3. Extract it and run `./frog-tarball`.
4. Click **Install & Integrate Now** on the top banner to place Frog Tarball in `~/apps/FrogTarball` and register its desktop launcher and icon.

## Runtime Dependencies

Frog Tarball links directly against your system libraries (no bundled Qt or `libarchive` copies).

### System & Binary Compatibility
- **OS / Architecture:** 64-bit Linux (`x86_64`) with `/proc` mounted (used to detect running apps before atomic updates).
- **Prebuilt releases:** Built on **Ubuntu 24.04 LTS**, requiring **`glibc` ≥ 2.39**, **`libstdc++` (GCC 13+)**, and **Qt ≥ 6.4**. On distributions with older base libraries, [build from source](#build-from-source) instead.

### Required Libraries & Plugins
- **Qt 6 (≥ 6.4):**
  - Core modules: `Qt6Core`, `Qt6Gui`, `Qt6Widgets`, `Qt6Network`, `Qt6Xml`, `Qt6Concurrent`, `Qt6Svg` (`libQt6*.so.6`)
  - **SVG icon/image plugin** (typically provided by `Qt6Svg`) for rendering Frog Tarball's icon and downloaded SVG app icons
  - **TLS/SSL backend** (typically OpenSSL 3 via Qt's OpenSSL TLS plugin) + system CA certificates for HTTPS access to GitHub
  - **Display platform plugin:** Wayland (`qt6-wayland`) for native Wayland sessions, or XCB for X11 / XWayland
- **`libarchive` (`libarchive.so.13`)** built with **`gzip` (`zlib`)** and **`xz` (`liblzma`)** support for extracting `.tar.gz` and `.tar.xz` archives
- **OpenGL / GLX (`libOpenGL.so.0`, `libGLX.so.0`)** (normally pulled in automatically by Qt 6 / Mesa / GPU drivers)

### Optional Desktop Integration Utilities
Used automatically if present in `PATH` (Frog Tarball works fine without them):
- `xdg-open` — opens install folders and GitHub release pages from the UI
- `update-desktop-database`, `gtk-update-icon-cache`, `kbuildsycoca6` — refreshes application launcher and icon caches after installing or removing `.desktop` entries and icons

### Installing Runtime Dependencies by Distribution

- **Ubuntu 24.04+ / Debian 13+ (Trixie):**
  ```bash
  sudo apt install libqt6widgets6t64 libqt6network6t64 libqt6xml6t64 libqt6concurrent6t64 libqt6svg6 qt6-wayland libarchive13t64
  ```
  *(Omit `qt6-wayland` on X11-only systems.)*

- **Fedora:**
  ```bash
  sudo dnf install qt6-qtbase qt6-qtbase-gui qt6-qtsvg qt6-qtwayland libarchive
  ```

- **Arch Linux / CachyOS:**
  ```bash
  sudo pacman -S qt6-base qt6-svg qt6-wayland libarchive
  ```

- **Gentoo:**
  ```bash
  emerge dev-qt/qtbase dev-qt/qtsvg dev-qt/qtwayland app-arch/libarchive
  ```
  *(Ensure `dev-qt/qtbase` has `gui widgets network ssl xml concurrent opengl` plus `wayland` and/or `X`, and `app-arch/libarchive` has `lzma`.)*

- **openSUSE Tumbleweed:**
  ```bash
  sudo zypper install libQt6Widgets6 libQt6Network6 libQt6Xml6 libQt6Concurrent6 libQt6Svg6 qt6-wayland libarchive13
  ```

## Build from Source

Requires a C++20 compiler, CMake ≥ 3.21, Ninja, `pkg-config`, and development headers for Qt 6 (`Core`, `Gui`, `Widgets`, `Network`, `Xml`, `Concurrent`, `Svg`, plus optional `Test`) and `libarchive`.

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

### Safe Testing Sandbox
```bash
./build/frog-tarball --root /tmp/frog-tarball-sandbox
```

## License

Licensed under the [GNU General Public License v3.0](LICENSE).
