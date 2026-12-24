"""Manage local Wine prefixes separately from the portable source tree."""
import argparse
import ctypes
import fcntl
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from datetime import datetime, timezone
from uuid import uuid4

ROOT = Path(__file__).resolve().parents[1]
ID = re.compile(r"[0-9]{8}T[0-9]{6}Z-[a-f0-9]{8}")


def run(*cmd, **kwargs):
    return subprocess.run(cmd, cwd=ROOT, check=True, **kwargs)


def version():
    return dict(line.split("=", 1) for line in (ROOT / "versions.env").read_text().splitlines()
                if line and not line.startswith("#"))


def doctor():
    v = version()
    problems = []
    print(f"Office target {v['OFFICE_BUILD']}   Runner {v['GE']}   umu {v['UMU']}")
    for tool in ("git", "flock", "pgrep", "curl", "podman", "patch", "unzip"):
        if not shutil.which(tool):
            problems.append(f"Missing command {tool}")
    upstream = ROOT / "upstream"
    if not (upstream / ".git").is_dir():
        problems.append("Run ./setup.sh upstream to fetch the installer.")
    elif (run("git", "-C", upstream, "rev-parse", "HEAD", capture_output=True,
              text=True).stdout.strip() != v["UPSTREAM_REV"] or
          run("git", "-C", upstream, "status", "--porcelain", capture_output=True).stdout):
        problems.append("Upstream revision differs or has local changes")
    for item in (f"runner/{v['GE']}/proton", "runner/umu/umu-run", "runner/zig/zig",
                 f"runner/{v['GE']}/protonfixes/files/bin/winetricks",
                 "shims/d2d1.dll", "shims/ole32.dll", "shims/sppc.dll", "shims/ms365uia.dll",
                 "shims/ms365text.dll", "tools/word-segmenter-test.exe", "shims/ms365toast.dll",
                 "shims/powerpoint/mfsensorgroup.dll",
                 "tools/outlook-redraw.exe", "data/prefix/pfx/system.reg"):
        if not (ROOT / item).is_file():
            problems.append(f"Missing {item}")
    office = ROOT / "data/prefix/pfx/drive_c/Program Files/Microsoft Office/root/Office16"
    if (ROOT / "data/prefix/pfx/system.reg").is_file() and not any(
            (office / f"{app}.EXE").is_file() for app in ("WINWORD", "EXCEL", "POWERPNT", "OUTLOOK", "ONENOTE")):
        problems.append("Office is not installed. Run ./ms365 install")
    wine = ROOT / "runner" / v["GE"] / "files/lib/wine"
    if not all((wine / f"x86_64-unix/{name}.so.orig").is_file() for name in ("win32u", "winex11")):
        problems.append("Patched Wine libraries missing. Run ./setup.sh wayland")
    d2d = wine / "x86_64-windows/d2d1.dll"
    if not d2d.is_file() or not (ROOT / "runner" / v["GE"] / ".ms365-d2d1-effects").is_file():
        print("Direct2D fix for OneNote and PowerPoint missing. Run ./setup.sh onenote after preparing Wine.")
    elif not (wine / "x86_64-unix/winewayland.so.orig").is_file():
        print("OneNote needs the patched Wayland driver. Run ./setup.sh wayland.")
    else:
        print("OneNote graphics libraries installed")
    if not (ROOT / "office-classes.reg").is_file():
        print("Local COM registrations are missing. Some Outlook features may be unavailable.")
    for reason in problems:
        print(reason)
    if not problems:
        print("Basic checks passed")
    return int(bool(problems))


def check_prefix(path):
    if path.is_symlink() or not path.is_dir() or path.resolve() != path:
        raise ValueError(f"Expected a local profile in {path}")
    if not (path / "system.reg").is_file() or (path / "pfx").resolve() != path:
        raise ValueError("Unsupported layout. Expected system.reg and pfx -> .")


def check_idle(prefix):
    for proc in Path("/proc").glob("[0-9]*"):
        try:
            if proc.stat().st_uid != os.getuid():
                continue
            for key in (proc / "environ").read_bytes().split(b"\0"):
                if key.startswith(b"WINEPREFIX=") and Path(os.fsdecode(key[11:])).resolve() == prefix:
                    raise ValueError("Wine is still active. Close Office first.")
        except (FileNotFoundError, ProcessLookupError, PermissionError):
            continue


def copy_prefix(src, dest):
    run("cp", "-a", "--reflink=auto", "--", src, dest)
    check_prefix(dest)


def backup(prefix, base):
    key = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ-") + uuid4().hex[:8]
    with tempfile.TemporaryDirectory(dir=base) as tmp:
        stage = Path(tmp)
        copy_prefix(prefix, stage / "prefix")
        check_idle(prefix)
        (stage / "versions.json").write_text(json.dumps(version(), indent=2))
        stage.rename(base / key)
    print(f"Backup {key}", flush=True)
    return key


def exchange(a, b):
    # Linux renameat2 exchanges both directories atomically.
    libc = ctypes.CDLL(None, use_errno=True)
    if libc.renameat2(-100, os.fsencode(a), -100, os.fsencode(b), 2):
        raise OSError(ctypes.get_errno(), "Failed to exchange prefixes atomically")


def maintain(args):
    prefix, base = ROOT / "data/prefix", ROOT / "backups"
    if base.is_symlink():
        raise ValueError("Refusing a symbolic link as the backup directory")
    if args.cmd == "backups":
        if base.exists():
            for item in sorted(base.iterdir()):
                if ID.fullmatch(item.name) and not item.is_symlink() and (item / "versions.json").is_file():
                    print(item.name)
        return
    lock = os.open(ROOT, os.O_RDONLY | os.O_DIRECTORY)
    try:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise ValueError("Office or another maintenance task is running") from None
        check_prefix(prefix)
        check_idle(prefix)
        # Office usually leaves this file without any permissions. The copy could not read it.
        locker = prefix / "drive_c/ProgramData/Microsoft/Office/ClickToRunPackageLocker"
        if locker.is_file() and not locker.is_symlink() and not os.access(locker, os.R_OK):
            locker.chmod(0o770)
        base.mkdir(mode=0o700, exist_ok=True)
        if args.cmd == "rollback":
            if not ID.fullmatch(args.id):
                raise ValueError("Invalid backup ID")
            source = base / args.id
            check_prefix(source / "prefix")
            if json.loads((source / "versions.json").read_text()) != version():
                raise ValueError("Match versions.env and the installed runner to this backup first")
            with tempfile.TemporaryDirectory(dir=prefix.parent) as tmp:
                restored = Path(tmp) / "prefix"
                copy_prefix(source / "prefix", restored)
                backup(prefix, base)
                check_idle(prefix)
                exchange(prefix, restored)
            print(f"Restored {args.id}")
        else:
            backup(prefix, base)
            if args.cmd == "repair":
                # Keep the exclusive lock until post-install steps finish.
                run(ROOT / "ms365", "install", "fixup", pass_fds=(lock,),
                    env=dict(os.environ, MS365_REPAIR_FD=str(lock)))
    finally:
        os.close(lock)


def testing(build):
    target = ROOT / "testing"
    if target.exists() or target.is_symlink() or (ROOT / ".testing").exists():
        raise ValueError("A testing checkout exists or this is already a testing checkout")
    if build and not re.fullmatch(r"16\.0\.[0-9]{4,6}\.[0-9]{4,6}", build):
        raise ValueError("Expected an Office build such as 16.0.20625.20206")
    if run("git", "status", "--porcelain", capture_output=True).stdout:
        raise ValueError("Review and commit pending source changes first")
    with tempfile.TemporaryDirectory(dir=ROOT) as tmp:
        dest = Path(tmp) / "checkout"
        run("git", "clone", "--quiet", "--no-local", "--depth=1", ROOT, dest)
        run("git", "-C", dest, "remote", "remove", "origin")
        (dest / ".testing").touch()
        if build:
            v = dest / "versions.env"
            v.write_text(re.sub(r"(?m)^OFFICE_BUILD=.*$", "OFFICE_BUILD=" + build, v.read_text()))
        dest.rename(target)
    print("Created testing/. Run cd testing && ./setup.sh all")


def main():
    parser = argparse.ArgumentParser(prog="./ms365", description="Local Office maintenance")
    sub = parser.add_subparsers(dest="cmd", required=True)
    for name, description in (
        ("doctor", "Check the installation"), ("test", "Run offline tests"),
        ("backup", "Back up the stopped prefix locally"), ("backups", "List local backups"),
        ("repair", "Back up the prefix and rerun post-install steps")):
        sub.add_parser(name, help=description)
    p = sub.add_parser("rollback", help="Back up the current prefix and restore a snapshot atomically")
    p.add_argument("id")
    p.add_argument("--yes", action="store_true", required=True)
    p = sub.add_parser("testing", help="Create an isolated checkout of HEAD in testing/")
    p.add_argument("init", choices=["init"])
    p.add_argument("--office-version")
    args = parser.parse_args()
    if args.cmd == "doctor":
        return doctor()
    if args.cmd == "test":
        for script in ("ms365", "setup.sh"):
            run("bash", "-n", script)
        run(sys.executable, "patches/winex11-workarea-check.py")
        run(sys.executable, "-m", "unittest", "discover", "-s", "tests", "-v")
    elif args.cmd == "testing":
        testing(args.office_version)
    else:
        maintain(args)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
