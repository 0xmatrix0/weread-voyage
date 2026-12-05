"""Exercise KUAL entry points against simulated Kindle services."""

import json
import os
from pathlib import Path
import shutil
import signal
import sqlite3
import subprocess
import tempfile
import time
import unittest


SOURCE = Path(__file__).resolve().parents[1] / "extensions/weread-voyage"
APP_ID = "com.github.wereadvoyage.reader"
HOME_APP = "com.lab126.booklet.home"

MOCK_COMMAND = r'''#!/usr/bin/env python3
import os
from pathlib import Path
import signal
import subprocess
import sys
import time

name = Path(sys.argv[0]).name
args = sys.argv[1:]
root = Path(os.environ["TEST_ROOT"])
events = root / "events"
proc = root / "proc"

def event(message):
    with events.open("a") as log:
        log.write(message + "\n")

def get(path, default=""):
    try:
        return (root / path).read_text()
    except FileNotFoundError:
        return default

def put(path, value):
    (root / path).write_text(str(value))

def active_pid():
    try:
        pid = int(get("mesquite.pid"))
        os.kill(pid, 0)
        return pid
    except (OSError, ValueError):
        return None

if name == "setsid":
    try:
        os.setsid()
    except PermissionError:
        pass
    os.execvp(args[0], args)
elif name == "flock":
    import fcntl
    try:
        fcntl.flock(int(args[1]), fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        sys.exit(1)
elif name == "status":
    if get("gui") == "running":
        print("lab126_gui start/running, process 123")
    else:
        print("lab126_gui stop/waiting")
elif name == "stop":
    event("gui stop")
    put("gui", "stopped")
elif name == "start":
    event("gui start")
    put("gui", "running")
elif name == "eips":
    event("notice " + args[-1])
elif name == "lipc-get-prop":
    if args[1] == "state":
        print(get("power-state", "active"))
    elif args[1] == "activeApp":
        print(get("activeApp", "com.lab126.booklet.home"))
    elif args[1] == "activeAppPid":
        print(active_pid() or 0)
elif name == "lipc-set-prop":
    _, prop, value = args
    if prop == "start" and value == "app://com.github.wereadvoyage.reader":
        if os.environ.get("MOCK_MESQUITE") == "fail":
            event("mesquite start rejected")
            sys.exit(1)
        if not active_pid():
            process = subprocess.Popen(
                [os.environ["MOCK_MESQUITE_EXEC"], "-l", "com.github.wereadvoyage.reader"],
                stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL, start_new_session=True)
            put("mesquite.pid", process.pid)
            event("mesquite start")
        else:
            event("mesquite focus")
        put("activeApp", "com.github.wereadvoyage.reader")
    elif prop == "stop" and value == "com.github.wereadvoyage.reader":
        if active_pid():
            os.kill(active_pid(), signal.SIGTERM)
        event("mesquite stop")
        put("activeApp", "com.lab126.booklet.home")
    elif prop == "start" and value == "app://com.lab126.booklet.home":
        event("home")
        put("activeApp", "com.lab126.booklet.home")
elif name == "lipc-wait-event":
    cursor = 0
    event("power listening")
    while True:
        pending = get("power-events").splitlines()
        for line in pending[cursor:]:
            print(line, flush=True)
        cursor = len(pending)
        time.sleep(.05)
elif name == "pidof":
    if args[0] == "mesquite" and active_pid():
        print(active_pid())
elif name == "mesquite":
    event("mesquite running")
    pid_dir = proc / str(os.getpid())
    pid_dir.mkdir(exist_ok=True)
    (pid_dir / "cmdline").write_bytes(("/usr/bin/mesquite\0" + "\0".join(args) + "\0").encode())
    def terminate(signum, frame):
        (pid_dir / "cmdline").unlink(missing_ok=True)
        pid_dir.rmdir()
        (root / "mesquite.pid").unlink(missing_ok=True)
        event("mesquite terminated")
        sys.exit(0)
    signal.signal(signal.SIGTERM, terminate)
    while True:
        time.sleep(.05)
elif name == "weread-host":
    if args[0] == "--probe":
        event("gtk probe")
        sys.exit(0 if os.environ.get("MOCK_GTK") == "yes" else 1)
    def terminate(signum, frame):
        event("gtk terminated")
        sys.exit(0)
    signal.signal(signal.SIGTERM, terminate)
    signal.signal(signal.SIGUSR1, lambda s, f: event("gtk focus"))
    signal.signal(signal.SIGUSR2, lambda s, f: event("gtk power changed"))
    put("host.pid", os.getpid())
    event("gtk run " + args[args.index("--input") + 1])
    cookie = Path(args[args.index("--cookie-file") + 1])
    cookie.touch()
    Path(args[args.index("--ready-file") + 1]).touch()
    while True:
        if (root / "gtk-compatible.request").exists():
            event("gtk compatibility requested")
            sys.exit(75)
        if (root / "gtk-exit.request").exists():
            event("gtk normal exit")
            sys.exit(0)
        time.sleep(.05)
'''


@unittest.skipUnless(shutil.which("sqlite3"), "requires sqlite3 client")
class LauncherTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.app = self.root / "weread-voyage"
        self.app.mkdir()
        shutil.copytree(SOURCE / "bin", self.app / "bin")
        (self.app / "waf").mkdir()
        shutil.copyfile(SOURCE / "waf/config.xml", self.app / "waf/config.xml")
        (self.app / "native").mkdir()
        (self.app / "input").mkdir()
        (self.app / "input/pagepress.sh").write_text(
            '#!/bin/sh\nprintf "input %s\\n" "$1" >> "$TEST_ROOT/events"\n'
        )
        self.mocks = self.root / "commands"
        self.mocks.mkdir()
        self.command_file = self.mocks / "mock.py"
        self.command_file.write_text(MOCK_COMMAND)
        self.command_file.chmod(0o755)
        for name in (
            "setsid", "flock", "status", "stop", "start", "lipc-get-prop",
            "lipc-set-prop", "lipc-wait-event", "pidof", "eips", "mesquite",
        ):
            (self.mocks / name).symlink_to(self.command_file)
        (self.app / "native/weread-host").symlink_to(self.command_file)
        self.run_dir = self.root / "run"
        self.session = self.run_dir / "session"
        self.db = self.root / "appreg.db"
        self.data = self.root / "private" / "weread-voyage"
        self.env = {
            **os.environ,
            "PATH": str(self.mocks) + os.pathsep + os.environ["PATH"],
            "TEST_ROOT": str(self.root),
            "WEREAD_RUN_DIR": str(self.run_dir),
            "WEREAD_DATA_DIR": str(self.data),
            "WEREAD_APPREG": str(self.db),
            "WEREAD_PROC_DIR": str(self.root / "proc"),
            "WEREAD_POLL_SECONDS": ".1",
            "WEREAD_START_TIMEOUT": "25",
            "WEREAD_MESQUITE": str(self.mocks / "mesquite"),
            "MOCK_MESQUITE_EXEC": str(self.mocks / "mesquite"),
            "MOCK_GTK": "yes",
        }
        (self.root / "proc").mkdir()
        (self.root / "gui").write_text("running")
        (self.root / "events").touch()
        with sqlite3.connect(self.db) as connection:
            connection.executescript("""
                CREATE TABLE handlerIds (handlerId TEXT PRIMARY KEY);
                CREATE TABLE properties (
                    handlerId TEXT, name TEXT, value TEXT,
                    PRIMARY KEY (handlerId, name)
                );
                INSERT INTO handlerIds VALUES ('other.app');
                INSERT INTO properties VALUES ('other.app', 'command', 'unchanged');
            """)

    def tearDown(self):
        if self.session.exists():
            try:
                self.run_script("exit.sh", "--recover-only")
            except (subprocess.SubprocessError, OSError):
                pass
        self.temp.cleanup()

    def run_script(self, name, *args, check=True):
        return subprocess.run(
            ["sh", str(self.app / "bin" / name), *args], env=self.env,
            capture_output=True, text=True, check=check, timeout=50,
        )

    def events(self):
        return (self.root / "events").read_text().splitlines()

    def wait_for(self, condition, seconds=15):
        deadline = time.monotonic() + seconds
        while not condition():
            if time.monotonic() >= deadline:
                self.fail(f"condition timed out; events={self.events()}")
            time.sleep(.05)

    def ready(self):
        self.wait_for(lambda: "input enable" in self.events())

    def completed(self):
        self.wait_for(lambda: "home" in self.events() and not self.session.exists())

    def test_menu_groups_three_actions(self):
        items = json.loads((SOURCE / "menu.json").read_text())["items"]
        self.assertEqual(len(items), 1)
        self.assertEqual(items[0]["name"], "页航")
        self.assertEqual(
            [item["name"] for item in items[0]["items"]],
            ["打开微信读书", "no framework", "Exit · 返回首页"],
        )

    def test_normal_gtk_duplicate_focus_and_exit(self):
        self.run_script("launch.sh", "normal")
        self.ready()
        self.run_script("launch.sh", "no-framework")
        self.wait_for(lambda: "gtk focus" in self.events())
        self.assertEqual(self.events().count("gtk run system"), 1)
        self.assertNotIn("gui stop", self.events())
        self.run_script("exit.sh")
        self.completed()
        self.assertIn("input restore", self.events())
        self.assertIn("gtk terminated", self.events())

    def test_no_framework_restores_gui_after_supervisor_death(self):
        self.run_script("launch.sh", "no-framework")
        self.ready()
        self.assertEqual((self.root / "gui").read_text(), "stopped")
        owner_pid = int((self.session / "owner").read_text().split(":", 1)[0])
        os.kill(owner_pid, signal.SIGKILL)
        self.completed()
        self.assertIn("gtk terminated", self.events())
        self.assertLess(self.events().index("input restore"), self.events().index("gui start"))
        self.assertEqual((self.root / "gui").read_text(), "running")

    def test_manual_recovery_when_both_monitors_die(self):
        self.run_script("launch.sh", "no-framework")
        self.ready()
        watchdog_pid = int((self.session / "watchdog").read_text().split(":", 1)[0])
        owner_pid = int((self.session / "owner").read_text().split(":", 1)[0])
        os.kill(watchdog_pid, signal.SIGKILL)
        os.kill(owner_pid, signal.SIGKILL)
        self.run_script("exit.sh", "--recover-only")
        self.completed()
        self.assertIn("gtk terminated", self.events())
        self.assertIn("input restore", self.events())
        self.assertEqual((self.root / "gui").read_text(), "running")

    def test_gtk_explicit_compatibility_keeps_no_framework_session(self):
        self.run_script("launch.sh", "no-framework")
        self.ready()
        self.assertEqual((self.root / "gui").read_text(), "stopped")
        (self.root / "gtk-compatible.request").touch()
        self.wait_for(lambda: self.events().count("input enable") == 2)
        self.assertEqual((self.session / "backend").read_text().strip(), "mesquite")
        self.assertEqual(self.events().count("gtk run system"), 1)
        self.assertEqual(self.events().count("mesquite start"), 1)
        self.assertNotIn("gui start", self.events())
        self.assertNotIn("home", self.events())
        self.run_script("exit.sh")
        self.completed()
        self.assertEqual(self.events().count("gui start"), 1)

    def test_gtk_explicit_compatibility_failure_restores_gui(self):
        self.env["MOCK_MESQUITE"] = "fail"
        self.run_script("launch.sh", "no-framework")
        self.ready()
        (self.root / "gtk-compatible.request").touch()
        self.completed()
        self.assertEqual(self.events().count("mesquite start rejected"), 1)
        self.assertEqual(self.events().count("gtk run system"), 1)
        self.assertEqual((self.root / "gui").read_text(), "running")

    def test_gtk_normal_child_exit_does_not_fallback(self):
        self.run_script("launch.sh", "normal")
        self.ready()
        (self.root / "gtk-exit.request").touch()
        self.completed()
        self.assertIn("gtk normal exit", self.events())
        self.assertNotIn("mesquite start", self.events())

    def test_no_framework_launch_failure_restores_gui(self):
        self.env["MOCK_GTK"] = "no"
        self.env["MOCK_MESQUITE"] = "fail"
        self.run_script("launch.sh", "no-framework")
        self.completed()
        self.assertIn("gui stop", self.events())
        self.assertIn("gui start", self.events())
        self.assertIn("mesquite start rejected", self.events())

    def test_mesquite_registry_process_and_uninstall_marker(self):
        self.env["MOCK_GTK"] = "no"
        self.run_script("launch.sh", "normal")
        self.ready()
        with sqlite3.connect(self.db) as connection:
            properties = dict(connection.execute(
                "SELECT name,value FROM properties WHERE handlerId=?", (APP_ID,)
            ))
        self.assertIn("-l " + APP_ID, properties["command"])
        self.assertEqual(properties["whisper-touch"], "supported")

        self.run_script("launch.sh", "normal")
        self.wait_for(lambda: "mesquite focus" in self.events())
        self.assertEqual(self.events().count("mesquite start"), 1)
        (self.app / "uninstall.request").touch()
        self.run_script("exit.sh")
        self.completed()
        self.assertIn("mesquite terminated", self.events())
        self.assertFalse((self.app / "uninstall.request").exists())
        with sqlite3.connect(self.db) as connection:
            self.assertEqual(
                connection.execute("SELECT * FROM handlerIds").fetchall(),
                [("other.app",)],
            )
            self.assertEqual(
                connection.execute("SELECT * FROM properties").fetchall(),
                [("other.app", "command", "unchanged")],
            )

    def test_uninstall_removes_only_private_certificate_cache(self):
        stock = self.root / "stock" / "certman"
        stock.mkdir(parents=True)
        (stock / "revoked.db").write_text("system")
        cache = self.data / "certman"
        cache.mkdir(parents=True)
        (cache / "private.db").write_text("private")
        (cache / "nested-link").symlink_to(stock, target_is_directory=True)
        (self.data / "cookies.txt").write_text("cookie")
        self.run_script("uninstall.sh")
        self.assertFalse(self.data.exists())
        self.assertEqual((stock / "revoked.db").read_text(), "system")

    def test_uninstall_unlinks_cache_symlink_without_following_it(self):
        stock = self.root / "stock" / "certman"
        stock.mkdir(parents=True)
        (stock / "revoked.db").write_text("system")
        self.data.mkdir(parents=True)
        (self.data / "certman").symlink_to(stock, target_is_directory=True)
        self.run_script("uninstall.sh")
        self.assertFalse(self.data.exists())
        self.assertEqual((stock / "revoked.db").read_text(), "system")

    def test_uninstall_rejects_data_parent_symlink(self):
        stock = self.root / "stock"
        (stock / "certman").mkdir(parents=True)
        (stock / "certman/revoked.db").write_text("system")
        (stock / "cookies.txt").write_text("system-cookie")
        self.data.parent.mkdir()
        self.data.symlink_to(stock, target_is_directory=True)
        result = self.run_script("uninstall.sh", check=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertTrue((self.app / "uninstall.request").exists())
        self.assertTrue(self.data.is_symlink())
        self.assertEqual((stock / "certman/revoked.db").read_text(), "system")
        self.assertEqual((stock / "cookies.txt").read_text(), "system-cookie")

    def test_uninstall_rejects_broader_data_parent(self):
        stock = self.root / "stock"
        (stock / "certman").mkdir(parents=True)
        (stock / "certman/revoked.db").write_text("system")
        self.env["WEREAD_DATA_DIR"] = str(stock)
        result = self.run_script("uninstall.sh", check=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertTrue((self.app / "uninstall.request").exists())
        self.assertEqual((stock / "certman/revoked.db").read_text(), "system")

    def test_power_events_restore_input_and_request_emergency_exit(self):
        self.run_script("launch.sh", "normal")
        self.ready()
        awake = self.session / "pagepress.awake"
        self.wait_for(awake.exists)
        queue = self.root / "power-events"
        queue.write_text("goingToScreenSaver 2\n")
        self.wait_for(lambda: not awake.exists())
        with queue.open("a") as stream:
            stream.write("readyToSuspend 0\noutOfScreenSaver 1\n")
        self.wait_for(awake.exists)
        with queue.open("a") as stream:
            stream.write("PowerButtonQuickPress\n" * 3)
        self.completed()
        self.assertIn("gtk power changed", self.events())
        self.assertIn("gtk terminated", self.events())

    def test_power_watcher_loss_disables_mapped_grab(self):
        self.run_script("launch.sh", "normal")
        self.ready()
        awake = self.session / "pagepress.awake"
        self.wait_for(awake.exists)
        watcher_pid = int((self.session / "power_watcher").read_text().split(":", 1)[0])
        os.kill(watcher_pid, signal.SIGKILL)
        self.wait_for(lambda: not awake.exists())
        self.wait_for(lambda: "gtk power changed" in self.events())
        self.run_script("exit.sh")
        self.completed()

    def test_gui_already_stopped_is_not_restarted(self):
        (self.root / "gui").write_text("stopped")
        self.run_script("launch.sh", "no-framework")
        self.ready()
        self.run_script("exit.sh")
        self.completed()
        self.assertNotIn("gui stop", self.events())
        self.assertNotIn("gui start", self.events())
        self.assertEqual((self.root / "gui").read_text(), "stopped")

    def test_input_mode_and_cookie_persist_across_modes(self):
        (self.app / "pagepress.mode").write_text("mapped\n")
        self.run_script("launch.sh", "no-framework")
        self.ready()
        self.run_script("exit.sh")
        self.completed()
        cookie = self.data / "cookies.txt"
        cookie.write_text("test-cookie")
        self.run_script("launch.sh", "normal")
        self.wait_for(lambda: self.events().count("input enable") == 2)
        self.run_script("exit.sh")
        self.completed()
        self.assertEqual(cookie.read_text(), "test-cookie")
        self.assertEqual(self.events().count("gtk run adapter"), 2)
        self.assertIn("pagePressMode: 'mapped'", (self.app / "waf/runtime-config.js").read_text())


if __name__ == "__main__":
    unittest.main()
