# Outlook and Teams

[← Back to the README](../README.md)

## Outlook contacts and Teams Companion

With a Linux Teams app registered for `msteams:` links, such as Teams Companion, run `./setup.sh chat`. This builds and tests a link handler and installs it only in the Office prefix. Existing protocol associations are preserved. After an update from an older version run it again: Wine did not show the earlier associations to Office, so **Join** in a Teams meeting opened the browser. Also run `./setup.sh redraw` after an update, because it rebuilds the repaint helper that works with the launcher. Restart Outlook after saving your work if it has cached the old associations.

The handler translates single-recipient `ms-sfb://chat?id=`, `sip:` and `im:` links into a [Teams chat link](https://learn.microsoft.com/en-us/microsoftteams/platform/concepts/build-and-test/deep-link-teams). It passes the selected address to the Teams app via Wine's browser bridge. It rejects message parameters and recipient lists. Opening the link does not send a message. Explicit `ms-sfb://call?id=` links open a Teams call using the selected address. No system telephone handler is changed. The `msteams:` protocol itself is forwarded to the Linux handler, including meeting links. This works when Outlook emits a link. Some native Office controls require a separate [Windows IM provider](https://learn.microsoft.com/en-us/office/client-developer/shared/integrating-im-applications-with-office).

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

## Teams meetings from Outlook

`./setup.sh teams` installs Microsoft's own Teams Meeting Add-in, the same one that Windows uses. The appointment window then has Microsoft's **Teams Meeting** (**Teams-Besprechung**) button. Sign in to Outlook with your work account first, close all Office apps and have `7z` installed. The Teams app itself is not needed.

The setup makes these changes in the Office prefix:

- It downloads .NET Framework 4.8 and 4.0 (120 MB) and the Teams package (310 MB) from Microsoft and keeps only the add-in from the latter. .NET stays installed after `./setup.sh undo-teams`. Back up the prefix first if you want to go back completely.
- On Windows the Teams app tells the add-in who is signed in. Here `tools/outlook-teams.py` writes that file from the work account Office already uses. It copies the account's identifiers, no passwords or tokens. With several work accounts, name one: `./setup.sh teams name@example.com`.
- The add-in signs in through Microsoft's sign-in library, which on Windows 10 and later expects the Windows account broker. Wine has none. `patches/shim-teams-addin.diff` reports Windows 8.1 to this one library, so that it talks to Microsoft's sign-in service directly. The rules of your organization still apply there. If they refuse the sign-in, the button shows an error.

Good to know:

- The add-in writes the formatted invitation through Word's object model. Outlook only offers that with its VBA component, which `wine-fixes.reg` registers. Without it, the invitation is plain text.
- Private Microsoft accounts can't create meetings with this add-in.
- The Windows Teams app also passes on your organization's settings for the add-in. They are not read here. The add-in uses its defaults, except for two buttons that `tools/outlook-teams.py` turns on: the meeting options and the removal of Teams from a meeting. Both appear when you open a Teams meeting that you organized. The options open in a window of Outlook, or in the browser if WebView2 is missing.
- Run `./setup.sh teams` again after you change the account or update the runner. To get a newer add-in, delete `dl/teams-addin.msi` first.
