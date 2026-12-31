<div align="center">

<img src="docs/media/lampwin.png" width="100%" alt="Lampwin for Windows 11 x64. Window animation and corner settings">

### macOS-style window animations, corners and desktop widgets for Windows 11

[![Download Lampwin](https://img.shields.io/github/v/release/IMoggsYou/Lampwin?label=Download&style=for-the-badge&color=5554d8&logo=github&logoColor=white)](https://github.com/IMoggsYou/Lampwin/releases/latest)
[![Build](https://img.shields.io/github/actions/workflow/status/IMoggsYou/Lampwin/build.yml?branch=main&style=for-the-badge&label=Build&color=16816a)](https://github.com/IMoggsYou/Lampwin/actions/workflows/build.yml)
[![GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0%2B-485574?style=for-the-badge)](LICENSE)

[Install](#install) · [Features](#features) · [Gallery](#screenshots) · [FAQ](#faq) · [Changelog](CHANGELOG.md)

</div>

Minimize a window and watch it fold into its taskbar icon. Restore it halfway through and the motion reverses. Switching between two visible apps with **Alt+Tab** keeps the windows in place and leaves their edges untouched.

<p align="center">
  <img src="docs/media/demo.gif" width="920" alt="The Modern genie preview folds a sample window into the dock and brings it back">
</p>

<p align="center"><sub>Modern genie · Rendered from the Settings preview at 30 fps</sub></p>

## What's new in 2.3

- **Modern genie** pulls the nearest window edge toward its taskbar icon first. Select it in **Window Animations** to try the new motion. Upgrading keeps your current style.
- **Ctrl+F** finds individual settings in English or your display language. Each result shows the page it opens.
- **App Icons** shows the old and new artwork side by side before replacing library icons or restoring the originals.

[Read the full changelog](CHANGELOG.md#230---2026-12-31) · [Check window compatibility](docs/COMPATIBILITY.md)

## Install

1. Open the **[latest release](https://github.com/IMoggsYou/Lampwin/releases/latest)** and download `MacWinSetup-x.y.z.exe` under **Assets**. The version in the filename matches the release.
2. Check the file against `SHA256SUMS.txt` from that release. Run the installer and choose whether Lampwin starts with Windows. Setup can install the .NET Desktop Runtime from Microsoft if needed.
3. Open Lampwin from the notification area. Pick a style in **Window Animations** and minimize a window to try it. **Ctrl+Alt+Shift+F12** quits Lampwin.

> **Upgrading from MacWin?** Install manually once if you are on 1.3.1 or earlier. The installer, settings folder and executable still use the name MacWin so existing installations can update.

### Requirements

| Component | Support |
| --- | --- |
| System | Windows 11 x64. Version 22H2 or later recommended. No native ARM64 build. |
| Graphics | Direct3D 11 with hardware acceleration or the WARP software renderer |
| Settings | .NET 10 Desktop Runtime for x64 |
| Applications | Native x64 and a helper for x86. Some 32-bit apps can miss their first opening animation. |
| Elevated windows | Requires an installed copy in Program Files |

### Uninstall

Use **Windows Settings → Apps → Installed apps → Lampwin → Uninstall**. To undo icon or Windows preferences, use **Restore** on the corresponding page first. Removing the application and restoring Windows preferences are separate operations.

## Features

| Area | What you can do |
| --- | --- |
| Motion | Choose Modern genie, Classic genie or Scale. Try Zoom, Shatter or Fragments for opening and closing. Adjust the pace and monitor targeting. |
| Window corners | Choose Windows rounding or a squircle with an adjustable radius on compatible frames. Set the border separately. |
| Island | Control supported music sessions, check microphone activity and see battery, headphones and screen mirroring events. |
| Widgets | Arrange clocks, calendars, weather, system gauges, battery, network, notes, photos, countdowns and Now Playing on a desktop grid. |
| Desktop | Open Window Overview with **Ctrl+Alt+↑**, assign hot corners, schedule light and dark themes and pair them with wallpapers. |
| App icons | Save a `.macwinicons` set, compare icons before applying it and restore the originals. |
| Settings | Search, export a profile, exclude specific programs and review individual Privacy and Tweaks changes before applying them. |

## Screenshots

### Motion and corners

<p align="center">
  <img src="docs/media/settings-light.png" width="49%" alt="Animation preview, style selector and duration slider in the light theme">
  <img src="docs/media/settings-dark.png" width="49%" alt="Squircle radius and frame options in the dark theme">
</p>

### Island and desktop

<p align="center">
  <img src="docs/media/island-settings.png" width="49%" alt="Island appearance and event controls">
  <img src="docs/media/desktop.png" width="49%" alt="Desktop settings including hot corners and Window Overview">
</p>

<p align="center">
  <img src="docs/media/island.png" width="920" alt="Compact notifications and expanded music and microphone views with sample data">
</p>

### Desktop widgets

<p align="center">
  <img src="docs/media/widgets.png" width="920" alt="Clock, calendar, weather, system gauges and notes from the widget gallery">
</p>

### App icons and privacy

<p align="center">
  <img src="docs/media/app-icons.png" width="49%" alt="Before and after thumbnails for an icon set, including a return to the Windows icon">
  <img src="docs/media/privacy.png" width="49%" alt="Privacy settings and controls for restoring previous values">
</p>

<sub>Images come from the [snapshot tools](docs/BUILDING.md#readme-gallery). The settings panel, widgets and Island use sample data. The status indicator is illustrative.</sub>

## Languages

Lampwin follows your Windows display language. Change it in **General → Language**. English is the fallback.

English · Polish · Simplified Chinese · Hindi · Spanish · French · Arabic · Bengali · Russian · Brazilian Portuguese · Japanese

<details>
<summary>Preview Japanese, Arabic, Hindi and Polish</summary>

<p align="center">
  <img src="docs/media/languages.png" width="920" alt="The same settings page in four languages, including the right-to-left Arabic layout">
</p>

</details>

## Light on your PC

The renderer sleeps between animations when no graphics recovery is pending. The tray host still checks for games and updates. Optional features have their own costs. A clock with a second hand redraws once per second. Cached window snapshots and reusable render targets consume GPU memory. See [how to measure animation timing](docs/BUILDING.md#animation-diagnostics).

## Privacy

Lampwin has no analytics or account requirement. During normal use it contacts external services for two features.

- **Updates** check GitHub for a release about once a day. Choose automatic or prompted installation, or disable checks in **General → Updates**.
- **Weather** requests a forecast from [Open-Meteo](https://open-meteo.com) every 30 minutes while a Weather widget is active. Manual search sends the place name you enter. With Windows location enabled, the widget rounds coordinates to about a kilometre and uses [Nominatim](https://nominatim.openstreetmap.org) to name the town when you move.

Icons, desktop shortcuts, schedules and the other widgets work locally. Music information comes from Windows media sessions. The Island reads audio levels locally while showing the bars and does not keep or send recordings. Setup may download the Microsoft runtime during installation.

## FAQ

<details>
<summary><b>Why does the installer say MacWin, and how can I check the file?</b></summary>

The original filename keeps older updaters working. Compare the output of `Get-FileHash .\MacWinSetup-x.y.z.exe -Algorithm SHA256` with the release checksum, using the downloaded filename. Stop if the values differ. A checksum alone does not identify a publisher. See [build attestations](https://github.com/IMoggsYou/Lampwin/attestations) and the [signing status](docs/SIGNING.md).

</details>

<details>
<summary><b>Why do some windows keep their original corners?</b></summary>

A system title bar, a custom region, per-pixel transparency or a detected system backdrop such as Mica can require native rounding. Lampwin leaves the frame under Windows control in these cases. Maximized and full-screen windows stay square. Compatibility depends on the window and app version. See the [compatibility notes](docs/COMPATIBILITY.md).

</details>

<details>
<summary><b>What happens with games and exclusions?</b></summary>

Lampwin skips protected processes, known anti-cheat software and common game directories. These checks cannot cover every game. Add a program or directory to **Exclusions → Never load Lampwin** before starting it.

</details>

<details>
<summary><b>How do I restore icons or Windows settings?</b></summary>

Choose **Use Windows icons** in App Icons. Pinned icons can require a refresh through **Restart File Explorer**. Privacy and Tweaks back up the values they change. Use **Restore** and review any reported failures. The catalog excludes Windows Update, Defender, the firewall and UAC.

</details>

<details>
<summary><b>What should I do if a window looks wrong?</b></summary>

Press **Ctrl+Alt+Shift+F12** to quit. Note the app version, Windows build, monitor scale and steps. [Report a bug](https://github.com/IMoggsYou/Lampwin/issues/new/choose) with sensitive information removed. Send security reports [privately](SECURITY.md).

</details>

## Build from source

```powershell
cmake --preset x64
cmake --build --preset x64
ctest --test-dir build/x64 --output-on-failure
cmake --build --preset x64 --target MacWinSetup
```

[Tools and build instructions](docs/BUILDING.md) · [Architecture](docs/ARCHITECTURE.md) · [Translation guide](docs/TRANSLATING.md)

## Contributing

Start with the [contribution guide](CONTRIBUTING.md) and [repository rules](AGENTS.md). Use the [issue forms](https://github.com/IMoggsYou/Lampwin/issues/new/choose) for bugs, ideas or translations.

## Credits

- The genie animation logic is ported from the Windhawk mod
  [MacOS Minimize Animation](https://github.com/Abdullah-Masood-05) by Abdullah Masood,
  with the genie engine by [Potassiumuncher](https://github.com/Potassiumuncher) (MIT).
- [MinHook](https://github.com/TsudaKageyu/minhook) by Tsuda Kageyu (BSD 2-Clause).

Full notices are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## License

Created by **[IMoggsYou](https://github.com/IMoggsYou)**. Copyright © 2026 IMoggsYou.

Lampwin is free software under the [GNU General Public License v3.0 or later](LICENSE),
with the additional terms in [NOTICE](NOTICE): keep the author attribution, mark modified
versions and give them another name and icon ([TRADEMARKS.md](TRADEMARKS.md)).

macOS is a trademark of Apple Inc. Windows is a trademark of Microsoft Corporation.
Lampwin is not affiliated with either.
