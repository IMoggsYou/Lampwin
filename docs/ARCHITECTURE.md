# Architecture

Lampwin has a 64-bit tray host, a WPF settings app, a 32-bit helper and two
builds of the hook DLL. The processes share named Windows objects. The
[compatibility notes](COMPATIBILITY.md) describe which windows keep native frames.

```mermaid
flowchart LR
    subgraph user["Any program (Explorer, Chrome, Notepad, …)"]
        DLL["MacWinHook64.dll<br/>MinHook detours:<br/>ShowWindow, DefWindowProc,<br/>SetWindowPos, CloseWindow, …"]
    end
    subgraph x86["32-bit programs"]
        DLL32["MacWinHook32.dll"]
    end
    Host["MacWin.exe (host)<br/>tray · settings · updater<br/>D3D11 + DirectComposition renderer"]
    Helper["MacWinHelper32.exe"]
    Settings["MacWin.Settings.exe<br/>(WPF, .NET 10)"]
    File[("%APPDATA%\MacWin<br/>settings.json")]
    Section[("Local\MacWin_Settings_v1<br/>SharedSettings")]
    GitHub[("GitHub Releases")]

    Host -- "global WH_CBT hook" --> DLL
    Host -- "starts" --> Helper
    Helper -- "thread hooks" --> DLL32
    DLL -- "WM_COPYDATA AnimRequest<br/>+ snapshot section" --> Host
    DLL32 -- "WM_COPYDATA" --> Host
    Host -- "publishes" --> Section
    Section -. "read" .-> DLL
    Section -. "read" .-> DLL32
    Settings -- "writes" --> File
    Settings -- "MacWin_ReloadSettings_v1" --> Host
    Host -- "reads/writes" --> File
    Host -- "HTTPS, once a day" --> GitHub
```

## A minimize, step by step

1. A program minimizes a window: `ShowWindow(SW_MINIMIZE)`, the title bar's minimize
   button (`WM_SYSCOMMAND` → `DefWindowProc`), `SetWindowPlacement`, `CloseWindow`, or a
   `HCBT_MINMAX` from another process (Win+D).
2. The hook DLL's detour (`src/hook/effects/genie_hooks.cpp`) captures the window with
   `PrintWindow(PW_RENDERFULLCONTENT)` into a pagefile section, cloaks the window and sends
   an `AnimRequest` (`src/common/ipc.h`) to the host with `WM_COPYDATA` (150 ms timeout).
3. The host (`src/host/ipc_server.cpp`) duplicates the handles, asks the taskbar locator
   (UI Automation) where the program's taskbar button is, and queues a `GenieJob`.
4. The render thread (`src/host/render/device.cpp`) uploads the snapshot, warps it with
   the genie mesh (`genie.hlsl`) frame by frame on the compositor clock into a
   DirectComposition swap chain in a transparent topmost window, and signals the DLL's
   events (first frame, done).
5. The DLL lets the real minimize happen behind the animation and uncloaks the window.
   If anything fails on the way, the DLL undoes its changes and Windows animates as usual.

Restores, opening and closing work the same way in the other direction. A minimize
snapshot is kept on the GPU (`snapshot_cache`, budget by GPU memory) so the restore can
show the window before it is visible.

### Modern genie

The render clock supplies linear progress. Reversing uses the same progress in
reverse order. `LampFrame::At` computes the two edge trajectories once per draw.
`GenieVS` bends the rows between them with a quintic curve and samples the
texture using the inverse of that mapping's local derivatives. The shadow
uses the same warp. Only the gap outside the window stretches the sheet,
so a target inside it cannot flip the image. A vertical taskbar swaps the axes.

Keep the CPU projection (`GenieVertex`), shader and WPF preview (`GenieMath`)
in sync. `shader.readback` compares moving frames with the CPU outline on
D3D11 WARP. The C++ and C# tests also check matching screen positions.

## Switching between open windows

The host tracks visible window lifetimes and foreground changes in
`ActivationTracker`. A show or restore owns its first activation.
Subsequent changes notify the island when it follows the active monitor.
They never reach the renderer. Legacy profiles containing
`genie.switchAnimations` are accepted without drawing an overlay.

## Switching builds

The Dev presets select the same IPC namespace in the host, both hook DLLs,
the helper and the settings app. The release channel keeps its original names.
Both reserve the original session mutex, so an older release cannot start a
second engine. Dev also reserves its old channel mutex. Manual launches ask
the other engine to quit through its registered message and wait for a process
or mutex signal before claiming the desktop. A scheduled or background launch
never requests a handoff. The `--installed` command in the Dev editor lets users
return to an older installation without modifying it.

## Window corners

The host sets `smoothCorners=1` for the standard Windows 8 px circle. For a custom
shape, `src/hook/effects/corners.cpp` checks that the window draws its entire visible
frame (Chromium, Electron or GPUI, including Discord Phoenix). `UpdateCut` uses
`SetWindowRgn` for a positive radius, hides the DWM border and adds a DirectComposition
shade and a transparent resize grip. Zero radius uses `DWMWCP_DONOTROUND` alone.

Windows with a system title bar, a layered surface or a system material stay with DWM.
Lampwin never replaces the backdrop. A change to `DWMWA_SYSTEMBACKDROP_TYPE` posts a
refresh to the owning thread to remove or reapply the region. `UpdateLook` handles
native rounding and optional border hiding. When a cut ends, the program gets its
latest corner and border preferences back. An unfamiliar class can qualify when
its visible bounds match its client, it has a resizable unowned frame and the
system backdrop is explicitly disabled. A direct surface also needs evidence
that DWM is not rendering its non-client area. Layered or material-backed
windows never receive a custom region. DWM's corner preference is a hint.

`CornerBands` builds the top rows of the binary region, skips the straight
middle and mirrors the rows at the bottom. The resize grip uses that same
outline. The DirectComposition shade and the animation shaders estimate
pixel coverage from the local normal. This smooths their edges without
replacing the application's content or pretending a Win32 region has alpha.

## Island

`src/host/island/` is the pill at the top of the screen. It runs on a thread of its own
(only while it is on) with one layered, topmost, never-activated window, drawn with
Direct2D on the CPU like the widgets and animated with springs. `island_sources.cpp`
reads what Windows already shows: the microphone and camera use it records for its own
icon (the CapabilityAccessManager consent store) for calls, the display paths for screen
mirroring, airplane mode, the mobile broadband adapter, Core Audio for mute and the default
output, and the power status; `widgets::MediaWatcher` with details gives the music, its
cover and timeline while music is enabled. Playback commands target the session
shown on the island. A queue preserves consecutive clicks and drops commands for
replaced sessions. The microphone indicator reports whether an app is using the microphone.
For a wired duplicate pair the island requests extension. Wireless displays open
Cast and complex wired layouts open display settings. `src/host/island/island_audio.cpp`
listens to the music app's own sound (per-process WASAPI loopback, falling back to the whole
output) and splits it into five bands with an FFT, only while the bars show; the call's bars
use the microphone's peak meter. Springs move its shape; a change of
view cross-fades, and each view's symbols come in over `Scene::since` (frames run only
while something moves). `MacWin.exe --island-snapshot <dir>` draws every view, and in
`island-motion.png` how each one comes in, frame by frame.

## Safety

- The DLL refuses to load into system processes and next to anti-cheat (`dllmain.cpp`),
  and into everything on the `noInject` list (exact names or folder patterns).
- Every hook has a fast path; the slow path counts itself (`HookScope`) so the DLL can
  drain all calls before it unhooks and unloads.
- The host holds an "alive" mutex: if it dies, the mutex is abandoned, every DLL unhooks
  itself and the windows come back. The scheduled task restarts the host.
- Elevated, the host only runs from Program Files (only administrators can replace the DLL
  there); shared objects get explicit security descriptors (`elevation.cpp`).

## Desktop widgets

`src/host/widgets/` puts widgets (clock, calendar, weather, system gauges, battery,
network, note, photo, countdown, now playing) on the desktop. The settings app adds and configures them in `settings.json` (`widgets`);
the host places them and saves where they are dragged (`monitor`, `col`, `row`), and the
settings app never writes those.

- **A thread of their own** (`widget_host.cpp`), started only while a widget is shown. The
  main thread sends it copies of the settings and texts and never waits for it; edits made
  on the desktop come back as posted messages and are saved by the main thread.
- **Two layered windows per widget**: a click-through shadow and the card above it, both
  owned by the desktop window (`Progman`), so they always sit right above the wallpaper
  and under every program, and "Show desktop" leaves them alone. Explorer restarting
  (`TaskbarCreated`) recreates them.
- **Drawing** (`canvas.cpp`, `widget_draw.cpp`): Direct2D's software rasterizer into a
  premultiplied DIB, shown with `UpdateLayeredWindow`; no GPU memory. Cards use the same
  squircle as the windows. A clock's face is drawn once and only its hands every tick.
- **Grid** (`widget_layout.cpp`): cells of 164 DIPs (times the monitor's scale and the size
  setting) from the top-right of each monitor's work area; a drop snaps to the nearest
  free slot. A widget whose monitor is gone shows on the main one without losing its slot.
- **Timers**: one coalescable timer for the next change (the next second, minute or gauge
  sample); nothing while the session is locked, the display is off or a full-screen app runs.
- **Weather** (`weather.cpp`, `location.cpp`): every 30 minutes, only with a Weather widget,
  on a worker thread: Windows' position (WinRT `Geolocator`, rounded to 0.01°) or the chosen
  place when Windows won't tell or only guesses (accuracy over 5 km), the town's name from
  Nominatim when the PC moved more than 3 km, then the Open-Meteo forecast. The last answer
  is kept in `%LOCALAPPDATA%\MacWin\weather.json` (shown right after a restart), and what
  the location lookup found in `location.json` for the settings window.

## Desktop: hot corners, the overview, light and dark

`src/host/desktop/` runs in the host and touches no other program.

- **Hot corners** (`hot_corners.cpp`): only while a corner has an action, a thread of its
  own with a low-level mouse hook. The hook does a few comparisons per move; a corner the
  pointer stays in for 220 ms (no click, no button held, only outer corners of the
  desktop) is posted to the main window, which ignores it while something runs full
  screen.
- **Window overview** (`overview.cpp`): a topmost window over the monitor the pointer is
  on, showing a blurred, darkened capture of it and a DWM thumbnail of every Alt+Tab
  window. The thumbnails glide between where the windows are and a grid on a timer of the
  main thread, only during the animation. Ctrl+Alt+Up (a setting), the tray menu, a hot
  corner and `MacWin.exe --overview` (`MACWIN_OVERVIEW_MESSAGE`) open it.
- **Light and dark** (`appearance.cpp`, `sun.cpp`): one timer set to the next sunrise or
  sunset (NOAA's formulas, on the PC) or to the next chosen time, checked again on resume
  and on clock changes. Windows' location is asked on a worker thread (rounded to 0.01°,
  no network); a worker writes `AppsUseLightTheme` / `SystemUsesLightTheme` and the
  wallpaper, then tells every window.

The settings app's **Tweaks** page uses the Privacy page's engine (`PrivacyEngine`) with
its own catalogue (`TweaksCatalog.cs`, user settings only) and its own backup
(`%LOCALAPPDATA%\MacWin\privacy\tweaks.json`).

## Settings and languages

`settings.json` is written by the settings app and the host; both keep keys they don't
know. The host publishes the values into the shared section the DLLs read (a seqlock,
`common/settings.h`). The UI language (`language`: `auto` or a code) is resolved the same
way in C# (`Loc.cs`) and C++ (`i18n.cpp`) from `i18n/*.json`.

## Updates

`src/host/updater.cpp`: at most once a day (or on request) the host asks the GitHub API
for the latest release, downloads `MacWinSetup-X.Y.Z.exe` and `SHA256SUMS.txt` from that
release. Both download paths must match the release tag. The host checks a unique
SHA-256 entry and holds a read handle on the verified file through launch. Only
the requested version can use a manual installation request. An automatic install
requires both automatic settings to remain enabled. The state is written to
`%LOCALAPPDATA%\MacWin\update.json` for the settings window. On restart, an
unfinished installation is checked against the version that actually started.
The checksum comes from the same GitHub release as the installer. Independent
publisher verification still requires a trusted signing identity.
