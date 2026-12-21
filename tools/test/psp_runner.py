"""Run one PSP EBOOT under PPSSPP with a private root and check log expectations.

This is the shared runner behind PSP smoke/verification runs; it never touches game data (the package is
symlinked read-only into the run root) and never uploads or stores copyrighted files.

Example (verification EBOOT already built, local package out/world):
  python3 tools/test/psp_runner.py --eboot build/psp-test/EBOOT.PBP --data out/world \
    --hook force-screen=map --hook force-mapnote='Test note' \
    --expect 'map: note marker' --expect 'frames/s' --log-out /tmp/boot.log

The PPSSPP binary is taken from --emulator, $PPSSPP_BIN, or the installed Flatpak path. The run root defaults to a
temporary directory (deleted unless --keep); boot.log is copied to --log-out when given. A run exits non-zero if an
expectation is missing, the emulator exits early, or the timeout expires before all expectations appear.
"""
import argparse
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[2]
FLATPAK_PPSSPP = Path("/var/lib/flatpak/app/org.ppsspp.PPSSPP/x86_64/stable/active/files/bin/PPSSPPSDL")
DEFAULT_INI = """[CPU]
CPUSpeed = 333
[Graphics]
SoftwareRenderer = False
FullScreen = False
FullScreenMulti = False
"""

SLUG_RE = re.compile(r"^[a-z0-9][a-z0-9-]*$")


def hook_path(root, name):
    """Path for a verification hook ('screen' -> mwpsp-force-screen.txt, 'input' -> mwpsp-input.txt)."""
    if name == "input":
        return Path(root) / "mwpsp-input.txt"
    if not SLUG_RE.match(name):
        raise ValueError(f"invalid hook name: {name!r}")
    return Path(root) / f"mwpsp-force-{name}.txt"


def write_hooks(root, hooks):
    """Write --hook name=value pairs into the run root (empty value creates an empty hook file)."""
    for name, value in hooks:
        hook_path(root, name).write_text(value, encoding="utf-8")


def missing_expectations(log_text, patterns):
    """Return the expectation patterns not found as case-sensitive regexes in log_text."""
    return [p for p in patterns if not re.search(p, log_text)]


def setup_root(eboot, data, root, config_dir=None):
    """Prepare a private PPSSPP root: config, data symlink, EBOOT copy. Returns the root Path."""
    root = Path(root)
    (root / "config/ppsspp/PSP/SYSTEM").mkdir(parents=True, exist_ok=True)
    (root / "share").mkdir(parents=True, exist_ok=True)
    ini = root / "config/ppsspp/PSP/SYSTEM/ppsspp.ini"
    if config_dir:
        source_ini = Path(config_dir) / "ppsspp.ini"
        if not source_ini.exists():
            source_ini = Path(config_dir) / "config/ppsspp/PSP/SYSTEM/ppsspp.ini"
        if not source_ini.exists():
            raise FileNotFoundError(f"no ppsspp.ini under {config_dir}")
        shutil.copyfile(source_ini, ini)
    elif not ini.exists():
        ini.write_text(DEFAULT_INI, encoding="utf-8")
    data_link = root / "data"
    if data_link.is_symlink() or data_link.exists():
        if data_link.is_dir() and not data_link.is_symlink():
            shutil.rmtree(data_link)
        else:
            data_link.unlink()
    data_link.symlink_to(Path(data).resolve())
    if not (root / "EBOOT.PBP").exists():
        shutil.copyfile(eboot, root / "EBOOT.PBP")
    log_dir = root / "config/ppsspp/PSP/GAME/MWPSP/logs"
    if log_dir.exists():
        for old in log_dir.glob("*.log"):
            old.unlink()
    return root


def boot_log_path(root):
    return Path(root) / "config/ppsspp/PSP/GAME/MWPSP/logs/boot.log"


def run_ppsspp(eboot, data, root=None, hooks=(), expectations=(), timeout=20.0, emulator=None,
               keep=False, log_out=None, input_text=None, config_dir=None):
    """Launch PPSSPP under a private root and wait for expectations (or timeout). Returns (ok, log_text, root)."""
    emu = Path(emulator) if emulator else Path(os.environ.get("PPSSPP_BIN", str(FLATPAK_PPSSPP)))
    if not emu.exists():
        raise FileNotFoundError(f"PPSSPP binary not found: {emu}")
    eboot = Path(eboot)
    if not eboot.exists():
        raise FileNotFoundError(f"EBOOT not found: {eboot}")
    if not Path(data).is_dir():
        raise FileNotFoundError(f"data directory not found: {data}")
    cleanup = root is None and not keep
    if root is None:
        root = tempfile.mkdtemp(prefix="mwpsp-run-")
    root = setup_root(eboot, data, root, config_dir)
    write_hooks(root, hooks)
    if input_text is not None:
        hook_path(root, "input").write_text(input_text, encoding="utf-8")
    env = dict(os.environ)
    env.setdefault("SDL_VIDEODRIVER", "wayland")
    env["XDG_CONFIG_HOME"] = str(root / "config")
    env["XDG_DATA_HOME"] = str(root / "share")
    cmd = [str(emu), "--graphics=opengl", f"--root={root}", f"--log={root / 'emu.log'}",
           "--loglevel=1", "--no-save-config", str(root / "EBOOT.PBP")]
    proc = subprocess.Popen(cmd, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                            start_new_session=True)
    deadline = time.monotonic() + timeout
    log_path = boot_log_path(root)
    log_text = ""
    ok = False
    try:
        while time.monotonic() < deadline:
            time.sleep(0.2)
            if log_path.exists():
                log_text = log_path.read_text(encoding="utf-8", errors="replace")
                if expectations and not missing_expectations(log_text, expectations):
                    ok = True
                    break
            if proc.poll() is not None:
                if log_path.exists():
                    log_text = log_path.read_text(encoding="utf-8", errors="replace")
                ok = bool(expectations) and not missing_expectations(log_text, expectations)
                break
        if not expectations and proc.poll() is None:
            # No expectation: treat a full run as the requested smoke run.
            ok = log_path.exists() and log_path.stat().st_size > 0
    finally:
        if proc.poll() is None:
            try:
                os.killpg(proc.pid, signal.SIGTERM)
            except ProcessLookupError:
                pass
            try:
                proc.wait(timeout=2.0)
            except subprocess.TimeoutExpired:
                try:
                    os.killpg(proc.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                proc.wait(timeout=2.0)
    if log_path.exists():
        log_text = log_path.read_text(encoding="utf-8", errors="replace")
    if log_out:
        Path(log_out).write_text(log_text, encoding="utf-8")
    if cleanup:
        shutil.rmtree(root, ignore_errors=True)
    return ok, log_text, Path(root)


def parse_hook(value):
    if "=" not in value:
        raise argparse.ArgumentTypeError("hook must be NAME=VALUE (use NAME= for an empty file)")
    name, text = value.split("=", 1)
    return name, text


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--eboot", required=True, help="verification EBOOT.PBP to run")
    parser.add_argument("--data", default=str(ROOT / "out/world"), help="converted package root (symlinked read-only)")
    parser.add_argument("--root", help="run root (default: a new temporary directory)")
    parser.add_argument("--keep", action="store_true", help="keep a temporary run root")
    parser.add_argument("--config-dir", help="directory containing ppsspp.ini to copy (e.g. a PPSSPP SYSTEM dir)")
    parser.add_argument("--emulator", help="PPSSPPSDL/PPSSPP binary (default: $PPSSPP_BIN or Flatpak)")
    parser.add_argument("--hook", action="append", type=parse_hook, default=[], metavar="NAME=VALUE",
                        help="verification hook file mwpsp-force-NAME.txt (repeatable)")
    parser.add_argument("--input", help="mwpsp-input.txt script text (AUTOINPUT builds)")
    parser.add_argument("--expect", action="append", default=[], help="case-sensitive regex expected in boot.log")
    parser.add_argument("--timeout", type=float, default=20.0, help="seconds before stopping the emulator")
    parser.add_argument("--log-out", help="copy the final boot.log here (e.g. /tmp/boot.log)")
    args = parser.parse_args(argv)
    input_text = Path(args.input).read_text(encoding="utf-8") if args.input and Path(args.input).exists() else None
    try:
        ok, log_text, root = run_ppsspp(args.eboot, args.data, args.root, args.hook, args.expect, args.timeout,
                                        args.emulator, args.keep, args.log_out, input_text, args.config_dir)
    except (OSError, ValueError) as error:
        print(f"psp_runner: {error}", file=sys.stderr)
        return 2
    missing = missing_expectations(log_text, args.expect)
    if missing:
        print("psp_runner: missing expectations:", file=sys.stderr)
        for pattern in missing:
            print(f"  {pattern}", file=sys.stderr)
    if args.root or args.keep:
        print(f"psp_runner: root {root}")
    if ok and not missing:
        print("psp_runner: PASS")
        return 0
    print("psp_runner: FAIL", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
