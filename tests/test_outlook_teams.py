"""Synthetic account files only."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

source = Path(__file__).resolve().parents[1] / 'tools/outlook-teams.py'
spec = importlib.util.spec_from_file_location('outlook_teams', source)
teams = importlib.util.module_from_spec(spec)
spec.loader.exec_module(teams)


class Settings(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.local = Path(temp.name)
        self.accounts = self.local / 'Microsoft/OneAuth/accounts'
        self.accounts.mkdir(parents=True)
        (self.accounts / 'rf1.tmp').write_bytes(b'\0unfinished')

    def add(self, name, kind='AAD', status='associated'):
        (self.accounts / name).write_text(json.dumps({
            'id': 'id-' + name, 'login_name': name + '@example.invalid', 'realm': 'tenant', 'account_type': kind,
            'association_status': json.dumps({'com.microsoft.Outlook': status})}))

    def written(self):
        return json.loads((self.local / 'Publishers/8wekyb3d8bbwe/TeamsSharedConfig/tma_settings.json').read_text())

    def test_work_account(self):
        self.add('work')
        self.add('private', kind='MSA')
        self.add('old', status='disassociated')
        teams.main(self.local)
        result = self.written()
        self.assertEqual([a['account_upn'] for a in result['primary_user']['accounts']], ['work@example.invalid'])
        flags = result['tma_ecs_settings']['id-work']
        self.assertTrue(flags['enableMeetingAddin'])
        self.assertTrue(flags['meetingaddinEnableNavigateMOToBrowser'])
        self.assertTrue(flags['meetingAddinEnableWebview2MeetingOptions'])
        self.assertNotIn('meetingAddinEnableEmbeddedMeetingOptions', flags)  # Internet Explorer

    def test_choice(self):
        self.add('one')
        self.add('two')
        self.assertRaises(SystemExit, teams.main, self.local)
        teams.main(self.local, 'Two@example.invalid')
        self.assertEqual(self.written()['desktop_config']['userOid'], 'id-two')

    def test_private_account_only(self):
        self.add('private', kind='MSA')
        self.assertRaises(SystemExit, teams.main, self.local)
        self.assertFalse((self.local / 'Publishers').exists())


if __name__ == '__main__':
    unittest.main()
