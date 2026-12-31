# Window compatibility

[Overview](../README.md) · [Diagnostics](BUILDING.md#animation-diagnostics)

Lampwin 2.3 targets Windows 11 x64. Corner selection is per window. Two windows
from the same process can use different rendering paths. A window that keeps
its native corners can still animate.

## How to read the result

- **Native**. Windows and the application retain control of the frame. An explicit
  system backdrop such as Mica, Mica Alt or Acrylic rules out a custom cutout.
  The radius slider cannot dictate the shape of the system material.
- **Region**. A compatible restored window can use a custom radius. Lampwin
  checks the visible frame against client bounds and respects the program's own
  window region. Windows regions have whole-pixel edges even when the animation
  or shadow uses antialiasing.
- **Unknown**. No visual result has been recorded. A framework or a version
  obtained from package metadata is only a starting point for testing.

[Frame checks](../src/hook/effects/corners.cpp) recognize Chromium-style and
`Zed::Window` frames. Other classes need additional evidence of client-side
rendering and an explicit absence of a system backdrop. A reported `AUTO`
backdrop alone cannot establish what an application draws. A failed backdrop
query keeps the native path. Maximized and full-screen windows do not get a
custom cutout. Do not remove system, game or anti-cheat exclusions for testing.

## Checks during 2.3 development

The Windows 11 upgrade from 2.2.0 preserved the settings file and the startup
task. The following results cover the sample programs on one test setup.

| Check | Observation | Scope |
| --- | --- | --- |
| Focus changes | 100 consecutive switches at 110 ms intervals, no extra lifecycle animation requests | Two open x64 and x86 test windows. Earlier 90 ms runs were interrupted. This measures foreground changes, not physical Alt+Tab input. |
| Corners and materials | 56 checks passed per architecture | Synthetic frames on x64 and x86. Snap and real application visuals still need separate checks. |
| Open, close, minimize and restore | All three x64 sequences passed. The first open request was missing in each of three fresh x86 processes. | The 32-bit helper can arrive after the first window becomes visible. Subsequent requests were recorded. |

## Observations during 2.2 development

These are partial observations from individual Windows builds. Neither a region
nor a log entry establishes visual quality. The other rows are a test list.
Window technologies in untested rows are candidates to identify on the target
version. A dash means no version or result was collected for that column.

| Application | Version observed | Window or candidate | Corners | Backdrop | Motion | Verification and next check |
| --- | --- | --- | --- | --- | --- | --- |
| Codex (ChatGPT.exe) | 26.1218.6710.0 | Chrome_WidgetWin_1 | Native | MAINWINDOW | Minimize and restore logged | Partial. Compare sidebar over two backgrounds |
| Discord Phoenix | 2.0.102170 | Zed::Window | Region detected | AUTO | — | Partial. Check resizing, maximize and restore |
| ChatGPT desktop | — | Identify separately | — | — | — | Untested. Check the client independently of Codex |
| Spotify | 1.3.6.1921 | Chromium / CEF | — | — | — | Version only. Player and mini window |
| Discord Canary | 1.0.1442 | Electron | — | — | — | Version only. Hide to tray and reopen |
| Discord stable | — | Electron | — | — | — | Untested. Main window and pop-outs |
| Claude | 19.9903.1.0 | Confirm client | — | — | — | Version only. Sidebar and theme changes |
| VS Code | 1.151.1 | Electron | — | — | — | Version only. Both title bar modes and multiple windows |
| Chrome | — | Chromium | — | — | — | Untested. Tear a tab out |
| Brave | 159.1.101.68 | Chromium | — | — | — | Version only. Normal and private frames |
| Edge | 159.0.4402.78 | Chromium | — | — | — | Version only. Vertical tabs and Snap |
| Firefox | — | Gecko / Win32 | — | — | — | Untested. First window and custom title bar |
| Telegram | 7.5.4.0 | Qt | — | — | — | Version only. Native frame option |
| WhatsApp | — | Identify package | — | — | — | Untested. Separate call window |
| Steam client | 2.10.91.91 | Win32 / CEF | — | — | — | Version only. Library UI, no games |
| Obsidian | — | Electron | — | — | — | Untested. Pop-out pane |
| Windows Terminal | 1.24.12741.0 | XAML / Win32 | — | — | — | Version only. Acrylic and split panes |
| File Explorer | 10.0.26100.1425 | Windows shell | — | — | — | Version only. Eligible folder windows only |
| Notepad | 11.2607.14.0 | Packaged client | — | — | — | Version only. Tabs and Save As |
| Windows Settings | 10.0.26100.9949 | SystemSettings / XAML | — | — | — | Version only. Observe within existing exclusions |

## Repeatable checks

1. Use a disposable document with no personal information. Record the app version,
   Windows build, window class, DPI, GPU, refresh rate, frame style and monitor.
   Run one copy of Lampwin. Capture the original material over a plain background
   and a pattern, with focus both on and off the window.
2. Compare native rounding and the custom shape at 0, 15 and 40 px. Test resizing
   from every edge, caption buttons and clicks immediately inside and outside
   the curved edge. Check the border, shadow and client alpha independently.
3. Switch focus, minimize, restore mid-effect, hide to tray if applicable and
   reopen. A plain focus change must leave window edges untouched. Report a missed
   first open separately from subsequent opens. The 32-bit helper may attach
   after a window has already appeared.
4. Repeat with a theme change, Snap, maximize, full screen and a move between
   different display scales. Include 2560 × 1440 at 125%. Disable the effect and
   quit. Confirm the application's own frame and materials return. Check again
   after restarting.
5. [Report a discrepancy](https://github.com/IMoggsYou/Lampwin/issues/new/choose)
   with the exact failing step. Crop evidence to the sample window and remove
   paths and identifiers. Keep crash dumps private.

Hosted tests cover x86 and x64 fixtures, rendering and foreground events.
They do not certify third-party apps, physical monitor changes, HDR or game
performance.
