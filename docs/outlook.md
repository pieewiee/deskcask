# Outlook

[← Back to the README](../README.md)

## Outlook notifications

Outlook reports new mail through the Windows notification classes, which Wine lacks. The local `ms365toast.dll` provides them and passes each notification to the desktop with `notify-send`. A click opens the message in its own window. Notifications that are still open close when Outlook exits, and a click no longer works after an hour. The buttons that Outlook offers, such as Delete, are not shown. A notification stays when you read the message elsewhere.

`./setup.sh all` builds the DLL and `./ms365 run outlook` installs it. To upgrade an existing installation, run the following commands and restart Outlook. The test needs Python 3 with `dbus` and `gi` and uses its own session bus.

```sh
./setup.sh toast
./ms365 test-toast
```

## Dragging attachments to Linux programs

Wine takes files from the desktop but does not offer any to it. The `ole32.dll` that Office loads therefore starts a small helper, `tools/office-drag.py`, when an attachment or a message is dragged. It offers the files to the program under the pointer, for example a file manager or a browser. Outlook writes them only when the pointer leaves its windows, below `ms365-drag-*` in the prefix's `Temp` directory. A drag that is not dropped removes them again. Dropped files stay there for a day, because programs may read them later, and the next drag removes them. A message arrives as an `.msg` file. Text that is dragged does not leave Office.

Escape does not cancel such a drag, because KWin takes the key for itself. Release the button over a place that takes no drops instead, such as the ribbon.

To upgrade an existing installation, close Office and run the following commands. The test drags files with a simulated mouse on a hidden desktop. It needs `kwin_wayland` and GTK 4 for Python.

```sh
./setup.sh drag
./ms365 test-drag
```

## Outlook PDF attachments

Run `./setup.sh pdf` after the Wine build and restart Outlook. This optional setup uses the existing SDK to generate and register COM proxies for `IHandlerActivationHost` and `IHandlerInfo` in the Office prefix. Without them Outlook can fail after confirming **Open**, before launching the file handler. Setup tests a callback between two COM apartments, including propagation of a refusal. Outlook's attachment prompt stays enabled.

The same command configures WineBrowser and declines to overwrite another custom browser or proxy registration. It requires a short checkout path without commas or whitespace. Run `./setup.sh undo-pdf` before moving the checkout or to remove this integration. If the path of your home directory changes, run `./setup.sh pdf` again. Wine otherwise skips the helper without a message.

To start Outlook's attachment save dialog in your Linux home directory, run `./setup.sh outlook-home`. It verifies that the prefix maps `X:` to your home directory and sets Outlook's per-user `Options\DefaultPath`. It leaves the Wine Documents directory and other apps unchanged.

Outlook PDF attachments open in a new window of the native Microsoft Edge installation (`/usr/bin/microsoft-edge-stable`). Links to join a Teams meeting, to a call or to a chat go to the desktop's default app for `msteams:`, without the question which app to use. The Teams app has to check them itself. Without such an app they open in the browser. Other links continue through the runtime's `xdg-open`. The desktop's default browser and PDF association stay unchanged. This integration does not add an in-pane preview handler.

Outlook may delete the source file when the message closes. The same-user helper verifies the cache location, ownership, file type and PDF signature, then creates a read-only copy in a unique private directory under `$XDG_RUNTIME_DIR/ms365-outlook-pdf`. The helper removes copies older than one hour at startup and once per minute while active. If Outlook exits earlier, cleanup occurs on the next launch or when Linux removes the runtime directory. Use **Save As** for a permanent copy.

## Scripting an open Outlook session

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

Run `./setup.sh office-api` to rebuild four more Wine libraries from the same tree. `./setup.sh wayland` includes this step.

- Outlook labels a button in the contact window for screen readers. Wine answered “not implemented”, so Outlook closed every new contact and every opened `.vcf` file with that error. The patched `oleacc` accepts the label. Screen readers still cannot read it through Wine.
- Click-to-Run asks Windows whether Outlook is registered for its file types and links. Wine did not implement the question, so Office repaired itself at every Outlook start, removing and rewriting all its registrations. The patched `shell32` compares the registered types with the current defaults. A type without another choice counts as Outlook's own. Office still repairs itself if you assign one of Outlook's file types to another Windows program.
- Wine looked for printers once, when the first program in the prefix started. A network printer that showed up later was missing until every Office app had been closed, and Outlook reported “no printers installed”. The patched `winspool.drv` looks again when an app lists its printers, at most every 10 seconds while there are none and once a minute otherwise. It also restores a printer that Wine knows but the user's own list lacks.
- Outlook sometimes ended itself a few seconds after its start, with exception `0x1e044000`. It asks `ldap_init` for the default server with an empty name. Wine built the address from uninitialized memory then, and when that failed, it returned neither a connection nor an error. Office does not expect that. The patched `wldap32` uses `localhost`, as Wine does without a name, and reports an error code when it fails.

Restart Office after updating these libraries.

## Outlook startup and exit diagnostics

The launcher joins a running Wine server even while Office is still starting. It coalesces repeated plain Outlook launches until the first process exists, for at most ten minutes. Once Outlook is running, the repaint helper activates the existing window directly. If Outlook does not respond for ten seconds, a dialog offers to end and restart it. This needs `kdialog`. If Outlook is just closing, the helper waits up to a minute, and the launcher starts it again once it has ended. About 30 seconds after the last app has closed, the launcher ends Click-to-Run's App-V notifier, which would otherwise keep the Wine session open. This avoids starting another Click-to-Run process while Office has the package locked, which can produce error `0x5-0x0`. Installations without the helper fall back to Outlook's `/recycle` switch. Files and explicit options are passed through separately. Starting another app never issues a prefix-wide stop.

After a remote desktop reconnect, Wine can still report Outlook as visible while the entire window lies outside the current monitors. Running `./ms365 run outlook` again brings the existing window and its active modal dialog back onto a monitor. The background helper also checks the mail window during its regular probes. It waits for the window and work area to stay stable for at least 1.5 seconds before moving a fully off-screen window without taking focus. Minimized windows and windows that still overlap a monitor are left alone by the background check.

Office takes away all permissions of its file `ClickToRunPackageLocker` while it runs. Windows programs still get at it, but under Wine the Linux permissions count. Word, Excel and PowerPoint then stopped with `0x5` when Outlook started them for an attachment. The launcher makes the file accessible again within a twentieth of a second while Office runs. Two apps that start at the same moment could still get in each other's way, so the launcher holds back the second one until the first has got past this file. That usually takes a few seconds, and a minute at most. Attachments still open in Protected View where Office asks for it.

When Outlook exits, the repaint helper reports the Windows process exit code and how often it repaired which part of the window. The launcher adds both to `data/logs/outlook-exit.log`, with Wine's `wine client error` lines from the journal. The log contains no mail data. `0x80000101` means that Outlook was aborted, for example from the “not responding” dialog. A launcher exit status from systemd can describe a later shutdown of the Wine server. It does not establish why the Outlook window disappeared. If the helper is disabled or the entire prefix is terminated, the Windows exit code may be unavailable.

If the log shows `XI_BadDevice` during `X_GetDeviceButtonMapping` just before an exit with code 1, an XInput device may have disappeared while Wine was reading its button map. The X11 driver patch handles that error during open, query and close, drops the stale mapping and retries on a new input event. Other X11 errors still follow Wine's normal error handling. Restart each affected app after installing the rebuilt driver.

The WinHTTP patch guards reads after a connection has been released and avoids reading past a completed chunked response. After rebuilding Wine, run `./setup.sh test-http` to exercise request reuse, partial reads, long headers and repeated end-of-file reads against a local test server. This test does not connect to Exchange.

## Outlook rendering

Three Wine patches fix how Office windows reach an X11 screen, including XWayland:

- Outlook draws the message list header, folder pane, calendar preview and other controls through Vulkan into hidden windows, and Wine copies the result to the visible window. Wine copied right after queuing a frame, often before the driver had delivered it. A control that draws a single frame after a restore then stayed black. `win32u-offscreen-present-wait.patch` waits up to 100 ms for the frame. If a driver never confirms frames, Wine stops waiting for that surface after a few attempts.
- A maximized Outlook window extends 4 pixels past each screen edge and carries a window region. Wine sized the X11 window without that border but still drew with it, so the contents moved by 4 pixels, with a stale frame at the top left and a cut-off status bar. `wine-maximized-region.patch` uses the same rectangle for both.
- Some controls, such as the Name Box next to Excel's formula bar, draw straight to the screen. After a window was resized, Wine painted its new, still white window image over them, and nothing asked them to draw again. The Name Box stayed white until the next repaint. `win32u-clip-before-shape.patch` tells Wine to leave these controls out before it first paints the new image.

On an existing build, run `./setup.sh display` and restart all Office apps. New builds include all three patches in `./setup.sh wayland`. The repaint helper described below handles artifacts with other causes, such as controls that Outlook itself draws black.

Wine Direct2D compiles the same six shaders each time it creates a device. The Outlook launcher enables a process-local cache in the patched D3DCompiler 47. It checks the source bytes and compilation parameters, returns independent copies and writes nothing to disk. Run `./setup.sh test-shaders` to verify cache hits and compare device creation times. To disable reuse, fully exit Outlook and run `MS365_OUTLOOK_SHADER_CACHE=0 ./ms365 run outlook`.

With the mail list visible, `./ms365 redraw benchmark` requests ten synchronous repaints and reports the median and range. Keep the same message, pane layout and window size when comparing runs. The measurement includes the window's response to a follow-up message. It does not time server access or frame delivery over RDP.

A separate helper checks for black areas in the message list header, folder pane, app rail, attachment strip, meeting preview and ribbon every 750 ms. After a window opens or is restored, the helper checks the mail list window at approximately 300, 650 and 1000 ms, and separate message windows at 100, 450 and 800 ms. Each window has its own schedule and retry limit. Opening or restoring another window leaves the earlier checks in place. The helper skips hidden views that Outlook keeps after switching between reading and replying. Selecting a message or focusing a child control does not trigger a full repaint.

A black ribbon in a separate read window can trigger a full repaint. Draft windows get a targeted ribbon repair even while focus is in the address fields. If the Send button also appears black, the helper refreshes the header controls and requests a 2 × 2 pixel repaint in the editor. It never presses the button.

For meeting invitations, Outlook can draw the calendar preview (`DayViewWnd`) as a black area first and sometimes never follows up, most often when the invitation opens in its own window. The helper checks for solid black rectangles every 40 ms for the first 1.6 seconds after the preview appears, then returns to the regular schedule. It tries up to five times with growing pauses, because the calendar may still be loading. Affected previews need a background erase as well as a repaint. The helper limits both operations to the preview inside the message dialog. It leaves the main calendar alone. In the dark theme the scrollbar next to the message text can stay white after a message opens. The helper repaints it.

The reading pane can show repeated bands during rapid scroll reversals. The helper samples the Word view's scrollbar position every 80 ms with a bounded wait. A position change requests a repaint of the message body only. A new view, changed scrollbar range or changed page size establishes a new baseline. This workaround can still leave a brief artifact between samples. It does not inspect the body pixels or install an input hook.

With XWayland, the text in an Outlook reply can lag behind the caret until its next blink. While Outlook is in front, the helper checks the focused caret every 20 ms. Behind other windows it pauses this check and slows the scroll check, unless the pointer is over the message. Once movement settles, it requests a single 2 × 2 pixel repaint at the caret to present the latest frame. This applies to inline replies and pop-out drafts with a visible Send button. The helper skips scroll repairs for drafts and does not record input. A stationary caret triggers no paint requests.

A pop-out draft may flicker while the recipient field has focus. Before attempting paint repairs, the helper checks the Word editor and its parent twelve times at 20 ms intervals. If both need a full repaint in at least four samples at a stable size, it asks Outlook to lay out the contents one pixel narrower and then at the current width. The desktop window stays in place. A resize cancels the check, and each draft has a 15-second cooldown after a layout correction. Hiding the draft clears its cooldown so a new message can reuse the same window immediately. The helper also checks again if a later probe finds a fully invalidated draft surface. Other focused Word views retain the slower check for three consecutive full invalidations.

Windows tells every program when a monitor is added, removed or resized. Wine does not if the change comes from the Linux desktop. The Microsoft GDI+ library inside Outlook then keeps the old screen size and fills nothing beyond it. In the dark theme, borders and buttons stay white there, for example after docking a laptop, and repainting does not help. The helper compares the monitor layout every 750 ms. Once a new layout has settled, it sends Outlook the missing `WM_DISPLAYCHANGE` message and repaints the open mail, calendar and item windows once. It leaves out the message text, because a full repaint can stall the editor. It also sends the message once when it starts. Word, Excel and PowerPoint do not get this message, so restart them if they show the same problem.

Some controls ignore ordinary paint requests. The helper posts hover and leave messages to a fully black attachment strip or a persistently black header or side control when the pointer is outside it and neither main mouse button is down. It never clicks, moves the pointer, reads message text or saves pixels. After two consecutive repair attempts it pauses checks on that control for 15 seconds or until the next restore.

Run `./ms365 redraw check` for a single inspection with repair counts or `./ms365 redraw` for a manual repaint of visible Outlook windows. Rebuild with `./setup.sh redraw` and test synthetic controls with `./setup.sh test-redraw`. To disable automatic repairs, fully exit Outlook and start it with `MS365_OUTLOOK_REDRAW=0 ./ms365 run outlook`.

## Local Office registrations

Some Outlook features on Wine need additional Office COM registrations. If you have an authorized Click-to-Run CLSID export from a matching installation, review it locally and run the converter after installation.

```sh
python3 tools/c2r-classes.py /private/path/clsid.reg data/prefix/pfx office-classes.reg
```

The launcher imports the optional result on the next start. Keep both files private. Local extensions under `local/` are optional and execute as your user. Review them before use.
