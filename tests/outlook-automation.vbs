' Read metadata only. Do not select, display or mark a message as read.
Option Explicit
Dim ol, inbox, explorer
On Error Resume Next
Set ol = GetObject(, "Outlook.Application")
If Err.Number <> 0 Then
    WScript.Echo "Cannot attach to Outlook (" & Err.Number & "). Wait for startup or run ./setup.sh automation for error 445."
    WScript.Quit 1
End If
On Error GoTo 0
Set inbox = ol.GetNamespace("MAPI").GetDefaultFolder(6)
Set explorer = ol.ActiveExplorer
If inbox.Items.Count < 0 Or explorer Is Nothing Then WScript.Quit 2
WScript.Echo "Outlook " & ol.Version & " connected. Inbox and active Explorer available."
