<p align="center">
  <img src="docs/images/icon.svg" width="112" alt="">
</p>

<h1 align="center">Deskcask</h1>

<p align="center"><strong>Microsoft 365 desktop apps on Linux.</strong><br>
Word, Excel, PowerPoint, Outlook and OneNote in one Wine prefix, connected to your desktop.</p>

<p align="center">
  <img src="https://img.shields.io/badge/Fedora-KDE-51A2DA?style=flat-square&logo=fedora&logoColor=white" alt="Fedora KDE">
  <img src="https://img.shields.io/badge/Plasma-Wayland-1D99F3?style=flat-square&logo=kdeplasma&logoColor=white" alt="Plasma on Wayland">
  <img src="https://img.shields.io/badge/GE--Proton-11--7-8F1D21?style=flat-square&logo=wine&logoColor=white" alt="GE-Proton 11-7">
  <img src="https://img.shields.io/badge/Status-experimental-E08A1E?style=flat-square" alt="Status experimental">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-LGPL--2.1--or--later-6A55E0?style=flat-square" alt="License LGPL 2.1 or later"></a>
</p>

<p align="center">
  <a href="#quick-start">Quick start</a> •
  <a href="#features">Features</a> •
  <a href="#status-and-limits">Status and limits</a> •
  <a href="#documentation">Documentation</a>
</p>

<p align="center">
  <img src="docs/images/overview.jpg" alt="PowerPoint, Excel and Outlook with a sample project on one desktop">
</p>

---

Deskcask is a set of scripts and Wine patches that installs the Windows desktop versions of Word, Excel, PowerPoint, Outlook and OneNote on x86-64 Linux. Office runs through GE-Proton and umu in its own Wine prefix. The command is called `ms365`.

Office itself is not included. The installer downloads it from Microsoft. You need your own Microsoft 365 subscription with the desktop apps and sign in through the normal Microsoft window. There are no product keys, and activation is not bypassed. [What the licensing library does →](docs/licensing.md)

## Quick start

> [!IMPORTANT]
> `./ms365 install` runs Microsoft's installer with `AcceptEULA="TRUE"` and lets Winetricks install Microsoft components without further questions. By running it you accept Microsoft's license terms. Read them first. Plan for at least 25 GB of disk space.

**1. Install the tools** (Fedora, [other distributions](docs/installation.md#requirements))

```bash
sudo dnf install git python3 python3-pip curl tar xz unzip patch gawk procps-ng util-linux podman \
  icoutils ImageMagick shared-mime-info desktop-file-utils glib2
```

**2. Get and build** as your normal user, in a permanent path without spaces or commas

```bash
git clone https://github.com/pieewiee/deskcask.git
cd deskcask
./setup.sh all
./setup.sh wayland
```

**3. Install Office** with the language and [product of your subscription](docs/installation.md#install)

```bash
MS365_LANG=en-us MS365_PRODUCT=O365HomePremRetail ./ms365 install
./ms365 doctor
```

**4. Sign in** with Word first, then add the menu entries

```bash
./ms365 run word
./setup.sh desktop
```

Keep the repository in place. Menu entries and the installed Office depend on it. [Full instructions and removal →](docs/installation.md)

## Features

<table>
<tr>
<td width="50%">

### 📊 Documents as you know them

Word, Excel and PowerPoint are the real desktop apps. Charts can be inserted and edited, and Office files open from the file manager and from SharePoint links.

[Word, Excel and PowerPoint →](docs/word-excel-powerpoint.md)

</td>
<td width="50%"><img src="docs/images/word.png" alt="Word with the navigation pane and a short report that contains a chart"></td>
</tr>
<tr>
<td width="50%"><img src="docs/images/slide-show.png" alt="A slide show with a chart on a blurred theme background"></td>
<td width="50%">

### 📽️ Present with everything

Presenter View on two monitors, embedded video, animations, shadows, transparency and the picture backgrounds of Microsoft's themes.

[Slide shows →](docs/word-excel-powerpoint.md#powerpoint-presenter-view)

</td>
</tr>
<tr>
<td width="50%">

### 📬 Outlook on your desktop

New mail arrives as a desktop notification, and a click opens it. Attachments open in the right app. Drag them to the file manager or into a browser.

[Outlook →](docs/outlook.md)

</td>
<td width="50%"><img src="docs/images/outlook.png" alt="An Outlook message with a workbook and a presentation attached"></td>
</tr>
</table>

### And more

- **📅 Teams meetings.** Microsoft's own add-in puts the Teams button into Outlook appointments. [Needs one more setup step](docs/teams.md#teams-meetings-from-outlook).
- **💬 Chat and call.** Contact cards and **Join** links open your Linux Teams app, for example [Teams Companion](https://github.com/pieewiee/teams-companion).
- **📓 OneNote.** Notebooks, search and sync, on Wine's native Wayland driver.
- **🖨️ Printers and formats.** Your network printers and your regional date, number and paper formats.
- **🛟 Backups.** Snapshot the whole Office profile, roll back, or try another build in a separate checkout.

## Everyday commands

| Command | What it does |
| --- | --- |
| `./ms365 run outlook` | Starts an app or brings its window to the front. Also `word`, `excel`, `powerpoint` and `onenote`. |
| `./ms365 run excel FILE` | Opens a file |
| `./ms365 status` | Lists the installed apps |
| `./ms365 doctor` | Checks the installation |
| `./ms365 backup` | Copies the Office profile. Close all Office apps first. |
| `./ms365 kill` | Ends all Office apps at once. Unsaved work is lost. |

## Status and limits

Tested by the maintainer:

| Area | Tested |
| --- | --- |
| Distribution | Fedora 45 |
| Desktop | KDE Plasma on Wayland, most apps through XWayland, OneNote with Wine's Wayland driver |
| Graphics | Intel on one computer, NVIDIA on another |
| Subscriptions | one Home (`O365HomePremRetail`), one ProPlus (`O365ProPlusRetail`) |
| Office | build 16.0.20625.20206, 64-bit, German interface |

Everything else is untested, including other desktops and AMD graphics. On Ubuntu 26.04 and Arch Linux only the first steps were checked, in a container or virtual machine: the offline tests, `./setup.sh all` and an empty prefix. The Wine build and Office have not been tried there.

Known problems:

- With NVIDIA graphics the driver can lose the Vulkan device during an accelerated PowerPoint slide show. On computers with an NVIDIA card the launcher therefore uses software rendering for slide shows, which drops frames when text fades in over a video.
- Outlook can draw some areas black for a moment, for example the calendar preview of an invitation. A helper detects and repaints them, so short artifacts remain possible. The latest fixes for this were tested on Intel graphics only.
- The Direct2D library for PowerPoint and OneNote is not complete. In slides, glow is weaker than on Windows, dashed lines can look solid, and SVG pictures may be missing in places. OneNote can show black areas instead of a few effects.
- Word's navigation pane can stay white after a document opens. It appears once you resize the window.
- OneNote can show black lists or a black page on X11. It needs the patched Wayland driver.
- The first Office app you start decides whether all apps use X11 or Wayland until the last one is closed. For OneNote on Wayland, start it first or on its own.
- Organizations that only admit managed or compliant devices will probably refuse the sign-in. This repository has no solution for that.
- Office does not update itself in this setup. The build is pinned in `versions.env`, and automatic updates are turned off. Security fixes arrive only when you install a newer build.
- Teams, OneDrive, Access and Publisher are not installed.

There is one maintainer. Support is best effort, and there is no warranty. Keep backups, and do not rely on this setup as your only way to open important documents.

## Documentation

| Guide | What you'll find |
| --- | --- |
| [Installation](docs/installation.md) | Requirements, setup commands, products and languages, file associations, removal |
| [Licensing and activation](docs/licensing.md) | What the licensing library does and what it does not do |
| [Word, Excel and PowerPoint](docs/word-excel-powerpoint.md) | Charts, themes and effects, Presenter View, embedded video |
| [Outlook](docs/outlook.md) | Notifications, attachments, scripts, rendering, diagnostics |
| [Outlook and Teams](docs/teams.md) | Meeting add-in, contact cards, chat and calls |
| [OneNote](docs/onenote.md) | Rendering, search and startup |
| [Backup, upgrades and sources](docs/maintenance.md) | Snapshots, testing another build, pinned versions |

## Contributing and security

See [CONTRIBUTING.md](CONTRIBUTING.md) for tests and patches and [SECURITY.md](SECURITY.md) for reporting vulnerabilities. Never post mail contents, addresses, tokens or company data in an issue.

## License

Copyright (C) 2026 pieewiee and contributors. The project's own code is free software under the GNU Lesser General Public License, version 2.1 or (at your option) any later version, like Wine. See [LICENSE](LICENSE). It comes without any warranty.

In this repository:

| Files | License |
| --- | --- |
| Scripts, tools, tests, documentation and other files not listed below | LGPL-2.1-or-later |
| `patches/*.patch` and `patches/*.diff` for Wine | LGPL-2.1-or-later, derived from [Wine](https://www.winehq.org/) and the GE-Proton changes to it |
| `patches/windows.web/` | LGPL-2.1-or-later, Wine source with its original copyright notices. `json_array.c` is modified, see `patches/windows.web-jsonarray-ivector.diff`. |
| `patches/shim-passive-instance.diff`, `patches/shim-teams-addin.diff` | LGPL-2.1-or-later, derived from [office365_flake](https://github.com/Tombert/office365_flake), Copyright (C) 2026 Thomas Gebert |

Downloaded by `setup.sh` or the installer, not part of this repository:

| Component | License |
| --- | --- |
| office365_flake (installer script and shims) | LGPL-2.1-or-later |
| GE-Proton | Wine and vkd3d-proton LGPL-2.1, DXVK zlib, Proton scripts BSD-3-Clause, others in its `LICENSE` file |
| Direct2D from Wine and the Fedora `wine-core` package | LGPL-2.1-or-later |
| umu-launcher | GPL-3.0. `tools/umu-run` loads its modules, so the two run together under GPL-3.0 terms. |
| Winetricks (inside GE-Proton) | LGPL-2.1-or-later |
| Zig compiler | MIT |
| pefile | MIT |
| Selawik fonts | SIL Open Font License 1.1 |
| Steam Runtime and its SDK image | many packages with their own licenses |
| Microsoft Office, Office Deployment Tool, WebView2, core fonts, MSXML, RichEdit, GDI+, .NET Framework and the Teams Meeting Add-in | proprietary, Microsoft's terms apply |

Microsoft Office is not included and not covered by the license of this project. You need your own license for it.

---

<p align="center"><sub>
Independent project, not affiliated with, endorsed by or supported by Microsoft. Microsoft, Microsoft 365, Office, Word, Excel, PowerPoint, Outlook, OneNote, Teams, SharePoint, Edge and Windows are trademarks of the Microsoft group of companies. The names only say what the software works with.<br>
All pictures use invented sample data. The title picture combines three real windows.
</sub></p>
