import importlib.machinery
import importlib.util
import os
from pathlib import Path
import sys
import tempfile
import types
import unittest
from unittest import mock

SCRIPT = Path(__file__).resolve().parents[1] / "tools/umu-run"
EXCEL = "drive_c/Program Files/Microsoft Office/root/Office16/EXCEL.EXE"


def load():
    umu = types.ModuleType("umu")
    umu.__version__, umu.umu_run, umu.umu_runtime = "0", mock.Mock(), mock.Mock()
    loader = importlib.machinery.SourceFileLoader("umu_run_wrapper", str(SCRIPT))
    module = importlib.util.module_from_spec(importlib.util.spec_from_loader(loader.name, loader))
    with mock.patch.dict(sys.modules, {"umu": umu}), mock.patch.object(sys, "path", list(sys.path)), \
            mock.patch.object(sys, "dont_write_bytecode", True):
        loader.exec_module(module)
    return module


class WindowsPathTest(unittest.TestCase):
    def setUp(self):
        self.module = load()
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.prefix = self.root / "prefix"
        self.program = self.prefix / "pfx" / EXCEL
        self.program.parent.mkdir(parents=True)
        self.program.touch()

    def launch(self, verb="run", held=True, program=None):
        argv = ["umu-run", str(program or self.program), "Z:\\home\\a b.xlsx"]
        environ = {"PROTON_VERB": verb, "WINEPREFIX": str(self.prefix)}
        with mock.patch.object(self.module, "prefix_is_held", return_value=held):
            self.module.use_windows_path(argv, environ)
        return argv, environ

    def test_later_program(self):
        argv, environ = self.launch()
        self.assertEqual(argv[1], r"C:\Program Files\Microsoft Office\root\Office16\EXCEL.EXE")
        self.assertEqual(argv[2], "Z:\\home\\a b.xlsx")
        self.assertEqual(environ["STEAM_COMPAT_INSTALL_PATH"], str(self.program.parent))

    def test_first_program_keeps_the_prefix(self):
        self.assertEqual(self.launch(verb="waitforexitandrun")[0][1], str(self.program))
        self.assertEqual(self.launch(held=False)[0][1], str(self.program))

    def test_other_programs(self):
        outside = self.root / "tool.exe"
        outside.touch()
        self.assertEqual(self.launch(program=outside)[0][1], str(outside))
        self.assertEqual(self.launch(program="reg")[0][1], "reg")
        missing = self.program.with_name("MISSING.EXE")
        self.assertEqual(self.launch(program=missing)[0][1], str(missing))

    def test_holder(self):
        proc = self.root / "proc"

        def process(pid, *command):
            (proc / pid).mkdir(parents=True)
            (proc / pid / "cmdline").write_bytes(b"".join(os.fsencode(str(part)) + b"\0" for part in command))

        helper = r"c:\windows\system32\umu.exe"
        process("10", helper, self.root / "other/pfx" / EXCEL)
        process("11", r"C:\x\OUTLOOK.EXE", self.program)
        process("12", helper)
        self.assertFalse(self.module.prefix_is_held(self.prefix, proc))
        process("13", helper, self.program)
        self.assertTrue(self.module.prefix_is_held(self.prefix, proc))


if __name__ == "__main__":
    unittest.main()
