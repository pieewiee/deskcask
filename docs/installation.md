# Installation

[← Back to the README](../README.md)

## Requirements

- An x86-64 computer with a graphics driver that supports Vulkan.
- About 12 GB for the runner, the build tree, the Steam Runtime and the build container. Office comes on top. Its download is kept in `data/odt` next to the installed copy, so plan for at least 25 GB in total.
- Bash, Git, Python 3 with venv and pip, curl, tar, xz, unzip, patch, awk, GNU coreutils, diffutils, findutils, gzip, procps, util-linux and rootless Podman. Podman needs entries for your user in `/etc/subuid` and `/etc/subgid`.
- For menu entries and icons also wrestool, ImageMagick 7, `update-mime-database` and `update-desktop-database`. File associations also need `gio`.

On Fedora:

```sh
sudo dnf install git python3 python3-pip curl tar xz unzip patch gawk procps-ng util-linux podman \
  icoutils ImageMagick shared-mime-info desktop-file-utils glib2
```

On Ubuntu 26.04 (`bubblewrap` is needed because AppArmor blocks the copy inside the Steam Runtime):

```sh
sudo apt install git python3 python3-venv curl tar xz-utils unzip patch gawk procps util-linux podman \
  bubblewrap icoutils imagemagick shared-mime-info desktop-file-utils libglib2.0-bin
```

On Arch Linux:

```sh
sudo pacman -S --needed git python curl tar xz unzip patch gawk procps-ng util-linux podman \
  icoutils imagemagick shared-mime-info desktop-file-utils glib2
```

## Install

Clone the repository to a permanent path without spaces or commas. Menu entries and some links in the prefix refer to it. Run everything as your normal user, not as root.

```sh
git clone https://github.com/pieewiee/deskcask.git
cd deskcask
./ms365 test
./setup.sh all
./setup.sh wayland
MS365_LANG=en-us MS365_PRODUCT=O365HomePremRetail ./ms365 install
./ms365 doctor
./ms365 run word
```

| Command | What it does |
| --- | --- |
| `./ms365 test` | Runs offline checks. Downloads nothing. |
| `./setup.sh all` | Downloads the pinned upstream installer, GE-Proton, umu, Zig and a font, takes a Direct2D library from Fedora's Wine package in a Podman container, then builds the compatibility libraries. |
| `./setup.sh wayland` | Builds the patched Wine libraries in a Podman container. The container image alone takes 7 GB. This step is required on X11 too. |
| `./ms365 install` | Creates the prefix in `data/prefix`, installs fonts, WebView2 and other Microsoft components, then downloads and installs Office. Leave the installer window alone. The script closes it when Office is installed. |
| `./ms365 doctor` | Checks the tools, the runner, the built files and whether Office is installed. `./ms365 status` lists the installed apps. |

Choose two values for the install step:

- `MS365_PRODUCT` must match your subscription. Use `O365HomePremRetail` for Microsoft 365 Personal and Family, `O365BusinessRetail` for Apps for business and `O365ProPlusRetail` for Apps for enterprise. The default is `O365ProPlusRetail`. `O365BusinessRetail` is accepted by the launcher but has not been tested.
- `MS365_LANG` sets the Office language. The default is German (`de-de`).
- Date, number and paper formats follow the regional formats of your desktop (`LC_TIME`), also if its language differs. Wine's own dialogs then use that language too. Close all Office apps after a change.

Set both again if you have to repeat the install step.

The launcher leaves out Teams, OneDrive, Skype for Business, Access, Publisher and the new Outlook, whose setup fails under Wine. Classic Outlook is installed.

## Sign in and finish

Word offers to sign in on the first start. Use the account that holds your subscription. The sign-in page runs in Microsoft's WebView2. Start the other apps after you have signed in to Word. They then use the same account. If a sign-in page stays blank, close the app and start it again.

Once the apps work, run `./setup.sh desktop`. It writes menu entries, icons and the launcher link in `~/.local/bin`.

## Remove

Run `./ms365 kill`, then delete the checkout. This also deletes the local mail cache, all Office settings and the backups in `backups/`. If you ran `./setup.sh desktop`, also delete `ms365-*.desktop` in `~/.local/share/applications`, the `ms365-*.png` icons in `~/.local/share/icons/hicolor/256x256/apps`, `~/.local/share/mime/packages/ms365-mime.xml` and `~/.local/bin/ms365`. The Steam Runtime in `~/.local/share/umu` is shared with other programs that use umu.

The build images stay in Podman and take more than 7 GB. List them with `podman images`. Remove `registry.gitlab.steamos.cloud/proton/steamrt4/sdk/x86_64` and `registry.fedoraproject.org/fedora:45` with `podman rmi` if nothing else uses them.

## Installation details

`./ms365 status` shows the configured product and the installed apps. The launcher reads the installed Home, Business or ProPlus product ID from the Wine prefix for subsequent launches, status checks and repairs. An explicit `MS365_PRODUCT` takes precedence. Changing the variable alone does not convert an existing installation. Use a separate prefix when switching editions and keep a backup until you have verified sign-in and your documents.

The repository contains build scripts, Wine patches and maintenance utilities. Office, the runtime and user data stay on the local machine.

The Wine build step produces the X11 driver, win32u, WinHTTP, D3DCompiler 47, Windows.Web, combase, VBScript, OLE32, the Media Foundation libraries for PowerPoint video, Direct2D for OneNote and PowerPoint and the Wayland driver. Use `./setup.sh winefix` to rebuild selected components in an existing build tree. Stop all Office applications before replacing any runtime components.

## File associations

Run `./setup.sh associations` to install the menu entries and make Microsoft 365 the default for the following files in your Linux user account. This requires `gio`. The regular `./setup.sh desktop` command registers support without changing defaults.

| Application | Extensions |
| --- | --- |
| Word | doc, docx, docm, dot, dotx, dotm, rtf |
| Excel | xls, xlsx, xlsm, xlsb, xlt, xltx, xltm, csv, tsv |
| PowerPoint | ppt, pptx, pptm, pot, potx, potm, pps, ppsx, ppsm, sldx, sldm |
| Outlook | msg, eml, oft, ics, vcs, vcf |
| OneNote | one, onepkg, onetoc, onetoc2 |

Associations use the desktop MIME database. Files sharing a MIME type use the same application. The installer leaves PDF and `mailto:` defaults unchanged. Change individual associations in KDE System Settings under File Associations.

The same command makes Microsoft 365 the default for `ms-word:`, `ms-excel:` and `ms-powerpoint:` links, which SharePoint and OneDrive use for **Open in Desktop App**. `./ms365 open-uri LINK` accepts only Word, Excel and PowerPoint files on `https://*.sharepoint.com` and returns once the link is accepted. A link for reading only works in Excel. Word and PowerPoint have no known switch for it, so the launcher refuses such a link instead of opening the file for editing.
