"""No viewers, shared mail folders or network services required."""
import importlib.util
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

source = Path(__file__).resolve().parents[1] / 'tools/outlook-pdf.py'
spec = importlib.util.spec_from_file_location('outlook_pdf', source)
pdf = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pdf)


class Attachment(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.cache = self.root / 'Content.Outlook'
        self.folder = self.cache / 'test'
        self.folder.mkdir(parents=True)
        self.file = self.folder / 'Grüße (1) #1.PDF'
        self.file.write_bytes(b'%PDF-1.4\n')

    def test_scoped_pdf(self):
        self.assertEqual(pdf.attachment(self.file.as_uri(), self.cache), self.file)
        self.file.write_bytes(b'Not a PDF')
        self.assertIsNone(pdf.attachment(self.file.as_uri(), self.cache))

    def test_scope_and_links(self):
        outside = self.root / 'other.pdf'
        outside.write_bytes(b'%PDF-1.4\n')
        link = self.folder / 'symlink.pdf'
        link.symlink_to(outside)
        (self.cache / 'alias').symlink_to(self.folder)
        for uri in (link.as_uri(), outside.as_uri(), (self.cache/'alias'/self.file.name).as_uri(),
                    self.file.as_uri()+'?arg=1', self.file.as_uri()+'#test',
                    self.folder.as_uri()+'/%2E%2E/test/'+self.file.name,
                    'file://server/path/other.pdf', 'file:///path/%00.pdf', 'https://example.invalid/test.pdf'):
            self.assertIsNone(pdf.attachment(uri, self.cache))

    def test_preserve_default_opener(self):
        with patch.object(pdf, 'SOCKET', self.root/'missing.sock'), patch.object(os, 'execlp') as launch:
            # Teams links and attachments fall back to the runtime's opener without the helper.
            for uri in ('msteams://teams.microsoft.com/l/chat/0/0?users=a%40example.invalid',
                        'https://example.invalid/anything', self.file.as_uri()):
                pdf.forward(uri)
                launch.assert_called_with('xdg-open', 'xdg-open', uri)

    def test_forward_encoded_attachment(self):
        original = self.file.as_uri()
        for uri in (original.replace('.PDF', '%2EPD%46'),
                    original.replace('Content.Outlook', 'Content%2EOutlook'),
                    original.replace('file:', 'FILE:')):
            with self.subTest(uri=uri), patch('socket.socket') as sock, patch.object(os, 'execlp') as launch:
                self.assertEqual(pdf.attachment(uri, self.cache), self.file)
                client = sock.return_value.__enter__.return_value
                client.recv.return_value = b'1'
                pdf.forward(uri)
                client.sendall.assert_called_once_with(os.fsencode(uri))
                launch.assert_not_called()

    def test_skip_non_attachments_without_contacting_broker(self):
        with patch('socket.socket') as sock, patch.object(os, 'execlp') as launch:
            for uri in (self.file.as_uri().replace('.PDF', '%252Epdf'),
                        self.file.as_uri() + '?value=.pdf', self.file.as_uri() + '#x.pdf',
                        'file://server/Content.Outlook/test/a.pdf', 'file:///Content.Outlook/test/%FF.pdf',
                        'file:///OtherContent.Outlook/test/a.pdf'):
                pdf.forward(uri)
                launch.assert_called_with('xdg-open', 'xdg-open', uri)
            sock.assert_not_called()

    def test_teams_links(self):
        join = '/l/meetup-join/19%3ameeting_x%40thread.v2/0?context=%7b%22Tid%22%3a%22y%22%7d&anon=true'
        default = 'msteams://teams.microsoft.com'
        for uri, expected in (
                ('https://teams.microsoft.com' + join, default + join),
                ('msteams:' + join, default + join),
                ('msteams:/meet/123?p=abc', default + '/meet/123?p=abc'),
                ('msteams:https://teams.microsoft.com/meet/123?p=abc&OR=x', default + '/meet/123?p=abc&OR=x'),
                ('https://teams.live.com/meet/9', 'msteams://teams.live.com/meet/9'),
                ('HTTPS://Teams.Cloud.Microsoft/l/chat/0/0?users=a%40b.invalid',
                 'msteams://teams.cloud.microsoft/l/chat/0/0?users=a%40b.invalid'),
                ('msteams:/l/call/0/0?x={"a b"}', default + '/l/call/0/0?x=%7B%22a%20b%22%7D')):
            self.assertEqual(pdf.teams_link(uri), expected)
        for uri in ('https://teams.microsoft.com/meetingOptions/?threadId=x', 'https://teams.microsoft.com/',
                    'https://teams.microsoft.com.example.invalid' + join, 'http://teams.microsoft.com' + join,
                    'https://user@teams.microsoft.com' + join, 'https://teams.microsoft.com:8443' + join,
                    'https://example.invalid/?u=https://teams.microsoft.com' + join, 'msteams://example.invalid' + join,
                    'msteams:/l/app/1', 'msteams:https://example.invalid/meet/1', '--help', '', 'msteams:/meet/' + 'x' * 9000):
            self.assertIsNone(pdf.teams_link(uri))

    def test_teams_links_use_the_desktop_default(self):
        with patch('socket.socket') as sock, patch.object(os, 'execlp') as launch:
            client = sock.return_value.__enter__.return_value
            client.recv.return_value = b'1'
            pdf.forward('msteams:/meet/1')
            client.sendall.assert_called_once_with(b'msteams:/meet/1')
            launch.assert_not_called()
        with patch('subprocess.run') as query, patch('subprocess.Popen') as popen, patch('threading.Thread'):
            query.return_value.stdout = b'\n'
            self.assertEqual(pdf.launch_teams('msteams://teams.microsoft.com/meet/1'), b'0')
            popen.assert_not_called()
            query.return_value.stdout = b'teams.desktop\n'
            self.assertEqual(pdf.launch_teams('msteams://teams.microsoft.com/meet/1'), b'1')
            self.assertEqual(popen.call_args.args[0], ['/usr/bin/xdg-open', 'msteams://teams.microsoft.com/meet/1'])

    def test_edge_uses_a_private_copy_after_outlook_removes_source(self):
        with patch.dict(os.environ, XDG_RUNTIME_DIR=str(self.root)), \
                patch('subprocess.Popen') as popen, patch('threading.Thread'):
            self.assertEqual(pdf.launch_pdf(self.file), b'1')
            self.file.unlink()
            stored, = pdf.runtime_folder().glob('view-*/*.PDF')
            self.assertEqual(stored.read_bytes(), b'%PDF-1.4\n')
            self.assertEqual(stored.stat().st_mode & 0o777, 0o400)
            self.assertEqual(stored.parent.stat().st_mode & 0o777, 0o700)
            self.assertEqual(popen.call_args.args[0],
                             ['/usr/bin/microsoft-edge-stable', '--new-window', stored.as_uri()])

    def test_identical_names_and_expiry(self):
        with patch.dict(os.environ, XDG_RUNTIME_DIR=str(self.root)):
            runtime = pdf.runtime_folder()
            first = pdf.snapshot(self.file, runtime)
            self.file.write_bytes(b'%PDF-1.7\n')
            second = pdf.snapshot(self.file, runtime)
            self.assertNotEqual(first.parent, second.parent)
            self.assertNotEqual(first.read_bytes(), second.read_bytes())
            now = second.parent.stat().st_mtime
            os.utime(first.parent, (now - pdf.LIFETIME, now - pdf.LIFETIME))
            pdf.expire(runtime, now)
            self.assertFalse(first.parent.exists())
            self.assertTrue(second.is_file())

    def test_refuse_nonprivate_runtime_and_changed_source(self):
        with patch.dict(os.environ, XDG_RUNTIME_DIR=str(self.root)):
            runtime = pdf.runtime_folder()
            self.file.write_bytes(b'changed source')
            with self.assertRaises(OSError):
                pdf.snapshot(self.file, runtime)
            runtime.chmod(0o755)
            with self.assertRaises(OSError):
                pdf.runtime_folder()

    def test_missing_edge_removes_copy(self):
        with patch.dict(os.environ, XDG_RUNTIME_DIR=str(self.root)), \
                patch('subprocess.Popen', side_effect=FileNotFoundError), patch('threading.Thread'):
            self.assertEqual(pdf.launch_pdf(self.file), b'E')
            self.assertFalse(list(pdf.runtime_folder().iterdir()))
