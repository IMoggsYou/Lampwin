# Building Lampwin

## Tools (Windows 11 x64)

| Tool | Version | Install |
| --- | --- | --- |
| llvm-mingw (UCRT) | 20261006 or newer | `scoop install mingw-mstorsjo-llvm-ucrt` |
| CMake | 3.25+ | `scoop install cmake` or cmake.org |
| Ninja | any | `scoop install ninja` |
| .NET SDK | 10.0 | `winget install Microsoft.DotNet.SDK.10` |
| Inno Setup | 6.5+ (installer only) | `scoop install inno-setup` |
| Python | 3.x (optional, for `tools/*.py`) | `winget install Python.Python.3.12` |

The presets add `%USERPROFILE%\scoop\apps\mingw-mstorsjo-llvm-ucrt\current\bin` to `PATH`;
with llvm-mingw elsewhere, put its `bin` on `PATH` yourself.

## Commands

```powershell
cmake --preset x64                  # configure (build\x64)
cmake --build --preset x64          # MacWin.exe, MacWinHook64.dll, settings app, test window
ctest --test-dir build/x64          # unit tests and the translation check
cmake --build --preset x64 --target MacWinSetup   # x86 parts + installer
```

Everything lands in `build\x64\bin` (the x86 preset builds `MacWinHook32.dll`,
`MacWinHelper32.exe` and `MacWinTestWindow32.exe` into the same folder). The installer is
`build\installer\MacWinSetup-<version>.exe`. `tools\build-release.ps1` runs all of it and
writes `SHA256SUMS.txt`, exactly like CI.

## README gallery

Use the **snapshots** artifact from a manually dispatched Build on the revision
being illustrated. The normal pull request job produces a smaller set. Keep
the page indexes, frame numbers and manifest together. Download into an empty
directory on Windows. The generator needs Python 3.10+, Pillow, Segoe UI and
FFmpeg on PATH.

```powershell
gh run download <run-id> --repo IMoggsYou/Lampwin --name snapshots --dir build/gallery-source
./tools/check-snapshots.ps1 -Output build/gallery-source -VerifyOnly -Review -ScaleMatrix -Media
python tools/media/compose.py build/gallery-source
python tools/ci/check-docs.py
```

To collect the same inputs on a clean Windows test desktop after building,
run `./tools/check-snapshots.ps1 -Review -ScaleMatrix -Media -Output build/gallery-source`
instead of downloading them. Never use a personal profile for published images.
The shell wrapper `tools/media/make-gif.ps1 -Snapshots build/gallery-source`
also regenerates the entire set so the GIF stays in sync.

The generator verifies its inputs, uses named pages, and records the icon,
version and image hashes in [gallery.json](media/gallery.json). Review the
light and dark pages, the RTL layout, complete rows of widgets, the Island
examples and both directions of the preview loop before committing. The
1280 × 640 social card is separate from the README header. GitHub stores its
active copy under repository settings.

## Presets

| Preset | Output | Use |
| --- | --- | --- |
| `x64` | `build\x64` | The real build |
| `x86` | `build\x86` → `build\x64\bin` | 32-bit DLL and helper (the installer target runs it) |
| `x64-dev` | `build\x64-dev` | Dev host, settings, 64-bit DLL and tests |
| `x86-dev` | `build\x86-dev` → `build\x64-dev\bin` | Matching 32-bit Dev DLL and helper |

### Switch between Dev and Release

Build both architectures of the same channel. Start the development build without
administrator rights. The following commands build and test it without starting it.

```powershell
cmake --preset x64-dev
cmake --build --preset x64-dev
cmake --preset x86-dev
cmake --build --preset x86-dev
ctest --test-dir build/x64-dev --output-on-failure
./tools/dev-shortcuts.ps1
```

The last command makes two shortcuts inside `build/x64-dev`. **Lampwin Dev**
starts the local engine and opens its settings. **Lampwin Release** returns to
the copy installed in `%ProgramFiles%\MacWin`, including releases older than the
handoff support. Use this shortcut for older versions because their original
launchers cannot ask Dev to exit. Nothing is installed by these commands.

With two updated builds, opening the other host or its settings manually
requests a clean shutdown of the active engine. An unconfirmed shutdown
does not start a second engine. A scheduled start or a new `--background`
Run entry leaves the current engine alone. The shared profile stays in
`%APPDATA%\MacWin`. Dev has its own `host-dev.log`, `settings-dev.log` and
`update-dev.json`. Automatic installation of public releases is reserved for Release.

## The version

`VERSION` at the repository root is the only place it is written. CMake (`project()`,
`gen/version.h`, the version resources), the settings app's csproj and the installer all
read it. With Python installed, CTest checks local documentation links, the
screenshots shared by both READMEs and version ordering and comparison links
in the changelog. After packaging, CI and `tools/build-release.ps1` inspect
the actual PE files for the expected version, publisher metadata and machine
types. This metadata check does not verify a digital signature.

For the reproducibility check, use Inno Setup 6.6.1 or later. Its
[`notimestamp` file flag](https://jrsoftware.org/inno-setup/documentation/topic_filessection.htm)
omits the source files' modification times. Older compilers keep the original
file flags. LLVM-MinGW omits wall-clock timestamps from the PE headers.
After a full build, run `./tools/ci/check-rebuild.ps1` in the same source
checkout with the same compiler versions. A manual Build in Actions runs
this check automatically. It uses fresh CMake directories and compares the
SHA-256 of ten files and the unsigned installer. This checks repeatability
on a single machine. NuGet caches and the .NET intermediate directory can
be reused. Signed installers can differ because of the signature timestamp.

## Desktop runtime

The installer probes the four published settings files using `--check-runtime`
before offering a repair. This exits before opening a window, creating a
singleton or reading the profile. A missing runtime leaves the native host
available. For an offline install, use a previously verified x64 .NET 10
Desktop Runtime from [Microsoft](https://dotnet.microsoft.com/download/dotnet/10.0)
and then reopen Settings.

For a runtime update, change the x64 URL and SHA-256 together in
`installer/MacWin.iss`. Use the stable installer in the
[Microsoft package manifest](https://github.com/microsoft/winget-pkgs/tree/master/manifests/m/Microsoft/DotNet/DesktopRuntime/10).
Run **Build** manually on the review branch to check the downloaded bytes
and Microsoft signature without launching the package. Every hosted build also
checks the WPF probe with a working and a deliberately unavailable framework.

A manually dispatched Build also downloads the current public release through
the updater's own WinHTTP code. It reads the metadata and checksums, streams the
installer into a temporary file, compares SHA-256 and closes the file for deletion.
It never starts the installer. Local CTest runs use simulated HTTP completions,
including late callbacks after cancellation, without accessing the network.

## Installer recovery

When replacing a previous installation, Setup checks that the running host and
settings window belong to the installation directory. A failed shutdown stops
the update. The previous package is staged under a timestamped
`Lampwin-recovery-*` directory in the application folder. Setup verifies the
copies before moving the mapped hook DLLs aside. A cancelled file installation
restores the previous files when Setup runs its shutdown callback.

If a restore fails, preserve that directory and the Setup log. Compare its
`SHA256SUMS.txt` with the saved files for diagnosis. The local manifest checks
consistency only. Obtain a trusted installer for the previous release before
reinstalling. Do not execute files from a recovery folder. A power cut or forced
termination can prevent the callback. Task Scheduler state, new files absent
from the previous version and a full machine rollback are outside this mechanism.

The Build workflow runs `tools/ci/check-install-recovery.ps1` on a disposable
Windows runner. It extracts the actual file list with a separate non-elevated
fixture, tests the shared Inno routines, compares file hashes after partial
replacement and checks two synthetic profiles. It also blocks the second DLL
rename and corrupts a staged backup to check rollback. It never starts the installed
host, changes a Windows policy or registers a scheduled task. A full install,
upgrade and uninstall across privilege levels still require an isolated VM.

## Debugging tips

### Animation diagnostics

With the SDK shader compiler installed, `ctest --test-dir build/x64 -R shader.readback`
compiles the required entry points and renders synthetic BGRA textures offscreen
using D3D11 WARP. The test compares crop offsets, alpha repair and all six
styles at rest. It does not sample the desktop.

The hosted Windows test links the production WinEvents listener into an isolated
test process. Two test windows exchange foreground 100 times at 72 ms intervals.
It checks ordered identities, visibility and the absence of animation windows.
A missing desktop or DWM is reported as a skip. For a full host run, use the
trace checker below to detect unexpected lifecycle requests or highlights.

Build runs check both panel sizes with -Review. Manual runs use the additional -Media option to render the
full genie preview and language sheet inputs alongside the test snapshots.
They also start 30 fresh processes per architecture.
Each opens two consecutive test windows on the same thread. A 64-bit observer
records delivery of each out-of-context `EVENT_OBJECT_SHOW` on the same QPC
clock as the client's `ShowWindow` entry, return and first `WM_PAINT` interval.
The test checks all 120 identities and timestamp orderings. Counts and delay
percentiles describe that worker only. This isolates notification timing.
The probe cannot establish when the x86 helper is ready, when an animation
request reaches the host, or when DWM displays the first frame.

The manual stress test minimizes and restores a real x86 and x64 test
window 500 times each. For each pair, the production renderer takes two
jobs with synthetic textures and fixed dock targets. It must present each
one, store the minimize snapshot, consume it on restore, then release the
window. The observer checks actual window states and reports handle counts.
These are accelerated 80 ms animations. The test isolates the renderer and
Windows state changes from the hook, IPC, capture and taskbar lookup.

For an interactive test desktop, run **one** `MacWin.exe --trace-animations` and select
custom open, minimize, restore and close animations. Use an empty output directory per run.

```powershell
python tools/check-animations.py open-close --arch x64 --output build/check-open
python tools/check-animations.py cycle --rounds 1 --arch x86 --output build/check-cycle
python tools/check-animations.py rapid --output build/check-rapid
python tools/check-switching.py --rounds 100 --expect native --interval-ms 90 --wait-focus 5 --output build/check-focus
./tools/check-snapshots.ps1 -Output build/check-images -ScaleMatrix
```

The animation checks pair test actions with the host's QPC timestamps and report
the first successful DXGI Present per request. A missing request fails the default
check even if the client exited normally. Use `--expect system` only when testing
with custom animations off. The focus check alternates two visible test clients
and stops if another program gets focus. It checks foreground changes and
unexpected lifecycle requests. It does not simulate Alt+Tab or taskbar clicks.
Displayed frames, image quality and actual display latency still need a separate
screen recording or compositor trace. The snapshot check requires all settings
pages, sample dialogs, preview frames, both widget sheets and both island sheets.
With `-ScaleMatrix`, each of the 11 settings pages is also drawn in the light
and dark runs at 100%, 125%, 150%, 175% and 200% raster density. These images
come from the WPF visual tree. Check real layout reflow and monitor changes
separately on a per-monitor DPI desktop.

Use `-SettingsOnly -ScaleMatrix -Review` on a fresh output directory to include
compact pages, draft and undo scenarios, search, an icon set comparison and
all four genie samples. Each review writes row layout checks to `layout.txt`.
The `-Media` run includes the English dark review for the app icons image.
Run `./tools/check-snapshots.ps1 -PreviewOnly -Output build/preview-loops`
to record the five WPF styles without starting the desktop engine. This checks
both directions of each minimize loop and the two closing effects. Add
`-VerifyOnly` to validate an existing set. These are deterministic samples,
not desktop frame timing measurements.

- In a traced run, each finished effect also logs a `trace=pacing` record. The
  interval percentiles use successive successful Present returns for that effect.
  The first frame has no preceding interval. Ignore records with zero intervals.
  A nonzero overflow count indicates a truncated sample. The long count covers
  intervals above 1.5 times the DWM period, or −1 without a valid clock.
  Use ETW or a display capture to measure actual missed frames. The byte counts
  describe the swap chain and MSAA textures, excluding snapshots and driver allocations.
- Compare runs with the same power mode, monitor, refresh rate, DPI, effect, window
  size, active widgets and workload. Keep the first launch separate from warm runs.
  Record the build and capture the logs before restarting the host.
- Settings snapshots include a `pages.json` index. Keep it with the PNGs when
  preparing README images. The preview recorder supports `--style shatter` and
  `--style fragments` with a fixed seed for frame comparisons.
- The normal host log includes elapsed draw time and the first successful Present.
- The `x64-dev` preset (or `-DCMAKE_CXX_FLAGS=-DMACWIN_DEBUG_LOG`) gives the DLL's `OutputDebugString`
  messages (DebugView).
- Ctrl+Alt+Shift+F12 quits MacWin at once if something goes wrong while testing.
