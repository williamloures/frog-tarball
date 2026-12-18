# Frog Tarball

A small, native Linux GUI for anyone who would rather run clean upstream GitHub tarballs than Flatpaks, AppImages, or Snaps, and got tired of manually unpacking archives into `~/apps` and fixing `.desktop` files every week.

Frog Tarball checks GitHub releases, verifies `.tar.gz` and `.tar.xz` downloads, swaps updates safely in place, sets up your app menu icons, and keeps rolling Steam Proton builds fresh so you don't have to re-pick Proton on every game after an update. It links directly against your system Qt 6 and `libarchive` libraries and stays out of your way.

## What It Manages

The app list is small and hardcoded on purpose: each project's archive layout, icon, version check, and cleanup paths are tested against real upstream releases so updates stay predictable and cleanup never deletes the wrong folder.

**Desktop apps** *(installed to `~/apps` by default, configurable in Settings, with an app menu shortcut and official icon)*:
- **Frog Tarball** (`williamloures/frog-tarball`) — installs and updates itself (stable & pre-releases)
- **Ferdium** (`ferdium/ferdium-app`) — stable & nightly pre-releases
- **Heroic Games Launcher** (`Heroic-Games-Launcher/HeroicGamesLauncher`) — stable & beta pre-releases *(even a full Remove App & Data wipe leaves your downloaded games alone)*
- **Teams for Linux** (`IsmaelMartinez/teams-for-linux`) — unofficial Microsoft Teams desktop client (stable releases)

**Steam Compatibility Tools** *(installed to `~/.local/share/Steam/compatibilitytools.d/`, leaving any other Proton builds you installed untouched)*:
- **Proton-GE** (`GloriousEggroll/proton-ge-custom`, `x86_64`) — shows up in Steam as **`GE-Proton (Latest)`**
- **Proton-CachyOS** (`CachyOS/proton-cachyos`, `x86_64-v3` Steam Linux Runtime, stable & nightly pre-releases) — shows up in Steam as **`Proton-CachyOS Latest (x86_64-v3)`** *(requires an `x86_64-v3` / AVX2 CPU — Intel Haswell, AMD Excavator, or most desktop PCs from ~2015 onward)*

Both Proton tools install into rolling folders with fixed Steam display names. Pick **`GE-Proton (Latest)`** or **`Proton-CachyOS Latest (x86_64-v3)`** in Steam once, and future updates apply to your games automatically without hunting through a growing list of old version numbers.

## First Run

1. Grab `frog-tarball-<version>-linux-x86_64.tar.gz` from [Releases](https://github.com/williamloures/frog-tarball/releases) and extract it (in Dolphin, your file manager, or with `tar`).
2. Launch `frog-tarball` (double-click it in your file manager or run `./frog-tarball` in a terminal).
   - If you're on **KDE Plasma 6**, you probably already have Qt 6. If double-clicking does nothing, open a terminal in that folder and run `./frog-tarball` to see which package from [Dependencies](#dependencies) below is missing (and check that the file is executable).
3. Click **Install to Apps Folder** on the top banner. Frog Tarball copies itself to `~/apps/FrogTarball`, creates its app menu launcher and icon, and asks if you'd like to relaunch from there. Once it does, you can delete the downloaded archive and extracted folder.
4. Keep your apps or Steam folder somewhere else? Open **Settings** from the toolbar to change your paths (saved in `~/.config/frog-tarball/settings.ini`). Changing a folder won't move anything you already have installed.

- **Using Proton in Steam:** Restart Steam after installing or updating a Proton tool, open a game's **Properties → Compatibility**, and pick **`GE-Proton (Latest)`** or **`Proton-CachyOS Latest (x86_64-v3)`**.
- **Using Flatpak Steam?** Point the Steam Proton folder in **Settings** to `~/.var/app/com.valvesoftware.Steam/.local/share/Steam/compatibilitytools.d`.

## Dependencies

> **Prebuilt releases:** Compiled on **Ubuntu 24.04 LTS** (`x86_64` Linux, `glibc` ≥ 2.39, `libstdc++` from GCC 13+, Qt ≥ 6.4). On distros with older base libraries, [build from source](#build-from-source) instead.

Install for your distro:

- **Ubuntu 24.04+ / Debian 13+ (Trixie):**
  ```bash
  sudo apt install libqt6widgets6t64 libqt6network6t64 libqt6xml6t64 libqt6concurrent6t64 libqt6svg6 qt6-wayland libarchive13t64
  ```
  *(Skip `qt6-wayland` on X11-only setups.)*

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
  *(Make sure `dev-qt/qtbase` has `gui widgets network ssl xml concurrent opengl` plus `wayland` and/or `X`, and `app-arch/libarchive` has `zlib` and `lzma`.)*

- **openSUSE Tumbleweed:**
  ```bash
  sudo zypper install libQt6Widgets6 libQt6Network6 libQt6Xml6 libQt6Concurrent6 libQt6Svg6 qt6-wayland libarchive13
  ```

### Optional helpers

Used automatically if present in your `PATH` (nothing breaks if they aren't):
- `ldd` — checks installed desktop apps (and staged self-updates) for missing shared libraries
- `xdg-open` — opens install folders and GitHub release pages from the app
- `update-desktop-database`, `gtk-update-icon-cache`, `kbuildsycoca6` — refreshes desktop launcher and icon caches after installs or removals

<details>
<summary>Exact shared libraries & Qt plugins (for minimal or custom distros)</summary>

- **System:** 64-bit Linux (`x86_64`) with `/proc` mounted
- **Qt 6 (≥ 6.4):** `Qt6Core`, `Qt6Gui`, `Qt6Widgets`, `Qt6Network`, `Qt6Xml`, `Qt6Concurrent`, `Qt6Svg` (`libQt6*.so.6`), plus the SVG image/icon plugin, an HTTPS/TLS backend (usually OpenSSL 3 + system CA certificates), and a display plugin (`qt6-wayland` for Wayland or XCB for X11/XWayland)
- **`libarchive` (`libarchive.so.13`):** built with `gzip` (`zlib`) and `xz` (`liblzma`) support
- **OpenGL / GLX:** `libOpenGL.so.0`, `libGLX.so.0` (normally pulled in by Qt 6 / Mesa / GPU drivers)

</details>

## What It Does

- **No GitHub account or API token needed:** Checks releases directly from GitHub and verifies SHA-256 checksums automatically whenever GitHub publishes them.
- **Safe in-place updates:** Won't overwrite an app while it's running, unpacks archives safely, and restores your previous version if something fails.
- **Stable & pre-release channels:** Detects what you already have installed so you can update in place, switch between stable and pre-release builds, launch installed desktop apps directly, uninstall cleanly, or run **Remove App & Data** after previewing every path it will delete.
- **App menu launchers & icons:** Creates `.desktop` shortcuts and official icons, spots missing or outdated ones, and lets you repair them in one click.
- **Missing-library heads-up:** Checks installed desktop apps (and Frog Tarball self-updates before replacing itself) in the background so you know right away if your distro is missing a shared library, without ever touching your system packages.
- **Clean, native Qt 6 interface:** Lightweight desktop window following KDE Plasma ergonomics with a resizable **Activity Log**, collapsible **Build & Technical Details**, configurable folders in **Settings**, and a `--root` sandbox mode for testing.

<details>
<summary>Under the hood</summary>

- **Release discovery:** Uses `/releases/latest` redirects, `releases.atom` feeds, and `/releases/expanded_assets/<tag>` (verifying SHA-256 digests whenever GitHub publishes them) with zero GitHub REST API calls. Proton-CachyOS tracks `-slr` stable and `-nightly` pre-release tags.
- **Version detection:** Reads Electron `resources/app.asar` (`package.json`) for Electron apps and Steam Proton `version`/metadata files for Proton builds.
- **Safety & atomic swaps:** Inspects `/proc` to catch running apps before updating, extracts via system `libarchive` while blocking `..` path traversal, absolute paths, and escaping symlinks, stages on the same filesystem, and swaps atomically with rollback on error. Patches `compatibilitytool.vdf` to stable internal keys (`GE-Proton-Latest` and `Proton-CachyOS-Latest-x86_64_v3`) without touching any other folders in `compatibilitytools.d`.
- **Shared-library checks:** Runs `ldd` asynchronously on installed desktop ELF binaries on startup/refresh, after installs/updates, and on demand (`Manage → Check Dependencies`), filtering out libraries bundled inside the app directory. Staged Frog Tarball self-updates are checked before swapping so an incompatible `glibc`/Qt build won't replace a working binary.

</details>

## Build from Source

You'll need a C++20 compiler, CMake ≥ 3.21, Ninja, `pkg-config`, and development headers for Qt 6 (`Core`, `Gui`, `Widgets`, `Network`, `Xml`, `Concurrent`, `Svg`, plus optional `Test`) and `libarchive`.

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

### Safe Test Sandbox

Want to poke around without touching your real `~/apps`, configs, or Steam folder? Redirect everything into a throwaway directory with `--root` (or `FROG_TARBALL_ROOT`):

```bash
./build/frog-tarball --root /tmp/frog-tarball-sandbox
```

## License

Licensed under the [GNU General Public License v3.0 or later](LICENSE).
