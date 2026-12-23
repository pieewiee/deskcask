"""Write the settings file that Microsoft's Teams Meeting Add-in expects from the Windows Teams client.

usage: outlook-teams.py <AppData/Local in the prefix> [e-mail address]

The add-in shows its buttons only if it finds the signed-in Teams user there. This takes the work
account that Office is already signed in with. Only its identifiers are copied. The add-in gets its
access through Microsoft's own sign-in library, and this script reads no passwords or tokens.
"""
import json
import os
from pathlib import Path
import sys


def work_accounts(local):
    found = {}
    for path in (local / 'Microsoft/OneAuth/accounts').glob('*'):
        try:
            account = json.loads(path.read_text('utf-8-sig'))
            status = json.loads(account.get('association_status') or '{}')
        except (OSError, ValueError, AttributeError):
            continue  # Unfinished or foreign file
        if account.get('account_type', '').upper() == 'AAD' and all(
                account.get(key) for key in ('id', 'login_name', 'realm')):
            if 'associated' in (status.get('com.microsoft.Outlook'), status.get('com.microsoft.Office')):
                found[account['id']] = account
    return sorted(found.values(), key=lambda account: account['login_name'].lower())


def settings(account):
    oid, upn, tenant = account['id'], account['login_name'], account['realm']
    users = {'accounts': [{'account_id': oid, 'account_upn': upn, 'account_tenant_id': tenant, 'cloud': 'Public'}]}
    return {
        'default_teams_app': 'T21', 'version': '1.0', 'primary_user': users, 'active_users': users,
        'desktop_config': {'userOid': oid, 'userUpn': upn, 'userTid': tenant, 'isLoggedOut': False},
        # The add-in's built-in defaults apply to everything else. They hide the meeting options and
        # the button that removes Teams from a meeting. The first of these settings shows the options,
        # in the browser if WebView2 is missing. The next three open them in a window of Outlook.
        # Never set meetingAddinEnableEmbeddedMeetingOptions: it uses Internet Explorer.
        'tma_ecs_settings': {oid: {'enableMeetingAddin': True, 'enableSso': True,
                                   'meetingAddinDisableAriaTelemetry': True,
                                   'meetingaddinEnableNavigateMOToBrowser': True,  # Microsoft's spelling
                                   'meetingAddinEnableWebview2MeetingOptions': True,
                                   'meetingAddinEnableRefactoringMeetingOptions': True,
                                   'meetingAddinEnableAuthForEmbeddedMeetingOptions': True,
                                   'meetingAddinEnableRemoveTeamsMeetingButton': True}},
    }


def main(local, address=None):
    accounts = work_accounts(local)
    if address:
        accounts = [a for a in accounts if a['login_name'].lower() == address.lower()]
    if len(accounts) != 1:
        sys.exit('Several work accounts are signed in. Run: ./setup.sh teams name@example.com' if accounts
                 else 'No matching work account found. Sign in to Outlook first.')
    folder = local / 'Publishers/8wekyb3d8bbwe/TeamsSharedConfig'
    folder.mkdir(parents=True, exist_ok=True)
    # 1 selects the current Teams generation.
    for name, data in (('app_switcher_settings.json', {'defaultApp': 1}), ('tma_settings.json', settings(accounts[0]))):
        temp = folder / (name + '.new')
        temp.write_text(json.dumps(data, indent=1), 'utf-8')
        os.replace(temp, folder / name)


if __name__ == '__main__':
    main(Path(sys.argv[1]), *sys.argv[2:3])
