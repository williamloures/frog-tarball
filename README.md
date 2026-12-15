# Frog Tarball

Native Qt 6 + `libarchive` desktop manager for GitHub tarball applications and Steam Proton builds on Linux.

## Managed Software
- **Desktop Applications** (installed to your configurable apps folder, default `~/apps`, with `.desktop` entry and official SVG icon):
  - **Frog Tarball** (`williamloures/frog-tarball`) — self-installing and self-updating
  - **Ferdium** (`ferdium/ferdium-app`) — stable & nightly pre-releases
  - **Heroic Games Launcher** (`Heroic-Games-Launcher/HeroicGamesLauncher`) — stable & beta pre-releases
- **Steam Compatibility Tools** (installed to `~/.local/share/Steam/compatibilitytools.d/<versioned-folder>`):
  - **Proton-GE** (`GloriousEggroll/proton-ge-custom`, `x86_64`)
  - **Proton-CachyOS** (`CachyOS/proton-cachyos`, `x86_64_v3` Steam Linux Runtime — stable `-slr` & `-nightly` pre-releases; preserves versioned folder names so unmanaged tools like `Proton-CachyOS Latest-x86_64_v3` are never touched)

## Features
- **No GitHub REST API required:** Checks releases via Atom feeds (`releases.atom`), `/releases/latest` fallback, and `/releases/expanded_assets/<tag>` with automatic **SHA-256** verification.
- **Pre-release channel detection:** Reads Electron `resources/app.asar` (`package.json`) and Steam Proton `version`/metadata files to detect whether the installed build is stable or pre-release, with dedicated buttons to **Install**, **Install Pre-release**, **Update**, **Move to Pre-release**, **Move to Stable**, **Uninstall**, and **Clean** (full wipe with exact path preview).
- **Safe atomic updates:** Checks `/proc` so running apps aren't overwritten, extracts via system `libarchive` (blocking path traversal and escaping symlinks), stages on the same filesystem, and swaps atomically with rollback on error.
- **First-run self-integration & self-updates:** Detects when launched from a download/extract directory or when `.desktop`/icon integration is missing, installs itself into your apps folder, and updates itself in-place.
- **Configurable folders & test sandbox:** Change install paths in **Settings**, or pass `--root <dir>` (or `FROG_TARBALL_ROOT`) to isolate everything for testing.

## Quick Start (Prebuilt Release)

1. Download `frog-tarball-<version>-linux-x86_64.tar.gz` from [Releases](https://github.com/williamloures/frog-tarball/releases).
2. Extract it and run `./frog-tarball`.
3. Click **Install & Integrate Now** on the top banner to place Frog Tarball in `~/apps/FrogTarball` and register its desktop launcher and icon.

### Runtime Requirements
- Qt 6 (`Qt6Widgets`, `Qt6Network`, `Qt6Xml`, `Qt6Concurrent`, `Qt6Svg`)
- `libarchive` (`libarchive.so.13`)

## Build from Source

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
