# Microsoft 365 on Linux

Run desktop Word, Excel, PowerPoint, Outlook and OneNote in a dedicated Wine prefix on x86-64 Linux. The launcher uses GE-Proton and umu. This is an experimental setup developed on a Fedora-based KDE desktop with XWayland.

The repository contains build scripts, Wine patches and maintenance utilities. Office, the runtime, user data and machine-specific sign-in integrations stay on the local machine. You need a valid Office license. A fresh clone will not reproduce an existing managed-device sign-in.

## Build a new installation

Use a permanent checkout path without spaces. The desktop shortcuts and some Wine symlinks refer to it. Allow several gigabytes for Office and additional space for the Steam Runtime SDK, the Wine build and backups.

Install Bash, Git, Python 3 with venv and pip, curl, tar, xz, unzip, patch, GNU coreutils, procps, util-linux and rootless Podman. Desktop integration also uses wrestool and ImageMagick. The runner includes Winetricks.

```sh
./ms365 test
./setup.sh all
./setup.sh wayland
./ms365 install
./ms365 doctor
./ms365 status
./ms365 run word
```

For a new Microsoft 365 Personal (Single) installation, use `MS365_PRODUCT=O365HomePremRetail ./ms365 install` for the install step. The default is `O365ProPlusRetail`. The launcher reads the installed Home, Business or ProPlus product ID from the Wine prefix for subsequent launches, status checks and repairs. An explicit `MS365_PRODUCT` takes precedence. Changing the variable alone does not convert an existing installation. Use a separate prefix when switching editions and keep a backup until you have verified sign-in and your documents.

The Wine build step is required even on X11. It builds the X11 driver, win32u, WinHTTP, D3DCompiler 47, Windows.Web, combase, VBScript, OLE32 and the Wayland driver. Use `./setup.sh winefix` to rebuild selected components in an existing build tree. Stop all Office applications before replacing any runtime components.

Run `./setup.sh desktop` once the apps work. It writes menu entries, icons and the launcher link in `~/.local/bin`. The default Office language is German. Set `MS365_LANG=en-us` consistently during installation and use for an English Office installation.

### File associations

Run `./setup.sh associations` to install the menu entries and make Microsoft 365 the default for the following files in your Linux user account. This requires `gio`, `update-desktop-database` and `update-mime-database`. The regular `./setup.sh desktop` command registers support without changing defaults.

| Application | Extensions |
| --- | --- |
| Word | doc, docx, docm, dot, dotx, dotm, rtf |
| Excel | xls, xlsx, xlsm, xlsb, xlt, xltx, xltm, csv, tsv |
| PowerPoint | ppt, pptx, pptm, pot, potx, potm, pps, ppsx, ppsm, sldx, sldm |
| Outlook | msg, eml, oft, ics, vcs, vcf |
| OneNote | one, onepkg, onetoc, onetoc2 |

Associations use the desktop MIME database. Files sharing a MIME type use the same application. The installer leaves PDF and `mailto:` defaults unchanged. Change individual associations in KDE System Settings under File Associations.

## Everyday use

```sh
./ms365 run outlook
./ms365 run excel /path/to/workbook.xlsx
./ms365 run powerpoint
./ms365 run onenote
./ms365 help
```

The launcher runs a second Office app in the existing prefix while retaining DXVK. It passes the Windows path of the app, so each launcher process ends together with its own app instead of waiting for the whole prefix. The defaults use XWayland for most apps, dark mode and reduced Office animations. OneNote prefers the patched native Wayland driver when available. The Wine patches address dragging maximized windows, panel placement, desktop resolution changes after an RDP reconnect and several Outlook compatibility issues.

### Excel startup

If Excel reports “IOPL not enabled” when opening a workbook, check that the installed language folder under `Office16` contains `XLLEX.DLL`. On startup the launcher repairs the links to this file in `Office16` and the matching Data Model resources folder. Relative links work even when Proton cannot see a host path such as `/var/home`. Existing DLL files are preserved.

### PowerPoint Presenter View

On a dual-monitor desktop, starting a slide show from the editor can pause or exit with status 126. PowerPoint repeatedly tries to load the optional camera activity monitor from `mfsensorgroup.dll`. The launcher adds a PowerPoint-only fallback to the Wine search path. It reports camera activity monitoring as unsupported so Presenter View can continue. It does not provide camera support.

Run `./setup.sh powerpoint` on an existing installation, then restart PowerPoint. New installations include the fallback in `./setup.sh all`. To compare behavior, close PowerPoint and run `MS365_PPT_SENSOR_FIX=0 ./ms365 run powerpoint`.

### Embedded PowerPoint video

If a video briefly flashes and returns to its poster, Wine's Media Foundation mixer may be receiving a new frame while it is still processing the previous one. The patched `mf.dll` keeps one outstanding request per PowerPoint video sink and retries a refused frame when the sink asks for more input. Audio sinks and other applications retain their normal behavior. The presentation and embedded media stay unchanged.

With two monitors, Wine's default video presenter can choose the foreground window when the decoder has no display target. Its frames then alternate with PowerPoint's own output across the entire Presenter View. The patched `evr.dll` keeps those frames offscreen so PowerPoint controls both windows.

Further faults could freeze or garble an accelerated slide show:

- In Wine's video renderer, the media clock and the presenter thread could each hold the lock the other one needed. `mf-renderer-deadlock.diff` gives the renderer's event sink a lock of its own.
- PowerPoint waits at most 500 ms for a texture shared between its two windows. DXVK before 3.2 overflows that timeout, and Wine then waits forever. `win32u-keyed-mutex-timeout.patch` restores the timeout. It has no effect once the runner ships DXVK 3.2 or later.
- When the decoder refused a compressed sample for a moment, Wine's media session put it at the end of its queue, and new samples could overtake waiting ones. The decoder then lost its references and could show broken blocks until the next keyframe. `mf-powerpoint-video.diff` keeps the samples in order.
- PowerPoint pauses and resumes a video while it starts. On resume, Wine's media source dropped the requests that were still on their way, so the media session could wait forever for its first picture and the slide kept its still image. `mf-source-resume.diff` keeps those requests.

On an existing build, close Office, run `./setup.sh powerpoint-video` and restart PowerPoint. New builds include this step in `./setup.sh wayland`. With all fixes in place, slide shows use PowerPoint's accelerated renderer, except on computers with an NVIDIA card. There the driver can drop the Vulkan device during a slide show (`VK_ERROR_DEVICE_LOST` in the DXVK log), which freezes the picture, so the launcher keeps software rendering. DXVK 3.2.1 did not change that with driver 580.178.04. Software rendering drops frames whenever text fades in over a video. Earlier versions of the launcher set `DisableHardwareAcceleration=1` under `HKCU\Software\Microsoft\Office\16.0\PowerPoint\SlideShow`. The launcher removes that value once on the next launch and leaves later changes alone. Without the rebuilt files it still falls back to software rendering.

Test by advancing from the preceding slide with Presenter View enabled. Check for actual motion on the audience screen and a stable preview and notes on the presenter screen. The preview may display a still while the audience sees the video. A running playback timer alone does not confirm visible motion.

For comparison, fully exit PowerPoint and run `MS365_PPT_VIDEO=0 ./ms365 run powerpoint` to skip the PowerPoint-specific video handling and first-run configuration. The other Wine fixes stay active. This preserves existing settings. To choose software rendering yourself, use PowerPoint's advanced display options or run `./ms365 exec reg add 'HKCU\Software\Microsoft\Office\16.0\PowerPoint\SlideShow' /v DisableHardwareAcceleration /t REG_DWORD /d 1 /f` with PowerPoint closed.

### OneNote rendering

A blank OneNote window with only the search field visible can occur when Wine fails to initialize Direct2D effects. The OneNote build adds Wine's Atlas, Tile and 3D Transform registrations, supports clearing effect inputs, and handles blend nodes that need no draw information. These registrations do not implement every Direct2D operation.

The launcher selects the patched built-in Direct2D library for OneNote and keeps the existing native override for other Office apps. On Wayland, the patched compositor integration keeps notebook and page lists above the background. On X11 the lists or page can still appear black. Native Wayland may behave differently when minimizing or restoring a window.

The full `./setup.sh wayland` step includes the fix. On an existing installation with a prepared Wine build tree, close Office and run `./setup.sh onenote` to rebuild only this component. The build verifies the pinned [Wine sources](https://github.com/wine-mirror/wine/tree/2ec53b8025b1e2575fa0a7e48c5e5626eedff337/dlls/d2d1) against `patches/d2d1-onenote.sha256`, applies the compatibility patch in a temporary directory, and preserves the original library as `d2d1.dll.orig`.

To compare launch modes, exit OneNote completely between runs. Use `MS365_WAYLAND=0 ./ms365 run onenote` to keep the Direct2D fix on XWayland. Use `MS365_ONENOTE_FIX=0 ./ms365 run onenote` to select the previous graphics settings. Verify the ribbon, both lists and page contents after opening a notebook and resizing the window.

### OneNote search and startup crashes

The notebook indexer can crash shortly after opening a notebook when Wine cannot activate [Windows.Data.Text.WordsSegmenter](https://learn.microsoft.com/en-us/uwp/api/windows.data.text.wordssegmenter). The local `ms365text.dll` provides word boundaries and UTF-16 offsets in memory. It keeps indexing enabled. It uses basic Unicode character classes for all languages, so dictionary segmentation, alternate forms and some punctuation can differ from Windows.

`./setup.sh all` builds the DLL. The first OneNote launch installs it in the Office prefix and registers the WinRT class for that prefix. Other apps in this prefix can also request the class. To upgrade an existing installation, close OneNote and run the following commands.

```sh
./setup.sh text
./ms365 test-text
./ms365 run onenote
```

The integration test refreshes the registration, activates the class through Wine and checks synthetic text, including German words, combining accents and UTF-16 offsets after an emoji. It does not open a notebook. Check notebook sync and try a search after the index has had time to build.

### Scripting an open Outlook session

Start Outlook and wait for the mailbox window. The check reads the version, verifies access to the default Inbox collection and checks the active Explorer. It does not open individual messages.

```sh
./ms365 outlook-check
./ms365 outlook-script /path/to/example.vbs
```

The launcher runs a trusted local VBScript under 64-bit CScript in this Office prefix. It converts the script path to a Wine path and passes additional arguments unchanged. Supply Windows paths for any file arguments. Scripts have the permissions of your Office session, including permission to change or send mail.

This example reads the unread count and brings the existing window to the front.

```vbscript
Option Explicit
Dim ol, inbox
Set ol = GetObject(, "Outlook.Application")
Set inbox = ol.GetNamespace("MAPI").GetDefaultFolder(6)
WScript.Echo inbox.UnReadItemCount
ol.ActiveExplorer.Activate
```

Use `GetObject` with the first argument omitted to attach to the running application. Error 429 can occur during startup before Outlook registers with COM. Wait for the mailbox and retry. A fallback to `CreateObject` can trigger a competing Click-to-Run launch and error `0x5-0x0`.

For an existing prepared Wine build tree, run `./setup.sh automation` to rebuild both modules. This adds the missing VBScript overload (error 445) and propagates OLE directory read errors so a failed lookup cannot keep following stale entries. The build tests directory reads with a simulated I/O failure. Restart Outlook after updating OLE32.

Run `./setup.sh office-api` to rebuild three more Wine libraries from the same tree. `./setup.sh wayland` includes this step.

- Outlook labels a button in the contact window for screen readers. Wine answered “not implemented”, so Outlook closed every new contact and every opened `.vcf` file with that error. The patched `oleacc` accepts the label. Screen readers still cannot read it through Wine.
- Click-to-Run asks Windows whether Outlook is registered for its file types and links. Wine did not implement the question, so Office repaired itself at every Outlook start, removing and rewriting all its registrations. The patched `shell32` compares the registered types with the current defaults. A type without another choice counts as Outlook's own. Office still repairs itself if you assign one of Outlook's file types to another Windows program.
- Wine looked for printers once, when the first program in the prefix started. A network printer that showed up later was missing until every Office app had been closed, and Outlook reported “no printers installed”. The patched `winspool.drv` looks again when an app lists its printers, at most every 10 seconds while there are none and once a minute otherwise. It also restores a printer that Wine knows but the user's own list lacks.

Restart Office after updating these libraries.

### Outlook startup and exit diagnostics

The launcher joins a running Wine server even while Office is still starting. It coalesces repeated plain Outlook launches for up to 60 seconds while waiting for the first process. Once Outlook is running, the repaint helper activates the existing window directly. This avoids starting another Click-to-Run process while Office has the package locked, which can produce error `0x5-0x0`. Installations without the helper fall back to Outlook's `/recycle` switch. Files and explicit options are passed through separately. Starting another app never issues a prefix-wide stop.

After a remote desktop reconnect, Wine can still report Outlook as visible while the entire window lies outside the current monitors. Running `./ms365 run outlook` again brings the existing window and its active modal dialog back onto a monitor. The background helper also checks the mail window during its regular probes. It waits for the window and work area to stay stable for at least 1.5 seconds before moving a fully off-screen window without taking focus. Minimized windows and windows that still overlap a monitor are left alone by the background check.

The repaint helper reports the Windows process exit code when it observes Outlook exit. For desktop launches, check `journalctl --user -b -g 'Outlook exit status:'`. A launcher exit status from systemd can describe a later shutdown of the Wine server. It does not establish why the Outlook window disappeared. If the helper is disabled or the entire prefix is terminated, the Windows exit code may be unavailable.

If the log shows `XI_BadDevice` during `X_GetDeviceButtonMapping` just before an exit with code 1, an XInput device may have disappeared while Wine was reading its button map. The X11 driver patch handles that error during open, query and close, drops the stale mapping and retries on a new input event. Other X11 errors still follow Wine's normal error handling. Restart each affected app after installing the rebuilt driver.

The WinHTTP patch guards reads after a connection has been released and avoids reading past a completed chunked response. After rebuilding Wine, run `./setup.sh test-http` to exercise request reuse, partial reads, long headers and repeated end-of-file reads against a local test server. This test does not connect to Exchange.

### Outlook contacts and Teams Companion

With Teams Companion installed as the Linux handler for `msteams:`, run `./setup.sh chat`. This builds and tests a link handler and installs it only in the Office prefix. Existing protocol associations are preserved. Restart Outlook after saving your work if it has cached the old associations.

The handler translates single-recipient `ms-sfb://chat?id=`, `sip:` and `im:` links into a [Teams chat link](https://learn.microsoft.com/en-us/microsoftteams/platform/concepts/build-and-test/deep-link-teams). It passes the selected address to Teams Companion via Wine's browser bridge. It rejects message parameters and recipient lists. Opening the link does not send a message. Explicit `ms-sfb://call?id=` links open a Teams call using the selected address. No system telephone handler is changed. The `msteams:` protocol itself is forwarded to the Linux handler, including meeting links. This works when Outlook emits a link. Some native Office controls require a separate [Windows IM provider](https://learn.microsoft.com/en-us/office/client-developer/shared/integrating-im-applications-with-office).

The same setup enables a small helper for Outlook's compact NetUI contact card. A purple **T** replaces a disabled German or English chat control. The phone button opens a Teams audio call for the same recipient. It uses a disabled call slot or available space after the last action. If the helper cannot identify the controls it places **Teams Chat** and **Teams Call** beside the card. Enabled Outlook controls remain available. Only a click reads the visible detail fields to find a single address. Missing or ambiguous addresses cancel the action. The helper does not save the fields, read mail or use the clipboard. It exits with Outlook. Disable it for one launch with `MS365_OUTLOOK_CHAT=0 ./ms365 run outlook`.

To disable the helper for subsequent launches, remove `data/prefix/.ms365-chat`. To remove the registrations, run `./ms365 exec "$PWD/data/prefix/pfx/drive_c/windows/system32/ms365-chat.exe" --unregister`. This only removes keys with the matching title and open command.

For an alternative to waiting for the expanded profile card, enable the [classic contact dialog](https://robert365.com/article/732) on double-click. The small hover card remains available. Check the existing value first and preserve any previous preference. When the setting was previously absent, remove it with the last command to restore the default.

```bash
key='HKCU\Software\Microsoft\Office\16.0\Common\ContactCard'
./ms365 exec reg query "$key" /v TurnOnLegacyGALDialog
./ms365 exec reg add "$key" /v TurnOnLegacyGALDialog /t REG_DWORD /d 1 /f
# Undo only
./ms365 exec reg delete "$key" /v TurnOnLegacyGALDialog /f
```

### Teams meetings from Outlook

Microsoft's Teams add-in for Outlook needs the Windows Teams client, so new meetings have no Teams button here. With a Linux Teams app registered for `msteams:` links, such as Teams Companion, run `./setup.sh teams` and restart Outlook. The appointment window then shows **Teams meeting** (**Teams-Besprechung**).

1. Fill in the meeting in Outlook and click the button. Teams opens its form for a new meeting with subject, time, attendees and text.
2. Check the form and send it from Teams. Teams creates the join link, and the meeting appears in the Outlook calendar after the next sync.
3. Close the Outlook draft without sending it. Otherwise the attendees get two invitations.

The button sends nothing itself and stores nothing. It uses the [new meeting link](https://learn.microsoft.com/en-us/microsoftteams/platform/concepts/build-and-test/deep-link-workflow) documented by Microsoft, which has no parameters for a location or a recurrence. Outlook names these, unresolved attendees and texts that are too long, so you can add them in Teams.

`tools/outlook-teams.c` is a small COM add-in that runs inside Outlook and reads only the open appointment, only after a click. Its class is registered for the whole prefix, because Wine does not find per-user classes through `HKEY_CLASSES_ROOT`. `./setup.sh undo-teams` removes it.

### Outlook rendering

Two Wine patches fix how Outlook's windows reach an X11 screen, including XWayland:

- Outlook draws the message list header, folder pane, calendar preview and other controls through Vulkan into hidden windows, and Wine copies the result to the visible window. Wine copied right after queuing a frame, often before the driver had delivered it. A control that draws a single frame after a restore then stayed black. `win32u-offscreen-present-wait.patch` waits up to 100 ms for the frame. If a driver never confirms frames, Wine stops waiting for that surface after a few attempts.
- A maximized Outlook window extends 4 pixels past each screen edge and carries a window region. Wine sized the X11 window without that border but still drew with it, so the contents moved by 4 pixels, with a stale frame at the top left and a cut-off status bar. `wine-maximized-region.patch` uses the same rectangle for both.

On an existing build, run `./setup.sh display` and restart all Office apps. New builds include both patches in `./setup.sh wayland`. The repaint helper described below handles artifacts with other causes, such as controls that Outlook itself draws black.

Wine Direct2D compiles the same six shaders each time it creates a device. The Outlook launcher enables a process-local cache in the patched D3DCompiler 47. It checks the source bytes and compilation parameters, returns independent copies and writes nothing to disk. Run `./setup.sh test-shaders` to verify cache hits and compare device creation times. To disable reuse, fully exit Outlook and run `MS365_OUTLOOK_SHADER_CACHE=0 ./ms365 run outlook`.

With the mail list visible, `./ms365 redraw benchmark` requests ten synchronous repaints and reports the median and range. Keep the same message, pane layout and window size when comparing runs. The measurement includes the window's response to a follow-up message. It does not time server access or frame delivery over RDP.

A separate helper checks for black areas in the message list header, folder pane, app rail, attachment strip, meeting preview and ribbon every 750 ms. After a window opens or is restored, the helper checks the mail list window at approximately 300, 650 and 1000 ms, and separate message windows at 100, 450 and 800 ms. Each window has its own schedule and retry limit. Opening or restoring another window leaves the earlier checks in place. The helper skips hidden views that Outlook keeps after switching between reading and replying. Selecting a message or focusing a child control does not trigger a full repaint.

A black ribbon in a separate read window can trigger a full repaint. Draft windows get a targeted ribbon repair even while focus is in the address fields. If the Send button also appears black, the helper refreshes the header controls and requests a 2 × 2 pixel repaint in the editor. It never presses the button.

For meeting invitations, Outlook can draw the calendar preview (`DayViewWnd`) as a black area first and sometimes never follows up, most often when the invitation opens in its own window. The helper checks for solid black rectangles every 40 ms for the first 1.6 seconds after the preview appears, then returns to the regular schedule. It tries up to five times with growing pauses, because the calendar may still be loading. Affected previews need a background erase as well as a repaint. The helper limits both operations to the preview inside the message dialog. It leaves the main calendar alone. In the dark theme the scrollbar next to the message text can stay white after a message opens. The helper repaints it.

The reading pane can show repeated bands during rapid scroll reversals. The helper samples the Word view's scrollbar position every 80 ms with a bounded wait. A position change requests a repaint of the message body only. A new view, changed scrollbar range or changed page size establishes a new baseline. This workaround can still leave a brief artifact between samples. It does not inspect the body pixels or install an input hook.

With XWayland, the text in an Outlook reply can lag behind the caret until its next blink. While Outlook is in front, the helper checks the focused caret every 20 ms. Behind other windows it pauses this check and slows the scroll check, unless the pointer is over the message. Once movement settles, it requests a single 2 × 2 pixel repaint at the caret to present the latest frame. This applies to inline replies and pop-out drafts with a visible Send button. The helper skips scroll repairs for drafts and does not record input. A stationary caret triggers no paint requests.

A pop-out draft may flicker while the recipient field has focus. Before attempting paint repairs, the helper checks the Word editor and its parent twelve times at 20 ms intervals. If both need a full repaint in at least four samples at a stable size, it asks Outlook to lay out the contents one pixel narrower and then at the current width. The desktop window stays in place. A resize cancels the check, and each draft has a 15-second cooldown after a layout correction. Hiding the draft clears its cooldown so a new message can reuse the same window immediately. The helper also checks again if a later probe finds a fully invalidated draft surface. Other focused Word views retain the slower check for three consecutive full invalidations.

Some controls ignore ordinary paint requests. The helper posts hover and leave messages to a fully black attachment strip or a persistently black header or side control when the pointer is outside it and neither main mouse button is down. It never clicks, moves the pointer, reads message text or saves pixels. After two consecutive repair attempts it pauses checks on that control for 15 seconds or until the next restore.

Run `./ms365 redraw check` for a single inspection with repair counts or `./ms365 redraw` for a manual repaint of visible Outlook windows. Rebuild with `./setup.sh redraw` and test synthetic controls with `./setup.sh test-redraw`. To disable automatic repairs, fully exit Outlook and start it with `MS365_OUTLOOK_REDRAW=0 ./ms365 run outlook`.

### Outlook PDF attachments

Run `./setup.sh pdf` after the Wine build and restart Outlook. This optional setup uses the existing SDK to generate and register COM proxies for `IHandlerActivationHost` and `IHandlerInfo` in the Office prefix. Without them Outlook can fail after confirming **Open**, before launching the file handler. Setup tests a callback between two COM apartments, including propagation of a refusal. Outlook's attachment prompt stays enabled.

The same command configures WineBrowser and declines to overwrite another custom browser or proxy registration. It requires a short checkout path without commas or whitespace. Run `./setup.sh undo-pdf` before moving the checkout or to remove this integration.

To start Outlook's attachment save dialog in your Linux home directory, run `./setup.sh outlook-home`. It verifies that the prefix maps `X:` to your home directory and sets Outlook's per-user `Options\DefaultPath`. It leaves the Wine Documents directory and other apps unchanged.

Outlook PDF attachments open in a new window of the native Microsoft Edge installation (`/usr/bin/microsoft-edge-stable`). Other links continue through the runtime's `xdg-open`. The desktop's default browser and PDF association stay unchanged. This integration does not add an in-pane preview handler.

Outlook may delete the source file when the message closes. The same-user helper verifies the cache location, ownership, file type and PDF signature, then creates a read-only copy in a unique private directory under `$XDG_RUNTIME_DIR/ms365-outlook-pdf`. The helper removes copies older than one hour at startup and once per minute while active. If Outlook exits earlier, cleanup occurs on the next launch or when Linux removes the runtime directory. Use **Save As** for a permanent copy.

### Local Office registrations

Some Outlook features on Wine need additional Office COM registrations. If you have an authorized Click-to-Run CLSID export from a matching installation, review it locally and run the converter after installation.

```sh
python3 tools/c2r-classes.py /private/path/clsid.reg data/prefix/pfx office-classes.reg
```

The launcher imports the optional result on the next start. Keep both files private. Local extensions under `local/` are optional and execute as your user. Review them before use.

## Backup and recovery

Save open documents and close all Office applications. Run maintenance as the desktop user on the host so the process check can see Wine. The launcher and maintenance tools also coordinate with a directory lock.

```sh
./ms365 backup
./ms365 backups
./ms365 rollback BACKUP_ID --yes
./ms365 repair
```

Each backup copies `data/prefix` under `backups/`, using copy-on-write where supported. The snapshot can contain private mail, settings and sign-in state. Treat it as sensitive. The runner, local extensions, external documents and files reached through symbolic links are outside the snapshot. Keep separate backups of those files as needed.

Rollback requires matching version pins, saves the current profile, then swaps directories atomically on Linux. Repair creates a backup and reruns the installer's post-install steps. Neither operation updates the runner. Backups remain on disk until you remove them.

## Test an upgrade

```sh
./ms365 testing init
cd testing
./setup.sh all
./setup.sh wayland
./ms365 install
./ms365 doctor
```

Testing starts from the last clean commit with its own runner and prefix. It has no production profile or local extensions. Desktop integration is disabled. To evaluate another Office build, append `--office-version 16.0.20625.20206` to the init command with the desired build number. Existing testing directories are preserved.

Before adopting an upgrade, open two apps together, drag a maximized window, release it during resize, reconnect at a different resolution and switch Outlook folders and ribbon tabs. Keep the existing installation until these checks pass. Promotion is manual.

## Maintaining the sources

- `versions.env` pins the Office build, GE-Proton, umu, Zig, the upstream installer and the Wine sources for OneNote. Update `downloads.sha256` alongside the four cached archives. Use a fresh checkout for runner changes. Check the Wine build tag and revalidate all patches.
- `./setup.sh upstream` fetches the pinned revision of [office365_flake](https://github.com/Tombert/office365_flake). Existing changes are preserved. Direct2D comes from the Fedora 45 Wine package. Fedora packages, Office downloads and the Steam runtime may change independently.
- `./ms365 test` runs offline shell checks, a monitor layout check and maintenance tests with disposable data. `./ms365 doctor` verifies local prerequisites and expected files. It does not open Office.
- Git ignores new files by default. Review each new source before adding an explicit exception to `.gitignore`. Never force-add a prefix, a backup, registry exports, logs, binaries or local configuration. Avoid `git clean -fdx` here because it would remove ignored user data.

Wine source files and patches retain their upstream notices. See [LGPL 2.1](LICENSES/LGPL-2.1.txt) and the [Wine project](https://www.winehq.org/). Third-party software remains subject to its own licensing terms.
