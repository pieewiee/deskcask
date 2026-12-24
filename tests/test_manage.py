import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]


class Maintenance(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        for name in ("tools/manage.py", "ms365", "versions.env", ".gitignore", "setup.sh"):
            dest = self.root / name
            dest.parent.mkdir(exist_ok=True)
            shutil.copy2(ROOT / name, dest)
        self.prefix = self.root / "data/prefix"
        self.prefix.mkdir(parents=True)
        (self.prefix / "pfx").symlink_to(".")
        self.reg = self.prefix / "system.reg"
        self.reg.write_text("before")
        (self.root / "upstream").mkdir()
        (self.root / "upstream/ms365.sh").write_text('echo "$@" > "$R/called"\n')

    def cli(self, *args, fail=False):
        env = dict(os.environ, MS365_SYSFS=str(self.root / "sys"))  # Ignore the host's graphics cards.
        result = subprocess.run(["./ms365", *args], cwd=self.root, capture_output=True, text=True, env=env)
        self.assertEqual(result.returncode == 0, not fail, result.stderr)
        return result.stdout.strip()

    def test_installed_suite_follows_prefix(self):
        (self.prefix / ".ms365-classes").write_text("8-base")
        (self.root / "upstream/ms365.sh").write_text('echo "${MS365_PRODUCT:-default}"\n')

        def product(*args, **env):
            return subprocess.check_output(["./ms365", *args], cwd=self.root, text=True,
                                           env=dict(PATH=os.environ["PATH"], **env)).strip()

        key = r"Software\\Microsoft\\Office\\ClickToRun"
        self.assertEqual(product("install"), "default")
        self.reg.write_text(f'[{key}\\\\Updates] 123\n"ProductReleaseIds"="O365ProPlusRetail"\n'
                            f'[{key}\\\\Configuration] 123\n"ProductReleaseIds"="O365HomePremRetail"\n')
        self.assertEqual(product("open", "powerpoint"), "O365HomePremRetail")
        self.assertEqual(product("install", "fixup"), "O365HomePremRetail")
        self.assertEqual(product("status", MS365_PRODUCT="O365BusinessRetail"), "O365BusinessRetail")
        self.reg.write_text(f'[{key}\\\\Configuration] 123\n"ProductReleaseIds"="O365ProPlusRetail"\n')
        self.assertEqual(product("status"), "O365ProPlusRetail")

    def test_powerpoint_gets_the_patched_direct2d(self):
        (self.root / "upstream/ms365.sh").write_text('echo "$@" >> "$R/called"\n')
        (self.root / "wine-fixes.reg").touch()
        name = next(line[3:] for line in (self.root / "versions.env").read_text().splitlines() if line.startswith("GE="))
        runner = self.root / "runner" / name
        for marker in False, True:
            if marker:
                runner.mkdir(parents=True, exist_ok=True)
                (runner / ".ms365-d2d1-effects").touch()
            self.cli("run", "word")
            self.assertEqual((self.prefix / ".ms365-classes").read_text(), "8-base-d2d1\n" if marker else "8-base\n")
            self.assertEqual("powerpnt.exe" in (self.root / "called").read_text(), marker)

    def test_desktop_file_arguments(self):
        (self.prefix / ".ms365-classes").write_text("8-base")
        (self.root / "upstream/ms365.sh").write_text('printf "%s\\n" "$@" > "$R/called"\n')
        calls = self.root / "called"
        for app, ext, switches in (
                ("word", "docx", []), ("excel", "XLSX", []), ("powerpoint", "pptx", []),
                ("powerpoint", "ppsx", ["/s"]), ("onenote", "onetoc2", ["/navigate"]),
                ("outlook", "MsG", ["/f"]), ("outlook", "eml", ["/eml"]),
                ("outlook", "ics", ["/ical"]), ("outlook", "vcs", ["/vcal"]),
                ("outlook", "vcf", ["/v"]), ("outlook", "oft", ["/t"])):
            with self.subTest(ext=ext):
                file = self.root / f"Übung #1 %20.{ext}"
                file.touch()
                for arg in (str(file), file.as_uri()):
                    self.cli("open", app, arg)
                    self.assertEqual(calls.read_text().splitlines(), ["run", app, *switches, str(file)])
        self.cli("open", "word")
        self.assertEqual(calls.read_text().splitlines(), ["run", "word"])
        link = "mailto:test@example.invalid?subject=Hello%20world"
        self.cli("open", "outlook", link)
        self.assertEqual(calls.read_text().splitlines(), ["run", "outlook", "-c", "IPM.Note", "/mailto", link])
        calls.unlink()
        for arg in ("file://other/something.msg", "/missing/absent.msg", "/c", "https://example.invalid/a.msg"):
            self.cli("open", "outlook", arg, fail=True)
        self.assertFalse(calls.exists())

    def test_office_links(self):
        (self.prefix / ".ms365-classes").write_text("8-base")
        # The link returns at once. The launcher keeps running in the background.
        (self.root / "upstream/ms365.sh").write_text(
            'printf "%s\\n" "$@" > "$R/called.new"; mv "$R/called.new" "$R/called"\n')
        notify = self.root / "tools/notify-send"
        notify.write_text('#!/bin/sh\necho "$@" >> "$0.log"\n')
        notify.chmod(0o755)
        env = dict(os.environ, PATH=f"{notify.parent}:{os.environ['PATH']}")
        calls = self.root / "called"

        def click(link):
            return subprocess.run(["./ms365", "open-uri", link], cwd=self.root, env=env,
                                  capture_output=True, text=True, timeout=10)

        site = "https://example.sharepoint.com/sites/a/Shared%20Documents/"
        for link, expected in (
                (f"ms-word:ofe|u|{site}x.docx", ["word", site + "x.docx"]),
                (f"ms-excel:ofe%7Cu%7C{site}%23%C3%9C.xlsx?web=1", ["excel", site + "%23%C3%9C.xlsx?web=1"]),
                (f"MS-Excel:ofv|u|{site}x.XLSM", ["excel", "/r", site + "x.XLSM"]),
                ("ms-powerpoint:ofe|u|https%3A%2F%2Fexample.sharepoint.com%2Fa%2520b.pptx",
                 ["powerpoint", "https://example.sharepoint.com/a%20b.pptx"]),
                ("ms-word:ofe%7Cu%7Chttps://example.sharepoint.com/Übung 1.docx",
                 ["word", "https://example.sharepoint.com/%C3%9Cbung%201.docx"])):
            with self.subTest(link=link):
                calls.unlink(missing_ok=True)
                self.assertEqual(click(link).returncode, 0)
                for _ in range(100):
                    if calls.exists():
                        break
                    time.sleep(0.05)
                self.assertEqual(calls.read_text().splitlines(), ["run", *expected])
        calls.unlink()
        for link in (f"ms-word:ofv|u|{site}x.docx",  # Never open for editing instead.
                     f"ms-word:nft|u|{site}x.dotx", f"ms-word:ofe|u|{site}x.xlsx", f"ms-word:ofe|u|{site}x.exe",
                     "ms-word:ofe|u|http://example.sharepoint.com/x.docx", "ms-word:ofe|u|https://example.invalid/x.docx",
                     "ms-word:ofe|u|https://example.sharepoint.com.invalid/x.docx",
                     "ms-word:ofe|u|https://example.sharepoint.com:81/x.docx",
                     "ms-word:ofe|u|https://a@example.sharepoint.com/x.docx",
                     "ms-word:ofe|u|https://example.invalid/?u=.sharepoint.com/x.docx",
                     f'ms-word:ofe|u|{site}x" /m.docx', f"ms-word:ofe|u|{site}x.docx\nrun", site + "x.docx", "/m", ""):
            with self.subTest(link=link):
                self.assertEqual(click(link).returncode, 1)
        time.sleep(0.3)
        self.assertFalse(calls.exists())
        self.assertNotIn("sharepoint", Path(f"{notify}.log").read_text())

    def test_excel_language_links_survive_runtime_path_changes(self):
        root = self.prefix / "drive_c/Program Files/Microsoft Office/root"
        source = root / "Office16/1031/XLLEX.DLL"
        shared = root / "Office16/XLLEX.DLL"
        model = root / "vfs/ProgramFilesCommonX64/Microsoft Shared/Office16/DataModelv16/Resources/1031/XLLEX.DLL"
        source.parent.mkdir(parents=True)
        model.parent.mkdir(parents=True)
        source.write_bytes(b"locale")
        shared.symlink_to(source)  # Resolves on the host but may fail in Proton.
        model.symlink_to(self.root / "missing/XLLEX.DLL")
        workbook = self.root / "Test workbook.xlsx"
        workbook.touch()

        self.cli("open", "excel", str(workbook))
        for link in (shared, model):
            self.assertFalse(os.path.isabs(os.readlink(link)))
            self.assertTrue(link.samefile(source))
        shared.unlink()
        shared.write_bytes(b"installed")
        self.cli("run", "excel")
        self.assertFalse(shared.is_symlink())
        self.assertEqual(shared.read_bytes(), b"installed")
        self.assertTrue(model.samefile(source))

    def test_outlook_reuse_and_start_race(self):
        (self.prefix / ".ms365-classes").write_text("8-base")
        (self.root / "upstream/ms365.sh").write_text(
            'echo "${PROTON_VERB:-default} $*" >> "$R/launches"\n'
            'if [[ -v HOLD_START ]]; then read -r _; fi\n')
        pgrep = self.root / "tools/pgrep"
        pgrep.write_text(
            '#!/bin/sh\n'
            'if [ "$1" = -f ]; then exit 0; fi\n'
            'if [ -n "$FAKE_OUTLOOK_PID" ]; then echo "$FAKE_OUTLOOK_PID"; fi\n')
        pgrep.chmod(0o755)
        log = self.root / "launches"
        cmd = ["./ms365", "run", "outlook"]
        env = dict(PATH=os.environ["PATH"], HOLD_START="1", MS365_KEEP_SAFEMODE_PROMPT="1")
        with subprocess.Popen(cmd, cwd=self.root, env=env, stdin=subprocess.PIPE, text=True) as first:
            try:
                for _ in range(150):
                    if log.exists() and log.stat().st_size:
                        break
                    time.sleep(.02)
                self.assertEqual(log.read_text().splitlines(), ["run run outlook"])
                self.cli("run", "outlook")
                self.assertEqual(log.read_text().splitlines(), ["run run outlook"])
                self.cli("run", "outlook", "appointment.ics")
                self.cli("run", "word")
                self.assertEqual([line for line in log.read_text().splitlines()[1:] if " reg delete " not in line],
                                 ["run run outlook appointment.ics", "run run word"])
            finally:
                first.communicate("done\n", timeout=5)
        for _ in range(100):
            if subprocess.run(["flock", "-n", self.root / "data/.outlook-start.lock", "true"]).returncode == 0:
                break
            time.sleep(.02)
        for prefix, recycle in ((self.prefix / "pfx", True), (self.root / "other", False)):
            with subprocess.Popen(["sleep", "20"], env={"WINEPREFIX": str(prefix) + "/"}) as app:
                try:
                    # The repaint helper would wait 30 seconds for Outlook and keep the output open.
                    env = dict(PATH=os.environ["PATH"], FAKE_OUTLOOK_PID=str(app.pid), MS365_OUTLOOK_REDRAW="0")
                    subprocess.run(cmd, cwd=self.root, env=env, check=True, timeout=5)
                    last = log.read_text().splitlines()[-1]
                    if recycle:
                        self.assertTrue(last.startswith("run exec ") and last.endswith("/OUTLOOK.EXE /recycle"))
                        (self.root / "tools/outlook-redraw.exe").touch()
                        subprocess.run(cmd, cwd=self.root, env=env, check=True, timeout=5)
                        self.assertEqual(log.read_text().splitlines()[-1],
                                         f"runinprefix exec {self.root}/tools/outlook-redraw.exe activate")
                    else:
                        self.assertEqual(last, "run run outlook")
                finally:
                    app.terminate()

    def test_slow_outlook_start_and_session_end(self):
        (self.prefix / ".ms365-classes").write_text("8-base")
        (self.root / "upstream/ms365.sh").write_text('echo "$*" >> "$R/launches"\nread -r _\n')
        (self.root / "tools/outlook-redraw.exe").touch()
        ticks, log = self.root / "ticks", self.root / "launches"
        ticks.touch()
        script = self.root / "ms365"
        self.assertIn("read -rt 0.05 ", script.read_text())
        script.write_text(script.read_text().replace("read -rt 0.05 ", "read -rt 0.001 "))
        env = {"WINEPREFIX": str(self.prefix / "pfx") + "/"}
        with subprocess.Popen(["sleep", "30"], env=env) as app, subprocess.Popen(["sleep", "30"], env=env) as notifier:
            # Outlook appears after far more than 60 polls. Fake sleeps keep the test short.
            for name, body in (("sleep", f'echo >> "{ticks}"; exec /usr/bin/env -i /bin/sleep .01'),
                               ("pgrep", f'case "$*" in -f*) exit 0;; *AppV*) echo {notifier.pid};; '
                                         f'*) [ "$(wc -l < "{ticks}")" -lt 300 ] || echo {app.pid};; esac')):
                file = self.root / "tools" / name
                file.write_text("#!/bin/sh\n" + body + "\n")
                file.chmod(0o755)
            with subprocess.Popen(["./ms365", "run", "outlook"], cwd=self.root, stdin=subprocess.PIPE, text=True,
                                  env=dict(PATH=os.environ["PATH"])) as first:
                try:
                    for _ in range(1500):
                        if log.exists() and "redraw.exe watch" in log.read_text():
                            break
                        time.sleep(.02)
                    self.assertIn("outlook-redraw.exe watch", log.read_text())
                    self.assertIsNone(notifier.poll())
                    time.sleep(1.5)  # The session check runs at every 200th tick. Let it see Outlook first.
                    app.terminate()
                    app.wait()
                    notifier.wait(timeout=5)
                finally:
                    app.terminate()
                    notifier.terminate()
                    first.communicate("done\n", timeout=5)

    def fake(self, name, body):
        file = self.root / "tools" / name
        file.write_text("#!/bin/sh\n" + body + "\n")
        file.chmod(0o755)

    def test_outlook_click_while_closing(self):
        (self.prefix / ".ms365-classes").write_text("8-base")
        # The helper returns 10 once Outlook has ended. Other codes, as after a kill, start nothing.
        (self.root / "upstream/ms365.sh").write_text(
            'echo "$*" >> "$R/launches"\n'
            'if [[ $* == *activate ]]; then [[ -v STAYS ]] || kill "$APP"; [[ -v AGAIN && -e $ASKED ]] && exit "$AGAIN"; exit "${CODE:-10}"; fi\n')
        (self.root / "tools/outlook-redraw.exe").touch()
        self.fake("pgrep", 'case "$*" in -f*) exit 0;; *outlook*) echo "$APP";; esac')
        self.fake("sleep", "exec /usr/bin/env -i /bin/sleep .02")
        log = self.root / "launches"
        activate = f"exec {self.root}/tools/outlook-redraw.exe activate"
        # Code 11 means that it does not respond. Only the user's answer ends it, and only if it still hangs.
        self.fake("kdialog", 'echo > "$ASKED"; exit "$ANSWER"')
        self.fake("notify-send", "exit 0")
        for options, calls in (({"STAYS": "1"}, [activate]), ({"CODE": "1"}, [activate]),
                               ({"STAYS": "1", "CODE": "11", "ANSWER": "0"}, [activate]),
                               ({"STAYS": "1", "CODE": "11", "ANSWER": "2"}, [activate]),
                               ({"STAYS": "1", "CODE": "11", "ANSWER": "127"}, [activate]),
                               ({"STAYS": "1", "CODE": "11", "ANSWER": "1", "AGAIN": "0"}, [activate, activate]),
                               ({"STAYS": "1", "CODE": "11", "ANSWER": "1"}, [activate, activate, "run outlook"]),
                               ({}, [activate, "run outlook"])):
            with self.subTest(options=options):
                log.unlink(missing_ok=True)
                # The launcher of the previous case keeps its start lock for a moment.
                (self.root / "data/.outlook-start.lock").unlink(missing_ok=True)
                (self.root / "asked").unlink(missing_ok=True)
                with subprocess.Popen(["sleep", "20"], env={"WINEPREFIX": str(self.prefix / "pfx")}) as app:
                    try:
                        subprocess.run(["./ms365", "run", "outlook"], cwd=self.root, check=True, timeout=10,
                                       env=dict(PATH=os.environ["PATH"], MS365_KEEP_SAFEMODE_PROMPT="1",
                                                APP=str(app.pid), ASKED=str(self.root / "asked"),
                                                MS365_OUTLOOK_REDRAW="0", **options))
                        self.assertEqual(log.read_text().splitlines(), calls)
                        if "ANSWER" in options:
                            self.assertEqual(app.poll() is None, calls[-1] != "run outlook")
                    finally:
                        app.terminate()

    def test_first_app_does_not_wait_for_others(self):
        (self.prefix / ".ms365-classes").write_text("8-base")
        (self.root / "upstream/ms365.sh").write_text('echo "${PROTON_VERB:-default}"\n')
        self.fake("pgrep", "exit 1")  # Another app may be starting before its server exists.
        self.assertEqual(self.cli("run", "word"), "run")
        self.assertEqual(self.cli("exec", "reg.exe"), "default")

    def test_regional_formats(self):
        (self.root / "upstream/ms365.sh").write_text('echo "$LC_MESSAGES"\n')
        for env, expected in (({"LANG": "en_US.UTF-8", "LC_TIME": "de_DE.UTF-8"}, "de_DE.UTF-8"),
                              ({"LANG": "en_US.UTF-8"}, "en_US.UTF-8"),
                              ({"LC_ALL": "C.UTF-8", "LC_TIME": "de_DE.UTF-8"}, "C.UTF-8"), ({}, "")):
            with self.subTest(env=env):
                result = subprocess.check_output(["./ms365", "status"], cwd=self.root, text=True,
                                                 stderr=subprocess.DEVNULL, env=dict(PATH=os.environ["PATH"], **env))
                self.assertEqual(result.strip(), expected)

    def test_locked_file_is_freed_while_office_runs(self):
        (self.prefix / ".ms365-classes").write_text("8-base")
        locker = self.prefix / "drive_c/ProgramData/Microsoft/Office/ClickToRunPackageLocker"
        locker.parent.mkdir(parents=True)
        locker.touch()
        locker.chmod(0)
        (self.root / "upstream/ms365.sh").write_text('[[ -r $locker ]] && echo freed; read -r _\n')
        self.fake("pgrep", "exit 1")
        self.fake("sleep", "exec /usr/bin/env -i /bin/sleep .02")
        with subprocess.Popen(["./ms365", "run", "word"], cwd=self.root, stdin=subprocess.PIPE, text=True,
                              stdout=subprocess.PIPE, env=dict(PATH=os.environ["PATH"])) as app:
            try:
                self.assertEqual(app.stdout.readline(), "freed\n")
                locker.chmod(0)  # Word has locked it again.
                for _ in range(200):
                    if os.access(locker, os.R_OK):
                        break
                    time.sleep(.02)
                self.assertEqual(locker.stat().st_mode & 0o777, 0o770)
            finally:
                app.communicate("done\n", timeout=5)

    def test_second_start_waits_for_the_first(self):
        (self.prefix / ".ms365-classes").write_text("8-base")
        locker = self.prefix / "drive_c/ProgramData/Microsoft/Office/ClickToRunPackageLocker"
        locker.parent.mkdir(parents=True)
        locker.touch()
        log = self.root / "launches"
        (self.root / "upstream/ms365.sh").write_text('echo "$2" >> "$R/launches"; read -r _\n')
        self.fake("pgrep", "exit 1")

        def start(app):
            return subprocess.Popen(["./ms365", "run", app], cwd=self.root, stdin=subprocess.PIPE, text=True,
                                    env=dict(PATH=os.environ["PATH"]))

        def started(app):
            for _ in range(250):
                if log.exists() and app in log.read_text():
                    return True
                time.sleep(.02)

        with start("word") as word:
            self.assertTrue(started("word"))
            with start("excel") as excel:
                try:
                    time.sleep(1)
                    self.assertEqual(log.read_text(), "word\n")
                    locker.chmod(0)  # Word has locked the file.
                    self.assertTrue(started("excel"))
                    self.assertTrue(os.access(locker, os.R_OK))
                finally:
                    word.communicate("done\n", timeout=5)
                    excel.communicate("done\n", timeout=5)

    def test_new_session_takes_over_from_the_last_one(self):
        (self.prefix / ".ms365-classes").write_text("8-base")
        locker = self.prefix / "drive_c/ProgramData/Microsoft/Office/ClickToRunPackageLocker"
        locker.parent.mkdir(parents=True)
        locker.touch()
        (self.root / "upstream/ms365.sh").write_text("echo started; read -r _\n")
        self.fake("pgrep", "exit 1")
        self.fake("sleep", "exec /usr/bin/env -i /bin/sleep .02")
        lock = self.root / "data/.session-end.lock"
        with subprocess.Popen(["flock", "-x", lock, "sh", "-c", "echo; exec sleep .5"],
                              stdout=subprocess.PIPE) as last:
            last.stdout.readline()
            with subprocess.Popen(["./ms365", "run", "word"], cwd=self.root, stdin=subprocess.PIPE, text=True,
                                  stdout=subprocess.PIPE, env=dict(PATH=os.environ["PATH"])) as app:
                try:
                    self.assertEqual(app.stdout.readline(), "started\n")
                    self.assertIsNone(last.poll())
                    locker.chmod(0)
                    for _ in range(200):
                        if os.access(locker, os.R_OK):
                            break
                        time.sleep(.02)
                    self.assertTrue(os.access(locker, os.R_OK))
                finally:
                    app.communicate("done\n", timeout=5)

    def test_document_recovery_survives_a_start(self):
        (self.prefix / ".ms365-classes").write_text("8-base")
        (self.root / "upstream/ms365.sh").write_text(
            'echo "${MS365_KEEP_SAFEMODE_PROMPT:-0} $*" >> "$R/launches"\n')
        self.fake("pgrep", "exit 1")
        user, log = self.prefix / "pfx/user.reg", self.root / "launches"
        key = r"HKCU\Software\Microsoft\Office\16.0\Excel\Resiliency\StartupItems"
        hive = r"[Software\\Microsoft\\Office\\16.0\\Excel\\Resiliency\\%s] 1"
        lock = self.root / "data/.outlook-start.lock"
        marks = (r"cmd /c reg delete HKCU\Software\Microsoft\Office\16.0\Outlook\Resiliency\StartupItems /f & "
                 r"reg delete HKCU\Software\Microsoft\Office\Common\CrashPersistence\OUTLOOK /f")
        saved = r"[Software\\Microsoft\\Office\\Common\\CrashPersistence\\OUTLOOK"
        for app, name, calls in (("excel", "StartupItems", [f"1 exec reg delete {key} /f", "1 run excel"]),
                                 ("excel", "DocumentRecovery\\\\1", [f"1 exec reg delete {key} /f", "1 run excel"]),
                                 ("word", "StartupItems", ["1 run word"]),
                                 ("outlook", "StartupItems", ["0 run outlook"]),
                                 ("outlook", "crash", [f"0 exec {marks}", "0 run outlook"])):
            with self.subTest(app=app, name=name):
                # Only value 6 means a crash. Without it, no extra Wine process may start.
                user.write_text(saved + '\\\\424] 1\n"4"=hex:7b\n' +
                                ('"6"=hex:1e,04,40,00\n' if name == "crash" else "") + "\n" + hive % name + "\n")
                log.unlink(missing_ok=True)
                lock.unlink(missing_ok=True)  # the start before may still hold it
                subprocess.run(["./ms365", "run", app], cwd=self.root, check=True, timeout=10,
                               env=dict(PATH=os.environ["PATH"], MS365_OUTLOOK_REDRAW="0"))
                self.assertEqual(log.read_text().splitlines(), calls)
        # Right after a crash the session is still open, and the mark is not in user.reg yet.
        self.fake("pgrep", '[ "$1" = -f ]')
        user.write_text("")
        log.unlink()
        lock.unlink()
        subprocess.run(["./ms365", "run", "outlook"], cwd=self.root, check=True, timeout=10,
                       env=dict(PATH=os.environ["PATH"], MS365_OUTLOOK_REDRAW="0"))
        self.assertEqual(log.read_text().splitlines(),
                         [f"0 exec {marks}", "0 run outlook"])

    def test_repaint_helper_starts_the_chat_helper(self):
        (self.prefix / ".ms365-classes").write_text("8-base")
        (self.prefix / ".ms365-chat").touch()
        (self.root / "tools/outlook-redraw.exe").touch()
        chat = self.prefix / "pfx/drive_c/windows/system32/ms365-chat.exe"
        chat.parent.mkdir(parents=True, exist_ok=True)
        chat.touch()
        (self.root / "upstream/ms365.sh").write_text(
            'echo "${MS365_START_CHAT:-0} ${*##*/}" >> "$R/launches"\n'
            '[[ $1 == exec ]] || for _ in {1..400}; do ! grep -q " exec " "$R/launches" || break; sleep 1; done\n')
        self.fake("sleep", "exec /usr/bin/env -i /bin/sleep .02")
        source = self.root / "tools/outlook-redraw.c"
        log = self.root / "launches"
        with subprocess.Popen(["sleep", "20"], env={"WINEPREFIX": str(self.prefix / "pfx")}) as app:
            try:
                self.fake("pgrep", f'case "$*" in -f*) exit 0;; *outlook*) echo {app.pid};; esac')
                for options, helper in (({}, "1 exec outlook-redraw.exe watch"),
                                        ({"MS365_OUTLOOK_REDRAW": "0"}, "0 exec ms365-chat.exe --watch"),
                                        ({"MS365_OUTLOOK_CHAT": "0"}, "0 exec outlook-redraw.exe watch"),
                                        ({"OLD": "1"}, "0 exec")):
                    with self.subTest(options=options):
                        if "OLD" in options:  # A helper older than its source may not start the other one.
                            source.touch()
                            os.utime(self.root / "tools/outlook-redraw.exe", (1, 1))
                        log.unlink(missing_ok=True)
                        subprocess.run(["./ms365", "run", "outlook", "a.ics"], cwd=self.root, check=True, timeout=10,
                                       env=dict(PATH=os.environ["PATH"], MS365_KEEP_SAFEMODE_PROMPT="1", **options))
                        found = [x for x in log.read_text().splitlines() if " exec " in x]
                        if "OLD" in options:  # The first of two launches ends the fake one.
                            self.assertTrue(found and all(x.startswith(helper) for x in found), found)
                        else:
                            self.assertEqual(found, [helper])
            finally:
                app.terminate()

    def test_outlook_exit_log(self):
        (self.prefix / ".ms365-classes").write_text("8-base")
        (self.root / "tools/outlook-redraw.exe").touch()
        (self.root / "upstream/ms365.sh").write_text(
            'if [[ $* == *watch ]]; then printf "%s\\r\\n" "Outlook exit status: 0x80000101" '
            '"Outlook repairs: header 2, main ribbon 0" "Subject: private"; else read -r _ || true; fi\n')
        self.fake("journalctl", 'echo "wine client error:3dc: write: Bad file descriptor"')
        self.fake("sleep", "exec /usr/bin/env -i /bin/sleep .02")
        with subprocess.Popen(["sleep", "20"], env={"WINEPREFIX": str(self.prefix / "pfx")}) as app:
            try:
                self.fake("pgrep", f'case "$*" in -f*) exit 0;; *outlook*) echo {app.pid};; esac')
                # A file opens without the check for a running Outlook.
                subprocess.run(["./ms365", "run", "outlook", "a.ics"], cwd=self.root, check=True, timeout=10,
                               env=dict(PATH=os.environ["PATH"]), stdin=subprocess.DEVNULL,
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                log = self.root / "data/logs/outlook-exit.log"
                for _ in range(200):
                    if log.exists() and "wine client" in log.read_text():
                        break
                    time.sleep(.02)
                self.assertEqual(log.read_text().splitlines()[1:], [
                    "Outlook exit status: 0x80000101", "Outlook repairs: header 2, main ribbon 0",
                    "wine client error:3dc: write: Bad file descriptor"])
            finally:
                app.terminate()

    def test_outlook_script_requires_running_instance(self):
        script = self.root / "example folder" / "test file.vbs"
        script.parent.mkdir()
        script.touch()
        pgrep = self.root / "tools/pgrep"
        pgrep.write_text('#!/bin/sh\nif [ -n "$FAKE_OUTLOOK_PID" ]; then echo "$FAKE_OUTLOOK_PID"; fi\n')
        pgrep.chmod(0o755)
        (self.root / "upstream/ms365.sh").write_text(
            'printf "%s\\n" "$PROTON_VERB" "$@" > "$R/called"\n')
        self.cli("outlook-script", str(script), fail=True)
        self.cli("outlook-script", fail=True)
        self.cli("outlook-script", "./ms365", fail=True)
        self.assertFalse((self.root / "called").exists())
        with subprocess.Popen(["sleep", "15"], env={"WINEPREFIX": str(self.prefix / "pfx") + "/"}) as app:
            try:
                env = dict(PATH=os.environ["PATH"], FAKE_OUTLOOK_PID=str(app.pid))
                subprocess.run(["./ms365", "outlook-script", str(script), "a b", "c"],
                               cwd=self.root, env=env, check=True, timeout=5)
                self.assertEqual((self.root / "called").read_text().splitlines(),
                                 ["runinprefix", "exec", "cscript.exe", "//nologo",
                                  "Z:" + str(script).replace("/", "\\"), "a b", "c"])
            finally:
                app.terminate()

    def test_powerpoint_video_scope(self):
        (self.prefix / ".ms365-classes").write_text("8-base")
        (self.root / "upstream/ms365.sh").write_text('echo "${MS365_PPT_VIDEO:-unset}"\n')

        def launch(*args, **options):
            return subprocess.check_output(["./ms365", *args], cwd=self.root, text=True,
                                           env=dict(PATH=os.environ["PATH"], **options)).strip()

        self.assertEqual(launch("open", "powerpoint"), "1")
        self.assertEqual(launch("run", "powerpoint", MS365_PPT_VIDEO="0"), "0")
        self.assertEqual(launch("run", "outlook"), "1")  # It starts PowerPoint for attachments.
        self.assertEqual(launch("run", "word"), "unset")
        self.assertEqual(launch("exec", "reg.exe"), "unset")

    def gpus(self, *vendors):
        drm = self.root / "sys/class/drm"
        shutil.rmtree(drm, ignore_errors=True)
        for number, vendor in enumerate(vendors, 128):
            device = drm / f"renderD{number}/device"
            device.mkdir(parents=True)
            (device / "vendor").write_text(vendor + "\n")
        return str(self.root / "sys")

    def test_powerpoint_slideshow_default(self):
        (self.prefix / ".ms365-classes").write_text("8-base")
        ge = subprocess.check_output(["bash", "-c", 'source versions.env; echo "$GE"'],
                                     cwd=self.root, text=True).strip()
        backup = self.root / "runner" / ge / "files/lib/wine/x86_64-windows/evr.dll.orig"
        backup.parent.mkdir(parents=True)
        backup.touch()
        (self.root / "upstream/ms365.sh").write_text(
            'if [[ $1 == exec ]]; then echo "$*" >> "$R/log"; fi\n'
            'if [[ ${3:-} == query ]]; then test -f "$R/existing"; fi\n')
        log = self.root / "log"
        self.cli("run", "word")
        subprocess.run(["./ms365", "run", "powerpoint"], cwd=self.root, check=True,
                       env=dict(PATH=os.environ["PATH"], MS365_PPT_VIDEO="0"))
        self.assertFalse(log.exists())
        self.cli("open", "powerpoint")
        self.cli("run", "powerpoint")
        key = r"HKCU\Software\Microsoft\Office\16.0\PowerPoint\SlideShow"
        query = f"exec reg query {key} /v DisableHardwareAcceleration"
        self.assertEqual(log.read_text().splitlines(), [
            query, f"exec reg add {key} /v DisableHardwareAcceleration /t REG_DWORD /d 1"])
        (self.prefix / ".ms365-ppt-video").unlink()
        (self.root / "existing").touch()
        log.unlink()
        self.cli("run", "powerpoint")
        self.assertEqual(log.read_text().splitlines(), [query])

        # With all fixes built, the launcher takes back only its own setting, once.
        marker = self.prefix / ".ms365-ppt-video"
        (self.root / "runner" / ge / ".ms365-ppt-accelerated").touch()
        delete = f"exec reg delete {key} /v DisableHardwareAcceleration /f"
        for before, calls in (("", [query, delete]), ("accelerated\n", []), (None, [])):
            with self.subTest(marker=before):
                log.write_text("")
                marker.unlink(missing_ok=True)
                if before is not None:
                    marker.write_text(before)
                self.cli("run", "powerpoint")
                self.assertEqual(log.read_text().splitlines(), calls)
                self.assertEqual(marker.read_text(), "accelerated\n")

        # NVIDIA graphics keep software rendering, also next to another card.
        for vendors in (("0x10de",), ("0x8086", "0x10de")):
            with self.subTest(vendors=vendors):
                log.write_text("")
                marker.write_text("")
                subprocess.run(["./ms365", "run", "powerpoint"], cwd=self.root, check=True,
                               env=dict(PATH=os.environ["PATH"], MS365_SYSFS=self.gpus(*vendors)))
                self.assertEqual((log.read_text(), marker.read_text()), ("", ""))
        self.gpus("0x8086")
        marker.unlink()
        self.cli("run", "powerpoint")
        self.assertEqual(marker.read_text(), "accelerated\n")

    def test_powerpoint_sensor_search_path(self):
        (self.prefix / ".ms365-classes").write_text("8-base")
        (self.root / "upstream/ms365.sh").write_text('echo "$WINEPATH"\n')
        dll = self.root / "shims/powerpoint/mfsensorgroup.dll"
        deck = self.root / "Slide show.ppsx"
        deck.touch()
        existing = r"C:\Tools"

        def launch(*args, **options):
            env = dict(PATH=os.environ["PATH"], WINEPATH=existing, **options)
            return subprocess.check_output(["./ms365", *args], env=env,
                                           cwd=self.root, text=True).strip()

        self.assertEqual(launch("run", "powerpoint"), existing)
        dll.parent.mkdir(parents=True)
        dll.touch()
        expected = existing + ";Z:" + str(dll.parent).replace("/", "\\")
        self.assertEqual(launch("run", "powerpoint"), expected)
        self.assertEqual(launch("open", "powerpoint", str(deck)), expected)
        self.assertEqual(launch("run", "outlook"), expected)
        self.assertEqual(launch("run", "powerpoint", MS365_PPT_SENSOR_FIX="0"), existing)
        self.assertEqual(launch("run", "word"), existing)
        self.assertEqual(launch("exec", "reg.exe"), existing)

    def test_onenote_graphics_scope(self):
        # A fake upstream records the launcher environment without starting Wine.
        (self.prefix / ".ms365-classes").write_text("8-base")
        (self.root / "upstream/ms365.sh").write_text(
            'echo "$MS365_WAYLAND ${WINEDLLOVERRIDES:-default}"\n')
        pgrep = self.root / "tools/pgrep"
        pgrep.write_text("#!/bin/sh\nexit 1\n")
        pgrep.chmod(0o755)
        runner = next(line[3:] for line in (self.root / "versions.env").read_text().splitlines()
                      if line.startswith("GE="))
        dll = self.root / "runner" / runner / "files/lib/wine/x86_64-windows/d2d1.dll"
        dll.parent.mkdir(parents=True)
        dll.touch()

        def launch(app="onenote", **options):
            env = dict(PATH=os.environ["PATH"], WAYLAND_DISPLAY="wayland-test")
            env.update(options)
            return subprocess.check_output(["./ms365", "run", app], env=env,
                                           cwd=self.root, text=True).strip()

        self.assertEqual(launch(), "0 default")
        dll.with_suffix(".dll.orig").touch()
        self.assertEqual(launch(), "1 winemenubuilder.exe=d;d2d1=b")
        self.assertEqual(launch(MS365_WAYLAND="0"), "0 winemenubuilder.exe=d;d2d1=b")
        self.assertEqual(launch(WAYLAND_DISPLAY=""), "0 winemenubuilder.exe=d;d2d1=b")
        self.assertEqual(launch(MS365_ONENOTE_FIX="0"), "0 default")
        self.assertEqual(launch("word"), "0 default")
        self.assertEqual(launch("outlook"), "0 default")
        self.assertEqual(launch(WINEDLLOVERRIDES="custom=n"), "1 custom=n;d2d1=b")

    def test_onenote_text_install(self):
        (self.prefix / ".ms365-classes").write_text("8-base")
        (self.root / "upstream/ms365.sh").write_text('echo "$@" >> "$R/calls"\n')
        pgrep = self.root / "tools/pgrep"
        pgrep.write_text("#!/bin/sh\nexit 1\n")
        pgrep.chmod(0o755)
        source = self.root / "shims/ms365text.dll"
        source.parent.mkdir()
        source.write_bytes(b"first")
        dest = self.prefix / "drive_c/windows/system32/ms365text.dll"
        dest.parent.mkdir(parents=True)
        self.cli("run", "word")
        self.assertFalse(dest.exists())
        self.cli("run", "onenote")
        self.assertEqual(dest.read_bytes(), b"first")
        source.write_bytes(b"updated")
        self.cli("run", "onenote")
        self.assertEqual(dest.read_bytes(), b"updated")
        calls = (self.root / "calls").read_text()
        self.assertEqual(calls.count("exec reg add"), 1)
        self.assertIn("Windows.Data.Text.WordsSegmenter", calls)
        self.assertIn(r"C:\windows\system32\ms365text.dll", calls)
        self.cli("test-text")
        calls = (self.root / "calls").read_text()
        self.assertEqual(calls.count("exec reg add"), 2)
        self.assertTrue(calls.strip().endswith("/tools/word-segmenter-test.exe"))

    def test_roundtrip(self):
        self.cli("backup")
        key = self.cli("backups")
        self.reg.write_text("new")
        self.cli("rollback", key, "--yes")
        self.assertEqual(self.reg.read_text(), "before")
        self.assertTrue((self.prefix / "pfx").is_symlink())
        other, = set(self.cli("backups").splitlines()) - {key}
        self.assertEqual((self.root / "backups" / other / "prefix/system.reg").read_text(), "new")
        self.assertEqual((self.root / "backups").stat().st_mode & 0o077, 0)

    def test_refuse_unsafe_restore(self):
        self.cli("backup")
        key = self.cli("backups")
        self.cli("rollback", "../" + key, "--yes", fail=True)
        self.cli("rollback", key, fail=True)
        (self.root / "backups" / key / "versions.json").write_text("{}")
        self.cli("rollback", key, "--yes", fail=True)
        self.assertEqual(self.reg.read_text(), "before")

    def test_busy_prefix(self):
        process = subprocess.Popen(["sleep", "20"], env=dict(os.environ, WINEPREFIX=str(self.prefix / "pfx")))
        try:
            self.cli("backup", fail=True)
            self.assertFalse((self.root / "backups").exists())
        finally:
            process.terminate()
            process.wait()

    def test_repair(self):
        self.cli("repair")
        self.assertEqual((self.root / "called").read_text().strip(), "install fixup")
        self.assertEqual(len(self.cli("backups").splitlines()), 1)

    def test_backup_after_crash(self):
        locker = self.prefix / "drive_c/ProgramData/Microsoft/Office/ClickToRunPackageLocker"
        locker.parent.mkdir(parents=True)
        locker.touch()
        locker.chmod(0)
        self.cli("backup")
        key = self.cli("backups")
        locker.chmod(0)
        self.cli("rollback", key, "--yes")
        locker.chmod(0)
        self.cli("repair")
        self.assertEqual((self.root / "called").read_text().strip(), "install fixup")
        self.assertEqual(len(self.cli("backups").splitlines()), 3)

    def test_local_files_ignored(self):
        def git(*args):
            return subprocess.check_output(["git", *args], cwd=self.root, text=True)
        git("init", "-q", "-b", "main")
        for name in ("office-classes.reg", "local/start.sh", "runner/wine", "tools/debug.log",
                     "private/helper.py", "backups/prefix/user.reg", "patches/new.patch",
                     "patches/windows.web/local.c", "dl/archive", "other.txt"):
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        git("add", ".")
        self.assertEqual(set(git("ls-files").splitlines()),
                         {"ms365", "versions.env", "setup.sh", "tools/manage.py", ".gitignore"})
        git("-c", "user.name=Test", "-c", "user.email=test@example.invalid",
            "-c", "commit.gpgsign=false", "commit", "-qm", "test")
        self.cli("testing", "init", "--office-version", "16.0.12345.12345")
        target = self.root / "testing"
        self.assertFalse((target / "data").exists())
        self.assertIn("16.0.12345.12345", (target / "versions.env").read_text())
        self.assertNotIn("16.0.12345.12345", (self.root / "versions.env").read_text())
        self.cli("testing", "init", fail=True)
