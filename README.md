# Launchy

A fast, modern keyboard launcher for Windows and Linux. 

20th Anniversary Edition, Launchy 3.0!

- **Website:** https://www.launchy.net/
- *(Looking for classic Launchy? See the `legacy` branch.)*

## Features

- **Fuzzy Search & Muscle Memory:** Instant search across apps, catalog files, recent files, and browser bookmarks with usage-weighted ranking.
- **Instant Answers:** Built-in math calculator, unit/currency-style conversions, hex/binary/color conversions, and time/date queries.
- **Quicklinks & Web Search:** Keyword and tab-chained quicklinks, fallback web search, and direct URL opening.
- **Productivity Tools:** Clipboard history, emoji/symbol picker, filesystem path browsing (`~/`, `/`, `C:\`), and system commands.
- **Modern UI:** Collapsible preview pane, automatic system dark/light theme detection, global hotkey, and background daemon with start-on-login.

## Building on Linux

Requires CMake (`>= 3.22`), a C++20 compiler, and Qt 6 (`Core`, `Gui`, `Widgets`, `Network`, `Sql`, `DBus`), plus `GTest` for running tests.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Package a `.deb` (installs launcher, autostart entry, desktop file, and icon):

```bash
cpack --config build/CPackConfig.cmake -B build
```

## Cross-Building for Windows (from Linux via Docker)

```bash
./scripts/build-win64.sh
```

Outputs `build-win64/launchy-3.0.10-win64-setup.exe` (NSIS installer) and `build-win64/launchy-3.0.10-win64.zip` (portable). Run automated Wine smoke tests with:

```bash
./scripts/test-win64-wine.sh
```

## CLI Usage

```text
launchy               Start daemon and show bar (or toggle if running)
launchy --hidden      Start daemon hidden in background
launchy --scan-stats  Print indexed apps/files/recent/bookmarks and exit
launchy toggle        Toggle running daemon window
launchy quit          Stop running daemon
```

## License

GNU General Public License v3.0 — see [LICENSE](LICENSE).
