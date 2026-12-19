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
            for uri in ('msteams://teams.microsoft.com/l/chat/0/0?users=a%40example.invalid',
                        'https://example.invalid/anything', self.file.as_uri()):
                pdf.forward(uri)
                launch.assert_called_with('xdg-open', 'xdg-open', uri)
