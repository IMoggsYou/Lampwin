# AGENTS.md — how to work on Lampwin (MacWin)

Instructions for AI coding agents (Claude Code, Codex, Cursor, Copilot, …) and for
humans who want the short version. `CLAUDE.md` and `.github/copilot-instructions.md`
point here; keep this file the single source.

Lampwin brings macOS-style window animations (the genie effect) and squircle window
corners to Windows 11. Author: **IMoggsYou**. License: **GPL-3.0-or-later** with the
additional terms in `NOTICE` (keep "Created by IMoggsYou" in file headers and in the About
page; modified versions must be renamed).

**Two names.** People see **Lampwin** (since 1.5.0): texts, window titles, the installer,
the version resources, the README. Everything a computer looks for keeps the old name
**MacWin**: file names (`MacWin.exe`, `MacWinSetup-X.Y.Z.exe`, which 1.4.0's updater
needs), `%APPDATA%\MacWin`, the scheduled task, window classes, registered messages, the
installer's `AppId` and folder, `.macwinicons`, the code's namespaces and identifiers.
Never change those, and never reuse the GitHub name `IMoggsYou/MacWin` (its redirect is
how old copies still find the releases). In code use `MACWIN_DISPLAY_NAME` (C++) or
`Project.Name` (C#); in texts write Lampwin.

## Architecture in one minute

| Piece | Where | What it does |
| --- | --- | --- |
| Host `MacWin.exe` | `src/host/` (C++20, 64-bit) | Tray icon, settings, update checks, installs the global `WH_CBT` hook, renders the genie with Direct3D 11 + DirectComposition, IPC server |
| Hook DLL `MacWinHook64.dll` / `MacWinHook32.dll` | `src/hook/` | Loaded into **other programs**; MinHook detours of `ShowWindow`, `DefWindowProc`, `SetWindowPos`, … capture a snapshot and ask the host to animate; cuts window corners |
| `MacWinHelper32.exe` | `src/helper32/` | Puts the 32-bit DLL into 32-bit programs (thread-specific hooks) |
| Shared contracts | `src/common/` | `SharedSettings` (named section), `AnimRequest` (WM_COPYDATA), object names (`names.h`) |
| Desktop features | `src/host/desktop/` | Hot corners (low-level mouse hook on its own thread), the window overview (DWM thumbnails), light / dark by sunrise and sunset |
| Desktop widgets | `src/host/widgets/` | Run inside the host on their own thread (only while a widget is shown): Direct2D on the CPU into layered windows owned by the desktop, grid layout, drag and drop, weather from Open-Meteo |
| Island | `src/host/island/` | The pill at the top of the screen (music, calls, mirroring, notes) on its own thread, only while it is on; `MacWin.exe --island-snapshot <dir>` draws every view (and `island-motion.png`, how each comes in) |
| Settings app | `settings-app/` (C# / WPF, .NET 10) | The window users see; edits `%APPDATA%\MacWin\settings.json`, tells the host to reload |
| Installer | `installer/` (Inno Setup 6) | Program Files install, scheduled task (elevated autostart), .NET runtime, 11 languages |
| Translations | `i18n/*.json` | Every user-visible string of the settings app and the host |

More detail: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Build and test

Windows 11 x64; tools in [docs/BUILDING.md](docs/BUILDING.md).

```powershell
cmake --preset x64; cmake --build --preset x64            # host, DLL, settings app
ctest --test-dir build/x64 --output-on-failure            # unit tests, i18n check, shaders (fxc)
cmake --build --preset x64 --target MacWinSetup           # installer (also builds x86)
powershell -ExecutionPolicy Bypass -File tools\build-release.ps1   # all of it, like CI
```

- **Test build alongside an installation:** build both `x64-dev` and `x86-dev` →
  `build/x64-dev/bin` (own IPC names, `host-dev.log`). See [docs/BUILDING.md](docs/BUILDING.md)
  for the two local shortcuts and the handoff to older releases.
- **Functional checks** (MacWin must be running): `MacWinTestWindow.exe --cycle 3`,
  `--rapid 3`, `--open-close 3`, `--corners --quiet` (exit code 0 = pass);
  `MacWinTestWindow32.exe` for 32-bit. Run them with **one** MacWin. Current builds
  reserve the desktop for one engine at a time.
- **Settings window without clicking:** `MacWin.Settings.exe --snapshot <dir> --lang <code>
  [--theme light|dark] [--page general]` renders every page to PNG (and `page<n>-end.png`
  scrolled down) and exits. Use it to check layouts and translations.
- **Widgets without the desktop:** `MacWin.exe --widget-snapshot <dir> [--lang <code>]
  [--theme dark]` draws every widget in every size with sample data into `widgets.png` and
  exits. Use it after changing `src/host/widgets/` or a `host.widgets.*` text.
- Logs: `%LOCALAPPDATA%\MacWin\host.log` (previous run: `host.old.log`),
  `settings.log`, crash dumps in `crashes\`.

## Hard rules

### The hook DLL runs inside other people's programs

A crash or hang there takes down Explorer, a browser or a game. In `src/hook/`:

- No C++ exceptions (`-fno-exceptions`), no RTTI. Allocate with `new (std::nothrow)` and
  fall back to the default Windows behaviour when something fails.
- `DllMain` / `ShouldLoadIntoThisProcess` run under the loader lock: kernel32 and CRT
  string functions only. No user32, no threads, no waiting.
- Every detour must have a cheap fast path and must call the original API in the end.
- Never add an import to the DLL (each one is loaded into every process). Load rarely
  used APIs on first use (see `TaskbarState` in `genie_hooks.cpp`).
- The DLL must never load into the processes in `kNeverLoad` (`dllmain.cpp`) or next to
  anti-cheat. Keep the default `noInject` list in `src/host/settings_store.cpp` and
  `settings-app/Services/SettingsStore.cs` identical.
- Changing `SharedSettings` or `AnimRequest`: update the `static_assert`s **and** bump the
  `_vN` suffixes in `src/common/names.h` (and `MW_IPC_VERSION`).

### The shader is compiled when MacWin starts

`src/host/render/genie.hlsl` is compiled at run time (`Renderer::CompileShaders`); one
error turns every animation off. `ctest` compiles each entry point with `fxc` from the
Windows SDK (`MACWIN_SHADERS` in `CMakeLists.txt`): a new entry point goes in both lists.

### The Privacy page changes Windows itself

- Its switches are data in `settings-app/Services/PrivacyCatalog.cs`: documented policies
  and the values Windows Settings writes, never code copied from other tweak tools.
- Nothing that keeps the PC safe goes in there (Windows Update, Defender, SmartScreen,
  firewall, UAC, VBS …); `tests/settings` fails if it does.
- Changes go through `PrivacyEngine`: original backed up first, half-done switch rolled
  back. HKLM, HKCU policies and tasks run in a `--privacy` copy with administrator rights
  that accepts only catalogue ids. While developing, never apply a switch on your own PC:
  the tests use a fake PC, `--snapshot` only reads.

### Every user-visible string is translated

- Add the key to **all 11** files in `i18n/` (en, pl, zh-Hans, hi, es, fr, ar, bn, ru,
  pt-BR, ja). English (`en.json`) is the source. Keys: `settings.*` (settings app),
  `host.*` (tray, notifications, message boxes). Placeholders are `{0}`, the same in every
  language.
- XAML: `Text="{l:Tr settings.some.key}"`; C#: `Loc.T("…")` / `Loc.F("…", arg)`; C++:
  `i18n::T(L"host.…")` / `i18n::F(...)`, message boxes through `i18n::Message`.
- Installer texts live in `installer/languages/<Language>.isl` (`[CustomMessages]`, same
  keys in every file, UTF-8 with BOM).
- Use the terms in [i18n/GLOSSARY.md](i18n/GLOSSARY.md). Arabic is right-to-left: a Latin
  name followed by a number needs `‎` before the number (`Windows ‎11`).
- `ctest` runs `tools/check_i18n.cmake` (same keys, no empty text, same placeholders).
  Don't go through the languages one by one in `--snapshot`: when the layout is built to
  wrap and stretch (no fixed widths for text, `TextWrapping`, the window's `FlowDirection`)
  and `ctest` passes, one snapshot in English is enough. Snapshot another language only
  when a layout has to fit a fixed size or the owner asks for it.
  Details: [docs/TRANSLATING.md](docs/TRANSLATING.md).

### Changelog

Every user-visible change adds a line under `## [Unreleased]` in `CHANGELOG.md`
([Keep a Changelog](https://keepachangelog.com/en/1.1.0/) sections: Added, Changed, Fixed,
Removed, Security). Write it for users, not for developers.

### Style

- Follow the code around you: comments explain *why*, in full sentences; names over
  comments; no dead code. C++ formatting matches the existing files (4 spaces, 120 columns).
- New source files start with the license header (`python tools/add_license_headers.py`
  adds it).
- Commit messages: short summary with the area first (`Corners: …`, `Updater: …`),
  blank line, then why. Sign off (`git commit -s`, see CONTRIBUTING.md).
- For each commit containing Codex work, set `LAMPWIN_CODEX=1` for the commit and
  retain exactly one final trailer `Co-authored-by: Codex <267193182+codex@users.noreply.github.com>`.
  Run `python tools/coauthors.py install` once locally. Keep IMoggsYou as primary
  author, the noreply address, sign-off and signing settings. Never attribute human-only or
  bot-only work to Codex or rewrite history to add credit. For a squash, prepare and review
  the combined trailer block as documented in CONTRIBUTING.md. After an approved publication
  verify the merged SHA and GitHub's author links, including @codex.

## Working with GitHub

- Repository: <https://github.com/IMoggsYou/Lampwin>, owned by **IMoggsYou**, who is also
  the author named in the app, the license and the file headers. Use the
  `gh` CLI for issues, pull requests, runs and releases.
- Commit e-mail: the GitHub noreply address that is already in `git config user.email`;
  never a personal address.
- Changes go on a branch (`fix/...`, `feat/...`, `i18n/...`) and into `main` through a pull
  request that fills in `.github/PULL_REQUEST_TEMPLATE.md`. The **Build** workflow must be
  green (`gh pr checks <n>`); then squash-merge.
- Never force-push or rewrite `main`, never delete tags: installed copies update from the
  releases, and the history is public.
- CI: `.github/workflows/build.yml` (every push and PR) and `release.yml` (`v*` tags). A red
  run: read it with `gh run view <id> --log-failed`, fix it in a new commit.
- Issues use the forms in `.github/ISSUE_TEMPLATE` (bug, feature, translation); security
  reports go through private vulnerability reporting (SECURITY.md), never public issues.
- Dependabot opens PRs for the GitHub Actions versions; merge them when Build is green.
- Anything that publishes (pushing to `main`, tags, releases, repository settings) needs
  the owner's OK first.

## Releasing

1. Make sure `main` is green in CI.
2. Pick the version ([SemVer](https://semver.org): fix = patch, feature = minor).
3. Put it in `VERSION` (the only place; CMake, the csproj and the installer read it).
4. In `CHANGELOG.md` rename `## [Unreleased]` to `## [X.Y.Z] - YYYY-MM-DD`, add a new empty
   `## [Unreleased]` above it, update the compare links at the bottom.
5. Commit (`Release X.Y.Z`), then tag and push:
   `git tag vX.Y.Z && git push origin main vX.Y.Z`. Where tags can't be pushed (a cloud
   session), merge the release commit through a PR and run **Actions → Release → Run
   workflow** on `main`: it releases the version in `VERSION` and creates its tag.
6. `.github/workflows/release.yml` builds, tests, attaches `MacWinSetup-X.Y.Z.exe` and
   `SHA256SUMS.txt` and publishes the release with that changelog section. Installed copies
   find it within a day (the updater needs exactly those two file names).
   Once the owner has set up SignPath ([docs/SIGNING.md](docs/SIGNING.md)), the installer
   is signed first; until then it goes out unsigned.
7. The owner submits the version to winget ([docs/WINGET.md](docs/WINGET.md));
   `tools/winget-manifest.ps1` writes the manifests from the release.

## Things not to do

- Don't change the scheduled task name, the registered message names or the window class
  without handling older installs.
- Don't put user-visible text in code, logs excepted (logs are English).
- Don't run MacWin elevated from outside Program Files (the host refuses, on purpose).
- Don't add network access other than the updater and the Weather widget (Open-Meteo for
  the forecast, Nominatim for the town's name, rounded coordinates only, only while a
  Weather widget is on the desktop) — privacy promise in the README.
- Widgets: the main thread never waits for the widget thread (it answers the hook DLLs);
  they talk through posted messages only. Redraw a widget only when what it shows changes (and for
  the short fade or intro that follows; the fade timer stops when they end).
- Don't commit build output (`build/`) or personal settings.
