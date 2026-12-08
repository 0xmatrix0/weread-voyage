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
import shlex
import sqlite3
import subprocess
import sys
import time
from urllib.parse import urlsplit, unquote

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
elif name == "ps":
    # Delay only the newly spawned GUI-operation child's identity lookup.
    # If stop runs before that identity is durable, a late stop can undo
    # watchdog recovery after killing the supervisor in this window.
    if os.environ.get("MOCK_DELAY_GATE") == "yes" and "-p" in args:
        target = args[args.index("-p") + 1]
        session = Path(os.environ["WEREAD_RUN_DIR"]) / "session"
        try:
            owner = (session / "owner").read_text().split(":", 1)[0]
            ppid = subprocess.check_output(
                [os.environ["REAL_PS"], "-o", "ppid=", "-p", target],
                text=True, stderr=subprocess.DEVNULL).strip()
            if (ppid == owner and (session / "gui_restore").exists()
                    and not (session / "operation").exists()
                    and not (root / "gate.delay").exists()):
                put("gate.delay", target)
                time.sleep(4)
        except (FileNotFoundError, subprocess.SubprocessError):
            pass
    os.execv(os.environ["REAL_PS"], [os.environ["REAL_PS"], *args])
elif name == "status":
    if get("gui") == "running":
        print("lab126_gui start/running, process 123")
    else:
        print("lab126_gui stop/waiting")
elif name == "stop":
    event("gui stop")
    put("gui", "stopped")
    (root / "framework.ready").unlink(missing_ok=True)
elif name == "start":
    event("gui start")
    put("gui", "running")
    put("framework.ready_at", time.time() + float(os.environ.get("MOCK_FRAMEWORK_DELAY", "0")))
elif name == "eips":
    event("notice " + args[-1])
elif name == "lipc-get-prop":
    if args[0] == "-i":
        args = args[1:]
    if args[1] == "frameworkStarted":
        if os.environ.get("MOCK_FRAMEWORK_UNAVAILABLE") == "yes":
            sys.exit(1)
        ready = get("gui") == "running" and time.time() >= float(get("framework.ready_at", "0"))
        if ready and not (root / "framework.ready").exists():
            put("framework.ready", "yes")
            event("framework ready")
        print(1 if ready else 0)
    elif args[1] == "state":
        print(get("power-state", "active"))
    elif args[1] == "activeApp":
        print(get("activeApp", "com.lab126.booklet.home"))
    elif args[1] == "activeAppPid":
        print(active_pid() or 0)
elif name == "lipc-set-prop":
    if args[0] == "-s":
        args = args[1:]
    service, prop, value = args
    if service == "com.lab126.pillow" and prop == "customDialog":
        event("quick settings dispatch")
        put("quick-settings.payload", value)
        if get("quick-settings.behavior") == "fail":
            sys.exit(1)
        sys.exit(0)
    if prop == "start" and value == "app://com.github.wereadvoyage.reader":
        if os.environ.get("MOCK_REQUIRE_FRAMEWORK") == "yes" and (
                get("gui") != "running" or time.time() < float(get("framework.ready_at", "0"))):
            event("mesquite attempted before framework")
            sys.exit(1)
        if os.environ.get("MOCK_MESQUITE") == "fail":
            event("mesquite start rejected")
            sys.exit(1)
        if not active_pid():
            with sqlite3.connect(os.environ["WEREAD_APPREG"]) as connection:
                registered = connection.execute(
                    "SELECT value FROM properties WHERE handlerId=? AND name='command'",
                    ("com.github.wereadvoyage.reader",)).fetchone()[0]
            process = subprocess.Popen(
                shlex.split(registered),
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
    config_uri = args[args.index("-c") + 1]
    if not config_uri.startswith("file:///"):
        event("mesquite rejected bare config path")
        sys.exit(2)
    docroot = Path(unquote(urlsplit(config_uri).path))
    put("mesquite.docroot", str(docroot))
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
        request = root / "mesquite-resource.request"
        if request.exists():
            # Exercise local header/error access after the USB application
            # tree has disappeared, using the registered document root.
            for resource in ("header.html", "error.html", "shell.css"):
                if (docroot / resource).read_text():
                    event("mesquite read " + resource)
            request.unlink(missing_ok=True)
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
    put("host.mode", args[args.index("--mode") + 1])
    if "--quick-settings-helper" in args:
        put("host.quick-settings-helper", args[args.index("--quick-settings-helper") + 1])
    put("host.preference-file", args[args.index("--pagepress-preference-file") + 1])
    event("gtk run " + args[args.index("--input") + 1])
    ready_file = Path(args[args.index("--ready-file") + 1])
    stage = Path(str(ready_file) + ".stage")
    if os.environ.get("MOCK_GTK_RUN_EXIT"):
        stage.write_text(os.environ.get("MOCK_GTK_START_STAGE", "certman"))
        event("gtk startup exited")
        sys.exit(int(os.environ["MOCK_GTK_RUN_EXIT"]))
    cookie = Path(args[args.index("--cookie-file") + 1])
    cookie.touch()
    stage.write_text("site-load")
    ready_file.touch()
    while True:
        if (root / "gtk-crash.request").exists():
            event("gtk runtime crashed")
            sys.exit(139)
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
        shutil.copytree(SOURCE / "waf", self.app / "waf")
        (self.app / "native").mkdir()
        (self.app / "input").mkdir()
        (self.app / "input/pagepress.sh").write_text(
            '#!/bin/sh\nprintf "input %s\\n" "$1" >> "$TEST_ROOT/events"\n'
            'case "$1" in preference|enable)\n'
            '  value=$(cat "$TEST_ROOT/pagepress-preference" 2>/dev/null) || value=enabled\n'
            '  printf "%s\\n" "$value" > "$2/pagepress.preference"\n'
            ';; esac\n'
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
        self.waf = self.root / "weread-voyage-ui" / APP_ID
        self.data = self.root / "private" / "weread-voyage"
        self.env = {
            **os.environ,
            "PATH": str(self.mocks) + os.pathsep + os.environ["PATH"],
            "TEST_ROOT": str(self.root),
            "WEREAD_RUN_DIR": str(self.run_dir),
            "WEREAD_DATA_DIR": str(self.data),
            "WEREAD_APPREG": str(self.db),
            "WEREAD_WAF_DIR": str(self.waf),
            "WEREAD_PROC_DIR": str(self.root / "proc"),
            "REAL_PS": shutil.which("ps"),
            "WEREAD_POLL_SECONDS": ".1",
            "WEREAD_START_TIMEOUT": "25",
            "WEREAD_FRAMEWORK_TIMEOUT": "3",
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
        self.wait_for(lambda: not self.session.exists() and
                      self.launch_status().get("launch_result") in ("closed", "failed", "recovered"))
        active = self.root / "activeApp"
        if active.exists():
            self.assertEqual(active.read_text(), HOME_APP)

    def test_menu_groups_three_actions(self):
        items = json.loads((SOURCE / "menu.json").read_text())["items"]
        self.assertEqual(len(items), 1)
        self.assertEqual(items[0]["name"], "页航")
        self.assertEqual(
            [item["name"] for item in items[0]["items"]],
            ["打开微信读书", "no framework", "Exit · 返回首页"],
        )
        self.assertEqual(
            [(item["action"], item["params"]) for item in items[0]["items"]],
            [
                ("/bin/sh", "./bin/launch.sh normal"),
                ("/bin/sh", "./bin/launch.sh no-framework"),
                ("/bin/sh", "./bin/exit.sh"),
            ],
        )

    def test_normal_gtk_duplicate_focus_and_exit(self):
        self.run_script("launch.sh", "normal")
        self.ready()
        self.run_script("launch.sh", "no-framework")
        self.wait_for(lambda: "gtk focus" in self.events())
        self.assertEqual(self.events().count("gtk run adapter"), 1)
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
        staged = Path((self.session / "runtime_dir").read_text().strip())
        unrelated = self.run_dir / "launch.ABC123"
        unrelated.mkdir()
        (unrelated / "common.sh").write_text("preserve unrelated launch")
        watchdog_pid = int((self.session / "watchdog").read_text().split(":", 1)[0])
        owner_pid = int((self.session / "owner").read_text().split(":", 1)[0])
        os.kill(watchdog_pid, signal.SIGKILL)
        os.kill(owner_pid, signal.SIGKILL)
        self.run_script("exit.sh", "--recover-only")
        self.completed()
        self.assertIn("gtk terminated", self.events())
        self.assertIn("input restore", self.events())
        self.assertEqual((self.root / "gui").read_text(), "running")
        self.assertFalse(staged.exists())
        self.assertEqual((unrelated / "common.sh").read_text(), "preserve unrelated launch")

    def test_supervisor_cleans_staged_files_after_watchdog_dies(self):
        self.run_script("launch.sh", "normal")
        self.ready()
        staged = Path((self.session / "runtime_dir").read_text().strip())
        watchdog_pid = int((self.session / "watchdog").read_text().split(":", 1)[0])
        os.kill(watchdog_pid, signal.SIGKILL)
        self.run_script("exit.sh")
        self.completed()
        self.assertFalse(staged.exists())

    def test_gui_stop_is_gated_until_operation_record_is_published(self):
        self.env["MOCK_DELAY_GATE"] = "yes"
        (self.mocks / "ps").symlink_to(self.command_file)
        self.run_script("launch.sh", "no-framework")
        self.wait_for((self.root / "gate.delay").exists)
        self.assertFalse((self.session / "operation").exists())
        self.assertNotIn("gui stop", self.events())
        owner_pid = int((self.session / "owner").read_text().split(":", 1)[0])
        os.kill(owner_pid, signal.SIGKILL)
        self.completed()
        # A gate-less child would still be free to stop the GUI after the
        # watchdog's cleanup. The unpublished child must never execute stop.
        time.sleep(1)
        self.assertNotIn("gui stop", self.events())
        self.assertEqual((self.root / "gui").read_text(), "running")

    def test_gtk_explicit_compatibility_restores_framework_before_start(self):
        self.env["MOCK_FRAMEWORK_DELAY"] = "1"
        self.env["MOCK_REQUIRE_FRAMEWORK"] = "yes"
        self.run_script("launch.sh", "no-framework")
        self.ready()
        self.assertEqual((self.root / "gui").read_text(), "stopped")
        (self.root / "gtk-compatible.request").touch()
        self.wait_for(lambda: self.events().count("input enable") == 2)
        self.assertEqual((self.session / "backend").read_text().strip(), "mesquite")
        self.assertEqual(self.events().count("gtk run adapter"), 1)
        self.assertEqual(self.events().count("mesquite start"), 1)
        self.assertEqual((self.root / "gui").read_text(), "running")
        self.assertLess(self.events().index("input restore"), self.events().index("gui start"))
        self.assertLess(self.events().index("gui start"), self.events().index("framework ready"))
        self.assertLess(self.events().index("framework ready"), self.events().index("mesquite start"))
        self.assertNotIn("mesquite attempted before framework", self.events())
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
        self.assertEqual(self.events().count("gtk run adapter"), 1)
        self.assertEqual((self.root / "gui").read_text(), "running")

    def test_gtk_startup_signal_and_mesquite_failure_preserve_cookie_and_relaunch(self):
        self.data.mkdir(parents=True)
        cookie = self.data / "cookies.txt"
        cookie.write_text("existing-login")
        self.env["MOCK_GTK_RUN_EXIT"] = "139"
        self.env["MOCK_GTK_START_STAGE"] = "certman"
        self.env["MOCK_MESQUITE"] = "fail"
        self.run_script("launch.sh", "normal")
        self.completed()
        status = self.launch_status()
        self.assertEqual(status["gtk_probe_status"], "0")
        self.assertEqual(status["gtk_exit_status"], "139")
        self.assertEqual(status["gtk_start_stage"], "certman")
        self.assertEqual(status["mesquite_status"], "start-rejected")
        self.assertEqual(status["mesquite_start_status"], "1")
        self.assertEqual(status["launch_result"], "failed")
        self.assertEqual(cookie.read_text(), "existing-login")

        registry_bytes = self.db.read_bytes()
        del self.env["MOCK_GTK_RUN_EXIT"]
        self.run_script("launch.sh", "normal")
        self.ready()
        self.wait_for(lambda: self.launch_status().get("launch_phase") == "ready")
        self.assertEqual(self.db.read_bytes(), registry_bytes)
        self.assertEqual(self.launch_status()["backend"], "gtk")
        self.assertEqual(self.launch_status()["gtk_start_stage"], "site-load")
        self.assertEqual(self.events().count("mesquite start rejected"), 1)
        self.run_script("exit.sh")
        self.completed()
        self.assertEqual(cookie.read_text(), "existing-login")

    def test_gtk_runtime_crash_publishes_failed_stage_and_status(self):
        self.run_script("launch.sh", "normal")
        self.ready()
        self.wait_for(lambda: self.launch_status().get("launch_phase") == "ready")
        (self.root / "gtk-crash.request").touch()
        self.completed()
        status = self.launch_status()
        self.assertEqual(status["backend"], "gtk")
        self.assertEqual(status["gtk_exit_status"], "139")
        self.assertEqual(status["gtk_start_stage"], "site-load")
        self.assertEqual(status["launch_result"], "failed")
        self.assertNotIn("mesquite start", self.events())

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

    def test_normal_gtk_does_not_require_registry_or_waf_configuration(self):
        self.db.unlink()
        (self.app / "waf/config.xml").unlink()
        self.run_script("launch.sh", "normal")
        self.ready()
        self.wait_for(lambda: self.launch_status().get("launch_phase") == "ready")
        self.assertFalse(self.db.exists())
        self.assertFalse(self.waf.exists())
        self.assertEqual(self.launch_status()["backend"], "gtk")
        self.run_script("exit.sh")
        self.completed()

    def test_normal_gtk_leaves_registry_untouched_and_compat_migrates_own_uri(self):
        with sqlite3.connect(self.db) as connection:
            connection.executescript("""
                CREATE TABLE mimetypes (mimeType TEXT PRIMARY KEY);
                CREATE TABLE interfaces (interface TEXT PRIMARY KEY);
                CREATE TABLE associations (
                    contentId TEXT, interface TEXT, handlerId TEXT, defaultAssoc INTEGER
                );
                INSERT INTO handlerIds VALUES ('fixture.kual');
                INSERT INTO properties VALUES ('fixture.kual', 'command', 'existing-kual');
                INSERT INTO mimetypes VALUES ('application/x-kindlet');
                INSERT INTO interfaces VALUES ('application');
                INSERT INTO associations VALUES ('application/x-kindlet', 'application', 'fixture.kual', 1);
            """)
            connection.execute("INSERT INTO handlerIds VALUES (?)", (APP_ID,))
            connection.executemany(
                "INSERT INTO properties VALUES (?,?,?)",
                [(APP_ID, "command", "/usr/bin/mesquite -l " + APP_ID + " -c /mnt/us/waf/"),
                 (APP_ID, "unloadPolicy", None),
                 (APP_ID, "custom", "retained")],
            )
        before = self.db.read_bytes()
        self.env["MOCK_FRAMEWORK_UNAVAILABLE"] = "yes"
        self.run_script("launch.sh", "normal")
        self.ready()
        self.assertEqual(self.db.read_bytes(), before)
        self.assertFalse(self.waf.exists())

        (self.root / "gtk-compatible.request").touch()
        self.wait_for(lambda: self.events().count("input enable") == 2)
        with sqlite3.connect(self.db) as connection:
            own = dict(connection.execute(
                "SELECT name, value FROM properties WHERE handlerId=?", (APP_ID,)
            ))
            self.assertEqual(own["command"], str(self.mocks / "mesquite") +
                             " -l " + APP_ID + " -c file://" + str(self.waf) + "/")
            self.assertEqual(own["unloadPolicy"], "unloadOnPause")
            self.assertEqual(own["custom"], "retained")
            self.assertEqual(connection.execute(
                "SELECT * FROM properties WHERE handlerId='fixture.kual'").fetchall(),
                [("fixture.kual", "command", "existing-kual")])
            self.assertEqual(connection.execute("SELECT * FROM mimetypes").fetchall(),
                             [("application/x-kindlet",)])
            self.assertEqual(connection.execute("SELECT * FROM interfaces").fetchall(),
                             [("application",)])
            self.assertEqual(connection.execute("SELECT * FROM associations").fetchall(),
                             [("application/x-kindlet", "application", "fixture.kual", 1)])
        self.run_script("exit.sh")
        self.completed()

    def test_mesquite_registry_process_and_uninstall_marker(self):
        self.env["MOCK_GTK"] = "no"
        self.run_script("launch.sh", "normal")
        self.ready()
        with sqlite3.connect(self.db) as connection:
            properties = dict(connection.execute(
                "SELECT name,value FROM properties WHERE handlerId=?", (APP_ID,)
            ))
        self.assertIn("-l " + APP_ID, properties["command"])
        self.assertIn("-c file://" + str(self.waf) + "/", properties["command"])
        self.assertNotIn(str(self.app) + "/", properties["command"])
        self.assertEqual(properties["whisper-touch"], "supported")
        cookie = self.waf / "privateCookies"
        cookie.write_text("mesquite-state")
        cookie.chmod(0o600)

        self.run_script("launch.sh", "normal")
        self.wait_for(lambda: "mesquite focus" in self.events())
        self.assertEqual(self.events().count("mesquite start"), 1)
        (self.app / "uninstall.request").touch()
        self.run_script("exit.sh")
        self.completed()
        self.assertIn("mesquite terminated", self.events())
        self.assertFalse((self.app / "uninstall.request").exists())
        self.assertEqual(cookie.read_text(), "mesquite-state")
        self.assertEqual(cookie.stat().st_mode & 0o777, 0o600)
        self.assertFalse((self.waf / "header.html").exists())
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

    def launch_status(self):
        try:
            return dict(line.split("=", 1) for line in
                        (self.app / "last-launch.txt").read_text().splitlines())
        except FileNotFoundError:
            return {}

    def test_usb_exit_survives_exported_storage_and_preserves_cookies(self):
        source_host = self.app / "native/weread-host"
        # Simulate a USB-distributed file that cannot execute in place. Make
        # this a regular copy so its mode cannot affect the other mock tools.
        source_host.unlink()
        shutil.copyfile(self.command_file, source_host)
        source_host.chmod(0o644)
        self.run_script("launch.sh", "normal")
        self.ready()
        self.wait_for(lambda: self.launch_status().get("launch_phase") == "ready")
        status = self.launch_status()
        self.assertEqual(status["backend"], "gtk")
        self.assertEqual(source_host.stat().st_mode & 0o777, 0o644)
        self.assertEqual(status["requested_input"], "mapped")
        self.assertEqual(status["input_mode"], "mapped")
        self.assertEqual(status["gtk_probe_status"], "0")
        cookie = self.data / "cookies.txt"
        cookie.write_text("session-existing")
        self.assertIn("gtk run adapter", self.events())

        exported = self.root / "exported-app"
        self.app.rename(exported)
        try:
            (exported / "exit.request").touch()
            time.sleep(.5)
            self.assertTrue(self.session.exists())
        finally:
            exported.rename(self.app)
        self.completed()
        self.assertFalse((self.app / "exit.request").exists())
        self.assertEqual(cookie.read_text(), "session-existing")
        self.assertEqual(self.launch_status()["exit_source"], "usb")
        self.assertEqual(self.launch_status()["launch_result"], "closed")

    def test_usb_exit_mesquite_and_stale_marker_next_launch(self):
        self.env["MOCK_GTK"] = "no"
        self.run_script("launch.sh", "no-framework")
        self.ready()
        self.wait_for(lambda: self.launch_status().get("launch_phase") == "ready")
        self.assertEqual(self.launch_status()["backend"], "mesquite")
        self.assertEqual(self.launch_status()["requested_input"], "mapped")
        self.assertEqual(self.launch_status()["input_mode"], "native")
        self.assertEqual(self.launch_status()["fallback"], "gtk-probe-failed")
        self.assertEqual(self.launch_status()["gtk_probe_status"], "1")
        self.assertEqual((self.root / "mesquite.docroot").read_text(), str(self.waf))
        self.assertEqual(self.waf.stat().st_mode & 0o777, 0o755)
        self.assertEqual((self.waf / "header.html").stat().st_mode & 0o777, 0o644)
        self.assertFalse((self.waf / "reader-adapter.js").exists())
        exported = self.root / "exported-app"
        self.app.rename(exported)
        try:
            (self.root / "mesquite-resource.request").touch()
            self.wait_for(lambda: "mesquite read header.html" in self.events()
                          and "mesquite read error.html" in self.events())
            (exported / "exit.request").touch()
            self.assertTrue(self.session.exists())
        finally:
            exported.rename(self.app)
        self.completed()
        self.assertFalse((self.app / "exit.request").exists())
        self.assertEqual((self.root / "gui").read_text(), "running")

        # A marker leftover while no reader runs applies to the old session.
        (self.app / "exit.request").touch()
        self.env["MOCK_GTK"] = "yes"
        self.run_script("launch.sh", "normal")
        self.wait_for(lambda: self.events().count("input enable") == 2)
        self.assertTrue(self.session.exists())
        self.assertFalse((self.app / "exit.request").exists())
        self.run_script("exit.sh")
        self.completed()

    def invoke_quick_settings(self, width):
        staged = Path((self.session / "runtime_dir").read_text().strip())
        environment = {
            **self.env,
            "WEREAD_EXTENSION_DIR": str(self.app),
            "WEREAD_RUNTIME_BIN_DIR": str(staged),
        }
        return subprocess.run(
            ["sh", str(staged / "quick-settings.sh"), width],
            env=environment, capture_output=True, timeout=12,
        )

    def test_normal_mode_quick_settings_dispatch_and_failure(self):
        self.run_script("launch.sh", "normal")
        self.ready()
        staged = Path((self.session / "runtime_dir").read_text().strip())
        helper = Path((self.root / "host.quick-settings-helper").read_text())
        self.assertEqual((self.root / "host.mode").read_text(), "normal")
        self.assertEqual(helper.resolve(), (staged / "quick-settings.sh").resolve())
        self.assertTrue(helper.exists())
        result = self.invoke_quick_settings("1072")
        self.assertEqual(result.returncode, 0, result.stderr)
        outer = json.loads((self.root / "quick-settings.payload").read_text())
        self.assertEqual(outer["name"], "quick_actions")
        self.assertIsInstance(outer["clientParams"], str)
        self.assertEqual(json.loads(outer["clientParams"]), {
            "show": True, "position": {"x": 0, "y": 0}, "width": 1072,
        })
        self.assertNotEqual(self.invoke_quick_settings("1072;bad").returncode, 0)
        self.assertNotEqual(self.invoke_quick_settings("0100").returncode, 0)
        self.assertEqual(self.events().count("quick settings dispatch"), 1)

        (self.root / "quick-settings.behavior").write_text("fail")
        self.assertNotEqual(self.invoke_quick_settings("1072").returncode, 0)
        self.assertTrue(self.session.exists())
        self.assertNotIn("gui stop", self.events())
        self.run_script("exit.sh")
        self.completed()

    def test_no_framework_omits_and_rejects_quick_settings(self):
        self.run_script("launch.sh", "no-framework")
        self.ready()
        self.assertEqual((self.root / "host.mode").read_text(), "no-framework")
        self.assertFalse((self.root / "host.quick-settings-helper").exists())
        self.assertNotEqual(self.invoke_quick_settings("1072").returncode, 0)
        self.assertNotIn("quick settings dispatch", self.events())
        self.assertEqual((self.root / "gui").read_text(), "stopped")
        self.run_script("exit.sh")
        self.completed()

    def test_waf_update_preserves_unknown_mesquite_state(self):
        self.env["MOCK_GTK"] = "no"
        self.run_script("launch.sh", "normal")
        self.ready()
        cookie = self.waf / "privateCookies"
        cookie.write_text("retained")
        cookie.chmod(0o600)
        original = (self.waf / "header.html").read_text()
        self.run_script("exit.sh")
        self.completed()
        updated = original + "\n<!-- updated resource -->\n"
        (self.app / "waf/header.html").write_text(updated)

        self.run_script("launch.sh", "normal")
        self.wait_for(lambda: self.events().count("input enable") == 2)
        self.assertEqual((self.waf / "header.html").read_text(), updated)
        self.assertEqual(cookie.read_text(), "retained")
        self.assertEqual(cookie.stat().st_mode & 0o777, 0o600)
        self.run_script("exit.sh")
        self.completed()

    def test_waf_parent_symlink_is_rejected_without_touching_target(self):
        stock = self.root / "stock-mesquite"
        target = stock / APP_ID
        target.mkdir(parents=True)
        sentinel = target / "config.xml"
        sentinel.write_text("stock")
        sentinel.chmod(0o600)
        self.waf.parent.symlink_to(stock, target_is_directory=True)
        self.env["MOCK_GTK"] = "no"
        self.run_script("launch.sh", "normal")
        self.completed()
        self.assertNotIn("mesquite start", self.events())
        self.assertEqual(sentinel.read_text(), "stock")
        self.assertEqual(sentinel.stat().st_mode & 0o777, 0o600)
        self.assertTrue(self.waf.parent.is_symlink())

    def test_waf_resource_symlink_is_rejected_without_touching_target(self):
        stock = self.root / "private-system-state"
        stock.write_text("keep")
        stock.chmod(0o600)
        self.waf.mkdir(parents=True)
        (self.waf / "config.xml").symlink_to(stock)
        self.env["MOCK_GTK"] = "no"
        self.run_script("launch.sh", "normal")
        self.completed()
        self.assertNotIn("mesquite start", self.events())
        self.assertEqual(stock.read_text(), "keep")
        self.assertEqual(stock.stat().st_mode & 0o777, 0o600)
        self.assertTrue((self.waf / "config.xml").is_symlink())

    def test_explicit_native_input_preference_is_preserved(self):
        preference = self.app / "pagepress.mode"
        preference.write_text("native\n")
        self.run_script("launch.sh", "normal")
        self.ready()
        self.wait_for(lambda: self.launch_status().get("launch_phase") == "ready")
        self.assertEqual(preference.read_text(), "native\n")
        self.assertEqual(self.launch_status()["requested_input"], "native")
        self.assertEqual(self.launch_status()["input_mode"], "native")
        self.assertIn("gtk run system", self.events())
        self.run_script("exit.sh")
        self.completed()

    def test_pagepress_preference_rechecked_at_start_focus_and_wake(self):
        user_setting = self.root / "pagepress-preference"
        user_setting.write_text("disabled")
        self.run_script("launch.sh", "normal")
        self.ready()
        marker = self.session / "pagepress.preference"
        self.wait_for(lambda: marker.read_text().strip() == "disabled")
        self.assertEqual((self.root / "host.preference-file").read_text(), str(marker))
        self.wait_for(lambda: self.launch_status().get("launch_phase") == "ready")
        self.assertEqual(self.launch_status()["pagepress_preference_at_ready"], "disabled")

        user_setting.write_text("enabled")
        marker.unlink()
        (self.session / "pagepress.preference.request").touch()
        self.wait_for(lambda: marker.exists() and marker.read_text().strip() == "enabled")

        awake = self.session / "pagepress.awake"
        queue = self.root / "power-events"
        queue.write_text("goingToScreenSaver 2\n")
        self.wait_for(lambda: not awake.exists())
        user_setting.write_text("disabled")
        with queue.open("a") as stream:
            stream.write("outOfScreenSaver 1\n")
        self.wait_for(awake.exists)
        self.assertEqual(marker.read_text().strip(), "disabled")
        self.run_script("exit.sh")
        self.completed()

    def test_power_state_button_transitions_do_not_double_count_or_count_hall(self):
        (self.root / "power-state").write_text("Active")
        self.run_script("launch.sh", "normal")
        self.ready()
        awake = self.session / "pagepress.awake"
        self.wait_for(awake.exists)
        queue = self.root / "power-events"
        queue.write_text(
            "goingToScreenSaver 2\nPowerButtonQuickPress\n"
            "goingToScreenSaver 2\n"
            "outOfScreenSaver 1\nPowerButtonQuickPress\n"
        )
        self.wait_for(lambda: self.events().count("gtk power changed") >= 2)
        self.assertTrue(self.session.exists())
        with queue.open("a") as stream:
            stream.write("goingToScreenSaver 4\noutOfScreenSaver 6\n")
        self.wait_for(lambda: self.events().count("gtk power changed") >= 4)
        self.assertTrue(self.session.exists())
        with queue.open("a") as stream:
            stream.write("goingToScreenSaver 2\noutOfScreenSaver 1\n"
                         "goingToScreenSaver 2\n")
        self.completed()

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
        self.assertIn("pagePressMode: 'native'", (self.app / "waf/runtime-config.js").read_text())


if __name__ == "__main__":
    unittest.main()
