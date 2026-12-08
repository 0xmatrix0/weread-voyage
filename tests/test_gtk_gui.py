"""Optional real GTK2/WebKitGTK1 X11 integration test.

Run in an isolated disposable Linux Docker container as root, with the checkout
mounted read-only. It needs Python 3, cc, Xvfb, xdotool, OpenSSL, GTK2, WebKitGTK1,
libsoup and the system CA tools. The fixture is served on 127.0.0.1:443 and a
temporary test CA is added only to that container and removed on completion.
The frontlight cases build a temporary fake liblipc.so.1 and run one additional
unavailable-interface case without the fake library.
The same battery parser is compiled against a temporary capacity file.

    docker exec -e WEREAD_GTK_GUI_TEST=1 <container> \
        python3 /src/tests/test_gtk_gui.py
"""

from contextlib import ExitStack
from ctypes import CDLL, c_char_p, c_int, c_uint, c_ulong, c_void_p
from ctypes.util import find_library
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import re
import select
import shutil
import socket
import ssl
import subprocess
import tempfile
import threading
import time
import unittest
from urllib.parse import parse_qs, urlsplit


ROOT = Path(__file__).resolve().parents[1]
SITE = "ink.weread.qq.com"
TITLE = "L:A_N:application_ID:com.github.wereadvoyage.reader_PC:N_O:U"
BOOK_REQUEST = "/web/reader/fixture-book?chapter=chapter-2&offset=37"
BOOK_PATH = urlsplit(BOOK_REQUEST).path
SESSION_COOKIE = "weread_fixture_session=logged-in"
EVENT_EPOCH_SIZE = 1000000


def command(*args, **kwargs):
    return subprocess.run(args, check=True, timeout=60, **kwargs)


def stop_process(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait(timeout=5)


def install_test_trust(directory, stack):
    ca = directory / "ca.crt"
    ca_key = directory / "ca.key"
    site_cert = directory / "site.crt"
    site_key = directory / "site.key"
    csr = directory / "site.csr"
    extensions = directory / "site.ext"
    extensions.write_text(
        f"subjectAltName=DNS:{SITE}\nbasicConstraints=critical,CA:FALSE\n"
        "keyUsage=critical,digitalSignature,keyEncipherment\nextendedKeyUsage=serverAuth\n"
    )
    command(
        "openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
        "-subj", "/CN=Weread GTK fixture CA", "-addext", "basicConstraints=critical,CA:TRUE",
        "-keyout", str(ca_key), "-out", str(ca), stderr=subprocess.DEVNULL,
    )
    command(
        "openssl", "req", "-newkey", "rsa:2048", "-nodes", "-subj", f"/CN={SITE}",
        "-keyout", str(site_key), "-out", str(csr), stderr=subprocess.DEVNULL,
    )
    command(
        "openssl", "x509", "-req", "-in", str(csr), "-CA", str(ca),
        "-CAkey", str(ca_key), "-CAcreateserial", "-days", "1", "-sha256",
        "-extfile", str(extensions), "-out", str(site_cert), stderr=subprocess.DEVNULL,
    )
    installed = Path(f"/usr/local/share/ca-certificates/weread-gtk-fixture-{os.getpid()}.crt")
    installed_link = Path("/etc/ssl/certs") / installed.with_suffix(".pem").name
    if installed.exists() or installed_link.is_symlink():
        raise RuntimeError(f"Test CA path already exists: {installed}")

    def restore_ca():
        installed.unlink(missing_ok=True)
        for link in installed_link.parent.iterdir():
            if link.is_symlink() and Path(os.readlink(link)).name == installed_link.name:
                link.unlink()
        if installed_link.is_symlink() and Path(os.readlink(installed_link)) == installed:
            installed_link.unlink()
        command("update-ca-certificates", stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    stack.callback(restore_ca)
    shutil.copyfile(ca, installed)
    command("update-ca-certificates", stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    hosts = Path("/etc/hosts")
    original_hosts = hosts.read_bytes()
    stack.callback(hosts.write_bytes, original_hosts)
    hosts.write_bytes(original_hosts + f"\n127.0.0.1 {SITE}\n".encode())
    if {item[4][0] for item in socket.getaddrinfo(SITE, 443)} != {"127.0.0.1"}:
        raise RuntimeError("The fixture URL did not resolve exclusively to the local test server")
    return site_cert, site_key


def serve_fixture(cert, key, events, fixture_state, stack):
    fixture = (ROOT / "tests/test_gtk_gui.html").read_bytes()

    def page_fixture(epoch=0, direct=False, stale=False, navigate=False):
        content = fixture
        for marker, enabled in (("MIXED", fixture_state["mixed"]),
                                ("NAVIGATE_BOOK", navigate), ("DIRECT_BOOK", direct),
                                ("STALE_BOOK", stale)):
            if enabled:
                content = content.replace(f"/*__{marker}__*/ false".encode(), b"true")
        return content.replace(b"/*__EPOCH__*/ 0", str(epoch).encode()).replace(
            b"/*__BOOK_URL__*/", BOOK_REQUEST.encode())

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_GET(self):
            parsed = urlsplit(self.path)
            set_cookie = False
            if parsed.path == "/":
                if fixture_state.get("fail_main"):
                    fixture_state["main_failures"] += 1
                    self.close_connection = True
                    self.connection.shutdown(socket.SHUT_RDWR)
                    return
                fixture_state["main_successes"] += 1
                set_cookie = fixture_state["refresh_case"]
                content = page_fixture(navigate=set_cookie)
                content_type = "text/html; charset=utf-8"
            elif parsed.path == BOOK_PATH and fixture_state["refresh_case"]:
                requests = fixture_state["book_requests"]
                requests.append((self.path, self.headers.get("Cookie", "")))
                epoch = len(requests)
                if epoch == 2:
                    fixture_state["refresh_release"].wait(timeout=10)
                content = page_fixture(epoch=epoch, direct=True, stale=epoch == 1)
                content_type = "text/html; charset=utf-8"
            elif parsed.path == "/event":
                fields = parse_qs(parsed.query)
                epoch = int(fields["epoch"][0])
                events.append((epoch * EVENT_EPOCH_SIZE + int(fields["sequence"][0]),
                               fields["name"][0]))
                content = b"ok"
                content_type = "text/plain"
            else:
                self.send_error(404)
                return
            self.send_response(200)
            self.send_header("Content-Type", content_type)
            self.send_header("Content-Length", str(len(content)))
            self.send_header("Cache-Control", "no-store")
            if set_cookie:
                self.send_header("Set-Cookie", SESSION_COOKIE + "; Path=/; Secure; HttpOnly")
            self.end_headers()
            self.wfile.write(content)

    server = ThreadingHTTPServer(("127.0.0.1", 443), Handler)
    stack.callback(server.server_close)
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(cert, key)
    server.socket = context.wrap_socket(server.socket, server_side=True)
    worker = threading.Thread(target=server.serve_forever, daemon=True)
    worker.start()
    stack.callback(server.shutdown)


def start_display(stack, width, height, dpi=None):
    reader, writer = os.pipe()
    try:
        arguments = ["Xvfb", "-displayfd", str(writer), "-screen", "0",
                     f"{width}x{height}x24", "-nolisten", "tcp"]
        if dpi is not None:
            arguments.extend(["-dpi", str(dpi)])
        xvfb = subprocess.Popen(
            arguments,
            pass_fds=(writer,), stdout=subprocess.DEVNULL,
        )
        stack.callback(stop_process, xvfb)
        os.close(writer)
        writer = None
        deadline = time.monotonic() + 10
        output = b""
        while b"\n" not in output:
            if not select.select([reader], [], [], max(0, deadline - time.monotonic()))[0]:
                raise RuntimeError("Xvfb did not start")
            chunk = os.read(reader, 64)
            if not chunk:
                break
            output += chunk
        number = output.decode().strip()
        if not number.isdigit():
            raise RuntimeError("Xvfb did not supply a display number")
        time.sleep(0.05)
        if xvfb.poll() is not None:
            raise RuntimeError(f"Xvfb exited after reporting display {number}")
        return ":" + number
    finally:
        os.close(reader)
        if writer is not None:
            os.close(writer)


def screen_region(display, x, y, width, height):
    """Read the actual 24-bit Xvfb framebuffer, including native overlays."""
    x11 = CDLL(find_library("X11"))
    x11.XOpenDisplay.argtypes = [c_char_p]
    x11.XOpenDisplay.restype = c_void_p
    x11.XDefaultRootWindow.argtypes = [c_void_p]
    x11.XDefaultRootWindow.restype = c_ulong
    x11.XGetImage.argtypes = [c_void_p, c_ulong, c_int, c_int, c_uint, c_uint, c_ulong, c_int]
    x11.XGetImage.restype = c_void_p
    x11.XGetPixel.argtypes = [c_void_p, c_int, c_int]
    x11.XGetPixel.restype = c_ulong
    x11.XDestroyImage.argtypes = [c_void_p]
    x11.XCloseDisplay.argtypes = [c_void_p]
    connection = x11.XOpenDisplay(display.encode())
    if not connection:
        raise RuntimeError("Cannot open the X11 test display")
    try:
        image = x11.XGetImage(connection, x11.XDefaultRootWindow(connection), x, y,
                             width, height, c_ulong(-1).value, 2)
        if not image:
            raise RuntimeError("Cannot sample the X11 framebuffer")
        try:
            return tuple(x11.XGetPixel(image, col, row) & 0xFFFFFF
                         for row in range(height) for col in range(width))
        finally:
            x11.XDestroyImage(image)
    finally:
        x11.XCloseDisplay(connection)


def screen_pixel(display, x, y):
    return screen_region(display, x, y, 1, 1)[0]


def glyph_mask(pixels, width):
    dark = {(index % width, index // width) for index, color in enumerate(pixels)
            if max(color >> 16 & 255, color >> 8 & 255, color & 255) < 96}
    if not dark:
        return 0, 0, set()
    min_x, max_x = min(x for x, _ in dark), max(x for x, _ in dark)
    min_y, max_y = min(y for _, y in dark), max(y for _, y in dark)
    return (max_x - min_x + 1, max_y - min_y + 1,
            {(x - min_x, y - min_y) for x, y in dark})


def glyph_overlap(reference, actual):
    """Compare the complete raster and its rightmost suffix."""
    width, _, expected = reference
    _, _, observed = actual
    tail = {(x, y) for x, y in expected if x >= width - max(12, width // 4)}
    best = (0.0, 0.0)
    for dx in (-1, 0, 1):
        for dy in (-1, 0, 1):
            shifted = {(x + dx, y + dy) for x, y in observed}
            overlap = len(expected & shifted) / len(expected | shifted)
            tail_recall = len(tail & shifted) / len(tail)
            best = max(best, (overlap, tail_recall))
    return best


@unittest.skipUnless(os.environ.get("WEREAD_GTK_GUI_TEST") == "1", "optional GTK GUI test")
class GtkGuiTest(unittest.TestCase):
    def battery_references(self, program, env):
        """Capture an unobstructed, naturally allocated label on the same display."""
        references = {}
        for value in (8, 88, 100):
            with subprocess.Popen([str(program), str(value)], env=env, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE, text=True) as process:
                try:
                    self.assertTrue(select.select([process.stdout], [], [], 5)[0],
                                    "Reference GTK label did not allocate")
                    req_width, req_height, alloc_width, alloc_height = map(
                        int, process.stdout.readline().split())
                    self.assertGreaterEqual(alloc_width, req_width)
                    self.assertGreaterEqual(alloc_height, req_height)
                    window = command("xdotool", "search", "--onlyvisible", "--name",
                                     "Weread battery glyph reference", env=env,
                                     capture_output=True, text=True).stdout.strip().splitlines()[0]
                    geometry = dict(line.split("=", 1) for line in command(
                        "xdotool", "getwindowgeometry", "--shell", window, env=env,
                        capture_output=True, text=True).stdout.splitlines())
                    x, y, width, height = (int(geometry[key]) for key in ("X", "Y", "WIDTH", "HEIGHT"))
                    time.sleep(0.1)
                    mask = glyph_mask(screen_region(env["DISPLAY"], x, y, width, height), width)
                    self.assertGreater(mask[0], 70, "Reference text was not visibly drawn")
                    if value == 100:
                        self.assertGreater(mask[0], 132, "100% did not exercise the wide glyph case")
                    references[value] = (req_width, req_height, mask)
                finally:
                    stop_process(process)
        return references

    def test_native_menu_and_reader_input(self):
        if not Path("/.dockerenv").is_file() or os.geteuid() != 0:
            self.skipTest("requires an isolated root-owned Linux Docker container")
        commands = ("cc", "Xvfb", "xdotool", "openssl", "update-ca-certificates")
        if any(shutil.which(name) is None for name in commands):
            self.skipTest("GTK GUI test dependencies are not installed")
        if not all(find_library(name) for name in ("gtk-x11-2.0", "webkitgtk-1.0", "X11")):
            self.skipTest("GTK2, WebKitGTK1 and X11 shared libraries are needed")

        with ExitStack() as stack:
            directory = Path(stack.enter_context(tempfile.TemporaryDirectory(prefix="weread-gtk-")))
            host = directory / "weread-host"
            battery_file = directory / "battery-capacity"
            command(
                "cc", "-D_FILE_OFFSET_BITS=64", "-std=gnu99", "-Wall", "-Wextra", "-Werror",
                f'-DBATTERY_CAPACITY_PATH="{battery_file}"',
                "-O2", str(ROOT / "native/weread_host.c"), str(ROOT / "native/fsr_input.c"),
                str(ROOT / "native/frontlight.c"),
                str(ROOT / "native/frontlight_async.c"),
                str(ROOT / "native/battery.c"),
                "-o", str(host), "-ldl", "-pthread",
            )
            light_library = directory / "liblipc.so.1"
            command(
                "cc", "-shared", "-fPIC", "-std=c99", "-Wall", "-Wextra", "-Werror", "-O2",
                str(ROOT / "tests/fake_lipc_frontlight.c"), "-o", str(light_library),
            )
            reference_program = directory / "battery-reference"
            command("cc", "-std=gnu99", "-Wall", "-Wextra", "-Werror",
                    str(ROOT / "tests/gtk_battery_reference.c"), "-o", str(reference_program),
                    "-l:libgtk-x11-2.0.so.0", "-l:libpango-1.0.so.0")
            env = {key: value for key, value in os.environ.items() if key.lower() not in
                   ("http_proxy", "https_proxy", "all_proxy", "no_proxy")}
            cert, key = install_test_trust(directory, stack)
            events = []
            fixture_state = {"mixed": False}
            serve_fixture(cert, key, events, fixture_state, stack)

            # The non-divisible height tests the integer 20% boundary. Its toolbar
            # includes a canvas that the adapter must preserve with its real controls.
            for width, height, mixed, fake_lipc, quick_result, large_font in (
                (1080, 1440, False, True, None, False),
                (800, 1003, True, True, 0, False),
                (600, 900, False, False, 1, False),
                (1080, 1440, False, False, None, True),
            ):
                with self.subTest(width=width, height=height, mixed=mixed,
                                  fake_lipc=fake_lipc, large_font=large_font), ExitStack() as case_stack:
                    events.clear()
                    fixture_state["mixed"] = mixed
                    fixture_state["fail_main"] = not fake_lipc and not large_font
                    fixture_state["main_failures"] = 0
                    fixture_state["main_successes"] = 0
                    fixture_state["refresh_case"] = fake_lipc and not mixed
                    fixture_state["book_requests"] = []
                    fixture_state["refresh_release"] = threading.Event()
                    fixture_state["event_epoch"] = 0
                    if large_font:
                        battery_file.write_text("8\n")
                    elif fake_lipc:
                        battery_file.write_text("67\n" if not mixed else "85\n")
                    else:
                        battery_file.unlink(missing_ok=True)
                    case_dir = directory / (f"{width}x{height}-large" if large_font else f"{width}x{height}")
                    case_dir.mkdir()
                    case_env = env.copy()
                    references = None
                    if large_font:
                        gtk_rc = case_dir / "gtk-large-font.rc"
                        gtk_rc.write_text('gtk-font-name = "Sans 14"\ngtk-xft-dpi = 196608\n')
                        case_env["GTK2_RC_FILES"] = str(gtk_rc)
                    case_env["DISPLAY"] = start_display(case_stack, width, height, 192 if large_font else None)
                    if large_font:
                        references = self.battery_references(reference_program, case_env)
                    probe = subprocess.run([str(host), "--probe"], env=case_env, capture_output=True,
                                           timeout=15)
                    self.assertEqual(probe.returncode, 0, probe.stderr.decode())
                    self.exercise_window(host, case_env, case_dir, events, case_stack,
                                         width, height, mixed, light_library if fake_lipc else None,
                                         quick_result, battery_file, fixture_state, references)

    def exercise_window(self, host, env, directory, events, stack, width, height, mixed,
                        light_library, quick_result, battery_file, fixture_state, references):
        light_state = directory / "light-level"
        light_operations = directory / "light-operations"
        fail_read = directory / "light-fail-read"
        fail_write = directory / "light-fail-write"
        fail_readback = directory / "light-fail-readback"
        hold_read = directory / "light-hold-read"
        hold_write = directory / "light-hold-write"
        if light_library:
            light_state.write_text("12\n")
            env.update({
                "LD_LIBRARY_PATH": str(light_library.parent),
                "WEREAD_TEST_LIGHT_STATE": str(light_state),
                "WEREAD_TEST_LIGHT_OPERATIONS": str(light_operations),
                "WEREAD_TEST_LIGHT_FAIL_READ": str(fail_read),
                "WEREAD_TEST_LIGHT_FAIL_WRITE": str(fail_write),
                "WEREAD_TEST_LIGHT_FAIL_READBACK": str(fail_readback),
                "WEREAD_TEST_LIGHT_HOLD_READ": str(hold_read),
                "WEREAD_TEST_LIGHT_HOLD_WRITE": str(hold_write),
            })
        else:
            env.pop("LD_LIBRARY_PATH", None)
        quick_calls = directory / "quick-calls"
        quick_dispatches = directory / "quick-dispatches"
        quick_hold = directory / "quick-hold"
        launch_options = ["--mode", "no-framework" if quick_result is None else "normal"]
        if quick_result is not None:
            helper = directory / "quick-settings-helper.sh"
            helper.write_text(
                '#!/bin/sh\nprintf "%s\\n" "$1" >> "$WEREAD_TEST_QUICK_CALLS"\n'
                'while [ -e "$WEREAD_TEST_QUICK_HOLD" ]; do sleep 0.05; done\n'
                'printf "%s\\n" "$1" >> "$WEREAD_TEST_QUICK_DISPATCHES"\n'
                'exit "$WEREAD_TEST_QUICK_RESULT"\n'
            )
            env.update({
                "WEREAD_TEST_QUICK_CALLS": str(quick_calls),
                "WEREAD_TEST_QUICK_RESULT": str(quick_result),
                "WEREAD_TEST_QUICK_HOLD": str(quick_hold),
                "WEREAD_TEST_QUICK_DISPATCHES": str(quick_dispatches),
            })
            launch_options.extend(["--quick-settings-helper", str(helper)])
        app = directory / "app"
        (app / "waf").mkdir(parents=True)
        shutil.copyfile(
            ROOT / "extensions/weread-voyage/waf/reader-adapter.js",
            app / "waf/reader-adapter.js",
        )
        (app / "diagnostics.enable").touch()
        ready = directory / "ready"
        awake = directory / "awake"
        awake.touch()
        log_file = app / "diagnostics.log"
        stderr_file = directory / "host.stderr"
        stderr = stack.enter_context(stderr_file.open("wb"))
        process = subprocess.Popen(
            [str(host), "--run", "--app-dir", str(app), "--cookie-file",
             str(directory / "cookies"), "--ready-file", str(ready),
             "--awake-file", str(awake), "--input", "adapter", *launch_options],
            env=env, stdout=subprocess.DEVNULL, stderr=stderr,
        )
        stack.callback(stop_process, process)

        def logs():
            return log_file.read_text() if log_file.exists() else ""

        def wait_for(test, message, timeout=12):
            until = time.monotonic() + timeout
            while time.monotonic() < until:
                if test():
                    return
                if process.poll() is not None:
                    break
                time.sleep(0.05)
            self.fail(
                f"{message}\nHost status={process.poll()}\n{logs()}\n"
                f"Fixture events={events}\n{stderr_file.read_text(errors='replace')}"
            )

        def xdotool(*args):
            return command("xdotool", *args, env=env, capture_output=True, text=True).stdout

        def window_id():
            result = subprocess.run(
                ["xdotool", "search", "--onlyvisible", "--name", TITLE], env=env,
                capture_output=True, text=True, timeout=5,
            )
            return result.stdout.strip().splitlines()[0] if result.returncode == 0 else ""

        def names():
            return [name for order, name in sorted(events)
                    if order // EVENT_EPOCH_SIZE == fixture_state["event_epoch"]]

        def records(prefix):
            return [event[len(prefix):] for event in names() if event.startswith(prefix)]

        def logged_geometry(label):
            matches = re.findall(rf"{label} ((?:[a-z_-]+=\d+ ?)+)", logs())
            self.assertTrue(matches, f"{label} was not reported")
            return {key: int(value) for key, value in
                    (part.split("=") for part in matches[-1].split())}

        if fixture_state["fail_main"]:
            wait_for(lambda: "load main-document-error" in logs() and bool(window_id()),
                     "Failed HTTPS request did not display the native error panel")
            self.assertGreater(fixture_state["main_failures"], 0)
            self.assertEqual(fixture_state["main_successes"], 0)
            error = logged_geometry("error geometry")
            self.assertGreater(error["exit_y"], error["compat_y"] + error["compat_h"])
            self.assertGreater(error["exit_x"], width // 2)
            self.assertLessEqual(error["exit_y"] + error["exit_h"], height)
            # The actual Retry button must show its black filled surface and
            # accept a pointer tap to recover the failed session.
            error_window = window_id()
            xdotool("windowfocus", "--sync", error_window)
            coordinates = dict(line.split("=", 1) for line in
                               xdotool("getwindowgeometry", "--shell", error_window).splitlines())
            error_x, error_y = int(coordinates["X"]), int(coordinates["Y"])
            wait_for(lambda: screen_pixel(env["DISPLAY"],
                                          error_x + error["margin"] + 12,
                                          error_y + error["retry_y"] + error["retry_h"] // 2) == 0,
                     "Retry button did not paint its black face", timeout=3)
            self.assertEqual(screen_pixel(env["DISPLAY"], error_x + error["margin"] // 2,
                                          error_y + error["top"] + 20), 0xFFFFFF,
                             "Error page viewport margin was not painted white")
            self.assertEqual(screen_pixel(env["DISPLAY"], error_x + error["exit_x"],
                                          error_y + error["exit_y"] + error["exit_h"] // 2),
                             0x000000, "Fixed exit outline was not visibly painted")
            fixture_state["fail_main"] = False
            xdotool("mousemove", str(error_x + width // 2),
                    str(error_y + error["retry_y"] + error["retry_h"] // 2), "click", "1")
            wait_for(lambda: "load user-retry" in logs() and
                     "load retry-session-aborted" in logs(),
                     "Native Retry did not abort the failed session and start a new load")

        wait_for(lambda: ready.exists() and "ready" in names(), "Login fixture did not load")
        self.assertGreater(fixture_state["main_successes"], 0)
        wait_for(lambda: bool(window_id()), "Native window did not appear")
        window = window_id()
        xdotool("windowfocus", "--sync", window)
        geometry = dict(line.split("=", 1) for line in
                        xdotool("getwindowgeometry", "--shell", window).splitlines())
        self.assertEqual((int(geometry["WIDTH"]), int(geometry["HEIGHT"])), (width, height))
        offset_x, offset_y = int(geometry["X"]), int(geometry["Y"])
        wt_on = "_WT:true_WTPB:true_WTNB:true"
        wt_off = "_WT:false_WTPB:false_WTNB:false"
        boundary = height // 5

        def click(x, y):
            xdotool("mousemove", str(offset_x + x), str(offset_y + y), "click", "1")

        def menu_geometry():
            geometry = logged_geometry("menu geometry")
            self.assertEqual(geometry["width"], width)
            self.assertIn(geometry["columns"], (2, 4))
            self.assertGreater(geometry["footer-y"], boundary,
                               "Exit touches overlap the reading menu opener")
            self.assertGreaterEqual(geometry["exit-x"] - geometry["refresh-width"], width // 3)
            return geometry

        def menu_cell(action):
            geometry = menu_geometry()
            columns = geometry["columns"]
            if action == "collapse":
                x, y = width // 9, geometry["status"] // 2
            elif action in ("refresh", "exit"):
                x = (geometry["refresh-width"] // 2 if action == "refresh" else
                     (geometry["exit-x"] + width) // 2)
                y = geometry["footer-y"] + geometry["footer-height"] // 2
            else:
                i = ("contents", "bookshelf", "brightness", "toolbar").index(action)
                x = width * (2 * (i % columns) + 1) // (2 * columns)
                y = geometry["status"] + (2 * (i // columns) + 1) * geometry["row"] // 2
            click(x, y)

        def light_geometry():
            geometry = logged_geometry("brightness geometry")
            geometry.update(logged_geometry("brightness track geometry"))
            self.assertGreater(geometry["footer_y"], boundary)
            self.assertGreaterEqual(geometry["side"], 48)
            return geometry

        def light_button(action, y=None):
            g = light_geometry()
            positions = {
                "back": (width // 9, g["header"] // 2),
                "minus": (g["minus_x"] + g["side"] // 2, g["minus_y"] + g["side"] // 2),
                "plus": (g["plus_x"] + g["side"] // 2, g["minus_y"] + g["side"] // 2),
                "exit": (g["exit_x"] + g["exit_w"] // 2, (g["footer_y"] + g["panel"]) // 2),
            }
            x, center_y = positions[action]
            click(x, center_y if y is None else y)

        def slider_x(numerator, denominator):
            g = light_geometry()
            return (g["slider_x"] + g["track_x"] +
                    ((g["track_w"] - 1) * numerator + denominator // 2) // denominator)

        def slider_y():
            g = light_geometry()
            return g["slider_y"] + g["line_y"]

        def slider_tap(numerator, denominator, y=None):
            click(slider_x(numerator, denominator), slider_y() if y is None else y)

        def light_statuses():
            return [line for line in logs().splitlines()
                    if "brightness level=" in line or "brightness unavailable" in line]

        def light_status(expected, after=0):
            target = "brightness unavailable" if expected is None else f"brightness level={expected}"
            status = light_statuses()
            return len(status) > after and status[-1].endswith(target)

        def wait_light(expected, after=0):
            wait_for(lambda: light_status(expected, after),
                     f"Brightness status did not become {expected}")

        def open_light_panel(timeout=12, wait_native_result=True):
            previous = logs().count("brightness opened")
            quick_before = quick_calls.read_text().splitlines() if quick_calls.exists() else []
            quick_status = ("brightness native-request=accepted" if quick_result == 0 else
                            "brightness native-request=unavailable")
            quick_log_before = logs().count(quick_status)
            menu_cell("brightness")
            wait_for(lambda: logs().count("brightness opened") == previous + 1,
                     "Brightness submenu was unreachable", timeout=timeout)
            self.assertTrue(title_flags(wt_off))
            if quick_result is not None:
                wait_for(lambda: quick_calls.exists() and
                         quick_calls.read_text().splitlines() == [*quick_before, str(width)],
                         "Native quick-settings helper did not receive the actual viewport width",
                         timeout=timeout)
                if wait_native_result:
                    wait_for(lambda: logs().count(quick_status) == quick_log_before + 1,
                             "Native quick-settings result was not reported", timeout=timeout)

        def open_light(expected, wait_native_result=True):
            previous = len(light_statuses())
            open_light_panel(wait_native_result=wait_native_result)
            wait_light(expected, previous)

        def back_light(timeout=12):
            previous = logs().count("brightness back")
            previous_battery = len(battery_statuses())
            light_button("back")
            wait_for(lambda: logs().count("brightness back") == previous + 1,
                     "Could not return from the brightness submenu", timeout=timeout)
            wait_battery(previous_battery)
            wait_badge(closed_badge)

        def operations():
            if not light_operations.exists():
                return []
            return light_operations.read_text().splitlines()

        def writes():
            return [line for line in operations() if line.startswith(("set ", "set-error "))]

        def level():
            return int(light_state.read_text())

        def wait_write(previous, expected, failed=False):
            wait_for(lambda: len(writes()) == previous + 1,
                     f"Brightness write did not reach fake LIPC for level {expected}")
            prefix = "set-error" if failed else "set"
            self.assertEqual(writes()[-1], f"{prefix} {expected}")
            if not failed:
                self.assertEqual(level(), expected)

        def set_light(action, expected):
            previous = len(writes())
            action()
            wait_write(previous, expected)
            wait_light(expected)
            wait_track(expected)

        def no_light_write(action):
            before = writes()
            action()
            time.sleep(0.25)
            self.assertEqual(writes(), before, "Unexpected frontlight write")

        def light_failures():
            return [line for line in logs().splitlines()
                    if "brightness " in line and
                    ("result=unavailable" in line or "result=different" in line
                     or "result=failed" in line)]

        def ui_pixel(x, y):
            return screen_pixel(env["DISPLAY"], offset_x + x, offset_y + y)

        def track_matches(current):
            g = light_geometry()
            marker = slider_x(current, 24)
            center = slider_y()
            # The black thumb and its white neighbor must be visible well above
            # the thicker fill, independently of the narrow unfilled rail.
            thumb_y = center - g["thumb_h"] // 4
            samples = [(marker, thumb_y, 0x000000),
                       (marker - g["thumb_w"] // 2 - 2, thumb_y, 0xFFFFFF)]
            # The center of the thick filled area matches the target while the
            # unused area has only its fine center rule.
            fill_y = center + (g["fill"] - 1) // 2
            if current >= 2:
                samples.append((slider_x(current, 48), fill_y, 0x000000))
            if current <= 22:
                samples.append((slider_x(current + 24, 48), fill_y, 0xFFFFFF))
            return all(ui_pixel(x, y) == color for x, y, color in samples)

        def wait_track(current, timeout=12):
            wait_for(lambda: track_matches(current),
                     f"Actual drawing did not show the filled track for {current}", timeout=timeout)
            g = light_geometry()
            for position in (0, 6, 12, 18, 24):
                x = slider_x(position, 24)
                # Every logical position has a tick, with longer endpoint and
                # midpoint ticks, and a fine rail through the track.
                self.assertEqual(ui_pixel(x, slider_y()), 0x000000)
                self.assertEqual(ui_pixel(x, g["slider_y"] + g["tick_y"] + 2), 0x000000)
                if position in (0, 12, 24):
                    y = g["slider_y"] + g["tick_y"] + g["minor_tick"] + 1
                    self.assertEqual(ui_pixel(x, y), 0x000000)

        def label_pixels():
            g = light_geometry()
            pixels = screen_region(env["DISPLAY"], offset_x + width // 10,
                                   offset_y + g["header"], width * 8 // 10,
                                   g["value"] + g["status"])
            dark = bytes(max(color >> 16 & 255, color >> 8 & 255, color & 255) < 150
                         for color in pixels)
            self.assertGreater(sum(dark), 20, "Current brightness feedback was not visibly painted")
            return dark

        def title_flags(suffix):
            return xdotool("getwindowname", window).strip().endswith(suffix)

        def wait_reader():
            wait_for(lambda: title_flags(wt_on), "Stock PagePress route did not enable")

        def expected_battery():
            try:
                value = int(battery_file.read_text(encoding="ascii").strip())
                return value if 0 <= value <= 100 else None
            except (OSError, ValueError):
                return None

        def battery_statuses():
            return [line for line in logs().splitlines()
                    if "battery percent=" in line or "battery unavailable" in line]

        def wait_battery(previous):
            battery = expected_battery()
            battery_log = "battery unavailable" if battery is None else f"battery percent={battery}"
            wait_for(lambda: len(battery_statuses()) > previous and
                     battery_statuses()[-1].endswith(battery_log),
                     f"Menu did not report battery state {battery}")

        def badge_pixels():
            return screen_region(env["DISPLAY"], offset_x + width * 2 // 3, offset_y,
                                 width - width * 2 // 3, max(48, round(96 * width / 1080)))

        def badge_geometry():
            geometry = logged_geometry("battery badge")
            return tuple(geometry[key] for key in ("x", "y", "width", "height"))

        refresh_width = round(width / 3)
        refresh_capture_height = height // 2

        def refresh_baseline():
            return screen_region(env["DISPLAY"], offset_x, offset_y,
                                 refresh_width, refresh_capture_height)

        def refresh_pixels():
            geometry = menu_geometry()
            self.assertEqual(geometry["refresh-width"], refresh_width)
            return screen_region(env["DISPLAY"], offset_x, offset_y + geometry["footer-y"],
                                 refresh_width, geometry["footer-height"])

        def refresh_background(baseline):
            geometry = menu_geometry()
            y, footer_height = geometry["footer-y"], geometry["footer-height"]
            self.assertLessEqual(y + footer_height, refresh_capture_height)
            return baseline[y * refresh_width:(y + footer_height) * refresh_width]

        def assert_refresh_visible(baseline):
            background = refresh_background(baseline)
            def painted():
                observed = refresh_pixels()
                changed = sum(a != b for a, b in zip(background, observed))
                return changed >= len(observed) * 0.6 and sum(badge_text(observed)) > 20
            wait_for(painted, "Refresh button did not visibly cover its native button area", timeout=3)
            g = menu_geometry()
            margin = max(8, round(40 * width / 1080))
            self.assertEqual(ui_pixel(margin, g["footer-y"] + g["footer-height"] // 2),
                             0x000000, "Refresh's fine outline was not painted")
            self.assertEqual(ui_pixel(width // 2, g["footer-y"] - 1), 0xFFFFFF,
                             "Menu gap was enclosed by an extra horizontal rule")
            return refresh_pixels()

        def wait_refresh_hidden(baseline):
            wait_for(lambda: refresh_pixels() == refresh_background(baseline),
                     "Refresh button remained visible after menu closed", timeout=3)

        def badge_text(pixels):
            return bytes(max(color >> 16 & 255, color >> 8 & 255, color & 255) < 96
                         for color in pixels)

        def wait_badge(closed_pixels):
            def painted():
                current = badge_pixels()
                bx, by, bw, bh = badge_geometry()
                text = screen_region(env["DISPLAY"], offset_x + bx, offset_y + by, bw, bh)
                return current != closed_pixels and sum(badge_text(text)) > 8
            wait_for(painted, "Battery badge text was not visibly painted", timeout=3)
            time.sleep(0.1)
            return badge_text(badge_pixels())

        def wait_badge_hidden(closed_pixels):
            wait_for(lambda: badge_pixels() == closed_pixels,
                     "Battery badge remained visible after closing menu", timeout=3)

        def open_menu(compact=False, x=None, y=None):
            previous = logs().count("menu opened")
            previous_battery = len(battery_statuses())
            if compact:
                handle = logged_geometry("menu handle")
                if x is None:
                    x = handle["x"] + handle["width"] // 2
                if y is None:
                    y = handle["y"] + handle["height"] // 2
            else:
                if x is None:
                    x = width // 2
                if y is None:
                    y = boundary - 1
            click(x, y)
            wait_for(lambda: logs().count("menu opened") == previous + 1,
                     f"Native menu was unreachable at {x},{y}")
            wait_battery(previous_battery)
            self.assertTrue(title_flags(wt_off),
                            "Expanded menu did not disable the stock PagePress route")

        def outside_close(x, y):
            previous = logs().count("menu outside dismissed")
            before = records("page-")
            click(x, y)
            wait_for(lambda: logs().count("menu outside dismissed") == previous + 1,
                     "Outside click did not close menu")
            time.sleep(0.25)
            self.assertEqual(records("page-"), before, "Menu dismiss leaked into page")

        def page_click(x, y):
            before = logs().count("menu opened")
            marker = f"click-{x}x{y}"
            previous = records("page-").count(marker)
            click(x, y)
            wait_for(lambda: records("page-").count(marker) == previous + 1,
                     f"Normal WebView click not received at {x},{y}")
            self.assertEqual(logs().count("menu opened"), before, "Normal click opened native menu")

        def toolbar_state():
            values = records("toolbar:")
            return values[-1] if values else ""

        def wait_toolbar(value):
            wait_for(lambda: toolbar_state() == value, f"Toolbar visibility did not become {value}")

        def page_turn(key, action):
            marker = f"control-{action}"
            previous = names().count(marker)
            xdotool("key", key)
            wait_for(lambda: names().count(marker) == previous + 1,
                     f"Mapped {key} did not turn once")
            time.sleep(0.15)
            self.assertEqual(names().count(marker), previous + 1, f"Mapped {key} repeated")

        def no_turn(key, action):
            previous = names().count(f"control-{action}")
            xdotool("key", key)
            time.sleep(0.25)
            self.assertEqual(names().count(f"control-{action}"), previous)

        expected_viewport = f"{width}x{height}"
        self.assertEqual(records("initial-viewport:"), [expected_viewport])
        self.assertEqual(records("ready-viewport:"), [expected_viewport])
        self.assertIn("state-login", names())
        resize_count = len(records("resize:"))
        self.assertTrue(all(item == expected_viewport for item in records("resize:")))

        if references:
            for value, (req_width, req_height, reference) in references.items():
                with self.subTest(battery=value):
                    battery_file.write_text(f"{value}\n")
                    closed_refresh = refresh_baseline() if value == 8 else None
                    open_menu(compact=True)
                    time.sleep(0.25)
                    bx, by, bw, bh = badge_geometry()
                    if value == 8:
                        assert_refresh_visible(closed_refresh)
                    visible_width = min(bw, width - bx)
                    visible_height = min(bh, height - by)
                    actual = glyph_mask(screen_region(
                        env["DISPLAY"], offset_x + bx, offset_y + by,
                        visible_width, visible_height), visible_width)
                    outside_close(width // 2, height // 2)
                    if value == 8:
                        wait_refresh_hidden(closed_refresh)
                    overlap, tail_recall = glyph_overlap(reference, actual)
                    print(f"Battery {value}% at 192 DPI: reference {reference[0]}x{reference[1]}, "
                          f"screen {actual[0]}x{actual[1]}, overlap {overlap:.3f}, "
                          f"suffix recall {tail_recall:.3f}")
                    icon = logged_geometry("battery icon")
                    self.assertLessEqual(bx + bw, icon["x"])
                    self.assertLessEqual(icon["x"] + icon["width"], width)
                    self.assertGreaterEqual(bw, req_width)
                    self.assertGreaterEqual(bh, req_height)
                    self.assertLessEqual(abs(actual[0] - reference[0]), 1,
                                         "Battery text is clipped horizontally")
                    self.assertLessEqual(abs(actual[1] - reference[1]), 1,
                                         "Battery text is clipped vertically")
                    self.assertGreaterEqual(overlap, 0.95)
                    self.assertGreaterEqual(tail_recall, 0.99,
                                            "Rightmost percentage glyph is incompletely visible")
                    self.assertEqual(len(records("resize:")), resize_count)
            open_menu(compact=True)
            menu_cell("exit")
            self.assertEqual(process.wait(timeout=5), 0, logs())
            self.assertIn("menu exit clicked", logs())
            return

        # The compact native overlay remains reachable in the login/unknown state.
        # Its clickable region must stop at its visible left border.
        handle = logged_geometry("menu handle")
        nominal_handle_size = max(48, (width * 96 + 540) // 1080)
        self.assertEqual((handle["width"], handle["height"]),
                         (nominal_handle_size, nominal_handle_size))
        menu_before = logs().count("menu opened")
        click(handle["x"] - 1, handle["height"] // 2)
        time.sleep(0.25)
        self.assertEqual(logs().count("menu opened"), menu_before,
                         "Compact menu intercepted a touch outside its visible handle")
        closed_badge = badge_pixels()
        status_center = max(48, round(96 * width / 1080)) // 2
        untouched_center = ui_pixel(width // 2, status_center)
        open_menu(compact=True)
        initial_badge = wait_badge(closed_badge)
        self.assertEqual(ui_pixel(width // 2, menu_geometry()["status"] // 2), 0xFFFFFF,
                         "Status row blank area was not visibly painted white")
        if light_library is None:
            # The stock interface is absent on this desktop Linux test environment.
            open_light(None)
            light_button("minus")
            light_button("plus")
            slider_tap(1, 2)
            back_light()
            open_light(None)
            self.assertNotIn("state-shelf", names())
            self.assertEqual(len(records("resize:")), resize_count)
            light_button("exit")
            self.assertEqual(process.wait(timeout=5), 0, logs())
            self.assertIn("menu exit clicked", logs())
            print(f"GTK viewport {width}x{height}; unavailable frontlight safely exited")
            return
        closed_menus = logs().count("menu closed")
        before_page = records("page-")
        menu_cell("collapse")
        wait_for(lambda: logs().count("menu closed") == closed_menus + 1,
                 "Collapse button did not close the menu")
        wait_badge_hidden(closed_badge)
        self.assertEqual(records("page-"), before_page)
        self.assertEqual(ui_pixel(width // 2, status_center), untouched_center)

        initial_battery = expected_battery()
        if not mixed:
            badge_variants = [initial_badge]
            for value in ("0\n", "100\n", "101\n", None):
                if value is None:
                    battery_file.unlink()
                else:
                    battery_file.write_text(value)
                open_menu(compact=True)
                badge_variants.append(wait_badge(closed_badge))
                outside_close(width // 2, height // 2)
                wait_badge_hidden(closed_badge)
            # Visible values have distinct glyphs, and both invalid and missing
            # capacity use the same visible unknown-state label.
            self.assertEqual(len(set(badge_variants[:3])), 3)
            self.assertTrue(badge_variants[3] not in badge_variants[:3],
                            "Unknown battery must have distinct text")
            self.assertTrue(badge_variants[3] == badge_variants[4],
                            "Missing and invalid battery values must be visually identical")
            battery_file.write_text(f"{initial_battery}\n")

        click(width // 2, height // 2)
        wait_for(lambda: "state-shelf" in names(), "Login-to-shelf transition did not work")
        click(width // 2, height // 2)
        if fixture_state["refresh_case"]:
            requests = fixture_state["book_requests"]
            release = fixture_state["refresh_release"]
            wait_for(lambda: len(requests) == 1, "The official book path was not requested")
            fixture_state["event_epoch"] = 1
            wait_for(lambda: "book-content-stale" in names() and "ready" in names() and
                     logs().count("load main-document-ready") >= 2,
                     "The initial empty book document did not become ready")
            self.assertEqual(records("initial-viewport:"), [expected_viewport])
            self.assertEqual(records("ready-viewport:"), [expected_viewport])
            wait_for(lambda: ui_pixel(width - 40, height // 10) == 0xFFFFFF and
                     ui_pixel(width - 12, height - 60 - 12) == 0xFFFFFF,
                     "The initial fixture did not show empty book content")
            self.assertEqual(requests[0][0], BOOK_REQUEST)
            self.assertIn(SESSION_COOKIE, requests[0][1].split("; "))
            stale_page_events = records("page-")
            stale_turns = names().count("page-turn")
            closed_badge = badge_pixels()
            closed_refresh = refresh_baseline()
            open_menu(compact=True)
            wait_badge(closed_badge)
            assert_refresh_visible(closed_refresh)
            previous_refreshes = logs().count("load user-refresh")
            try:
                menu_cell("refresh")
                wait_for(lambda: logs().count("load user-refresh") == previous_refreshes + 1 and
                         len(requests) == 2, "One refresh tap did not reload the current book URI")
                self.assertTrue(title_flags(wt_off), "PagePress remained enabled during reload")
                no_turn("Page_Down", "next")
                self.assertEqual(records("page-"), stale_page_events)
                self.assertEqual(names().count("page-turn"), stale_turns)
                self.assertEqual(requests, [(BOOK_REQUEST, requests[0][1])] * 2)
                self.assertEqual(fixture_state["main_successes"], 1,
                                 "Refresh navigated back to the website home page")
            finally:
                release.set()
            fixture_state["event_epoch"] = 2
            wait_for(lambda: "book-content-fresh" in names() and "ready" in names(),
                     "Refreshed book document did not finish loading")
            wait_reader()
            wait_for(lambda: ui_pixel(width - 40, height // 10) == 0x507FA4 and
                     ui_pixel(width - 12, height - 60 - 12) == 0x000000,
                     "Refreshing did not restore visible page content")
            self.assertEqual(ui_pixel(5, 80), 0xDCE9F2,
                             "Refresh button stayed visible on the refreshed page")
            self.assertEqual(records("initial-viewport:"), [expected_viewport])
            self.assertEqual(records("ready-viewport:"), [expected_viewport])
            self.assertFalse(records("page-"), "Refresh leaked a tap into the new document")
            self.assertEqual(names().count("page-turn"), 0)
            page_turn("Page_Down", "next")
            time.sleep(0.25)
            self.assertEqual(len(requests), 2, "One refresh tap generated additional requests")
            self.assertEqual(logs().count("load user-refresh"), previous_refreshes + 1)
            self.assertEqual(window_id(), window)
            resize_count = len(records("resize:"))
            print("Book refresh: same path/query and session, restored screen content and PagePress")
        wait_for(lambda: "state-book" in names() and bool(records("initial-layout:")),
                 "Shelf-to-reader transition did not work")
        wait_reader()
        self.assertIn("reader discovery reason=", logs())
        wait_toolbar("vvvvv")
        initial_layout = json.loads(records("initial-layout:")[0])
        self.assertEqual(initial_layout["viewport"], [width, height])
        self.assertEqual(initial_layout["book"], [0, 0, width, height])
        self.assertEqual(initial_layout["reader"], [0, 0, width, height - 60])
        self.assertIn("bottom: 60px", initial_layout["readerStyle"][0])
        self.assertEqual(initial_layout["readerStyle"][1:], ["block", "visible"])
        self.assertEqual(initial_layout["text"][1], (height - 60 - 42) // 32)
        self.assertEqual(initial_layout["canvas"]["size"],
                         [int(width * 0.38), int((height - 60) * 0.70)])
        self.assertEqual(initial_layout["canvas"]["pixel"], [80, 127, 164, 255])
        self.assertEqual(initial_layout["canvas"]["style"][2], "visible")
        if mixed:
            self.assertEqual(initial_layout["mixed"]["style"][2], "visible")

        def assert_layout_and_pixels(overlay_height=0):
            time.sleep(0.25)
            self.assertEqual([json.loads(item) for item in records("layout:")], [initial_layout],
                             "Adapter or menu changed the website's original page geometry")
            self.assertEqual(len(records("resize:")), resize_count,
                             "Login/shelf/reader/menu caused a WebView resize event")
            self.assertEqual(screen_pixel(env["DISPLAY"], offset_x + width - 40,
                                          offset_y + max(height // 10, overlay_height + 10)), 0x507FA4,
                             "Invisible hot zone covered the visible canvas")
            self.assertEqual(screen_pixel(env["DISPLAY"], offset_x + width - 12,
                                          offset_y + height - 60 - 12), 0x000000,
                             "Website's last visible page marker was covered")
            self.assertEqual(window_id(), window)

        assert_layout_and_pixels()

        # Real GTK controls invoke only the fake powerd property, once per action.
        before_page = records("page-")
        before_turns = names().count("page-turn")
        closed_badge = badge_pixels()
        closed_refresh = refresh_baseline() if fixture_state["refresh_case"] else None
        battery_file.unlink()
        open_menu()
        wait_badge(closed_badge)
        if closed_refresh is not None:
            refresh_signature = assert_refresh_visible(closed_refresh)
        hold_read.touch()
        open_light_panel(timeout=2)
        wait_for(lambda: "get-blocked 0" in operations(), "Slow frontlight read did not start",
                 timeout=2)
        self.assertIn("brightness read queued", logs())
        wait_for(lambda: ui_pixel(width // 3, slider_y()) == 0x999999,
                 "Disabled brightness rail was not painted while reading", timeout=2)
        if closed_refresh is not None:
            wait_for(lambda: refresh_pixels() != refresh_signature,
                     "Refresh button remained visible over brightness")
        self.assertEqual(writes(), [])
        self.assertEqual(level(), 12)
        loading_label = label_pixels()
        assert_layout_and_pixels(overlay_height=light_geometry()["panel"])
        back_light(timeout=2)
        hold_read.unlink()
        wait_for(lambda: "get 12" in operations(), "Slow read did not complete")
        open_light(12)
        wait_track(12)
        confirmed12 = label_pixels()
        self.assertTrue(loading_label != confirmed12, "Loading feedback was not visibly distinct")
        assert_layout_and_pixels(overlay_height=light_geometry()["panel"])

        # The GUI previews the latest target while a powerd write is blocked.
        hold_write.touch()
        previous = len(writes())
        slider_tap(3, 4)
        wait_for(lambda: "set-blocked 18" in operations(), "Slow frontlight write did not start",
                 timeout=2)
        wait_track(18, timeout=2)
        pending18 = label_pixels()
        self.assertEqual(level(), 12)
        self.assertEqual(len(writes()), previous)
        self.assertTrue(pending18 != confirmed12, "Pending target was not visibly distinct")
        slider_tap(1, 4)
        wait_track(6, timeout=2)
        pending6 = label_pixels()
        self.assertTrue(pending6 != pending18, "Latest target label did not visibly update")
        slider_tap(1, 2)
        wait_track(12, timeout=2)
        self.assertTrue(label_pixels() != pending6)
        self.assertEqual(level(), 12)
        self.assertEqual(len(writes()), previous)
        # Back stays responsive and preserves the last released slider target.
        back_light(timeout=2)
        hold_write.unlink()
        wait_for(lambda: writes()[previous:] == ["set 18", "set 12"],
                 "Queued slider targets did not coalesce or survive returning")
        open_light(12)
        wait_track(12)
        assert_layout_and_pixels(overlay_height=light_geometry()["panel"])

        if quick_result == 0:
            # A delayed native panel must not appear after the user chooses the local slider.
            back_light()
            quick_hold.touch()
            dispatched_before = quick_dispatches.read_text().splitlines()
            open_light(12, wait_native_result=False)
            self.assertEqual(quick_dispatches.read_text().splitlines(), dispatched_before)
            cancelled = logs().count("brightness native-request=cancelled")
            previous = len(writes())
            xdotool("mousemove", str(offset_x + slider_x(3, 4)), str(offset_y + slider_y()),
                    "mousedown", "1")
            wait_for(lambda: logs().count("brightness native-request=cancelled") == cancelled + 1,
                     "Local slider press did not cancel a pending native request", timeout=2)
            self.assertEqual(len(writes()), previous)
            quick_hold.unlink()
            time.sleep(0.5)
            self.assertEqual(quick_dispatches.read_text().splitlines(), dispatched_before,
                             "Cancelled native helper dispatched late")
            xdotool("mouseup", "1")
            wait_write(previous, 18)
            wait_light(18)
            wait_track(18)
            set_light(lambda: slider_tap(1, 2), 12)

        no_turn("Page_Down", "next")
        g = light_geometry()
        set_light(lambda: light_button("plus", g["minus_y"] + 2), 13)
        set_light(lambda: light_button("minus", g["minus_y"] + g["side"] - 2), 12)
        no_light_write(lambda: slider_tap(1, 4, g["slider_y"] - 2))
        set_light(lambda: slider_tap(1, 4, g["slider_y"] + 2), 6)
        label6 = label_pixels()
        set_light(lambda: slider_tap(3, 4, g["slider_y"] + g["slider_h"] - 2), 18)
        label18 = label_pixels()
        self.assertTrue(label6 != label18, "Confirmed numeric level did not visibly update")
        no_light_write(lambda: slider_tap(3, 4))

        previous = len(writes())
        xdotool("mousemove", str(offset_x + slider_x(1, 4)), str(offset_y + slider_y()),
                "mousedown", "1")
        wait_track(6)
        time.sleep(0.25)
        self.assertEqual(len(writes()), previous, "Slider press wrote before release")
        xdotool("mousemove", str(offset_x + slider_x(1, 2)), str(offset_y + slider_y()))
        wait_track(12)
        time.sleep(0.25)
        self.assertEqual(len(writes()), previous, "Slider drag wrote before release")
        xdotool("mouseup", "1")
        wait_write(previous, 12)
        wait_light(12)
        wait_track(12)

        set_light(lambda: slider_tap(0, 1), 0)
        no_light_write(lambda: light_button("minus"))
        set_light(lambda: slider_tap(1, 1), 24)
        no_light_write(lambda: light_button("plus"))
        back_light()
        light_state.write_text("10\n")
        open_light(10)

        fail_write.touch()
        previous = len(writes())
        failures = len(light_failures())
        light_button("plus")
        wait_write(previous, 11, failed=True)
        wait_for(lambda: len(light_failures()) == failures + 1,
                 "Brightness write failure was not reported")
        self.assertEqual(level(), 10)
        wait_light(10)
        fail_write.unlink()
        back_light()
        open_light(10)

        fail_readback.touch()
        previous = len(writes())
        failures = len(light_failures())
        slider_tap(3, 4)
        wait_write(previous, 18)
        wait_for(lambda: len(light_failures()) == failures + 1,
                 "Brightness readback failure was not reported")
        wait_light(None)
        no_light_write(lambda: light_button("minus"))
        fail_readback.unlink()
        fail_read.unlink()
        back_light()
        open_light(18)

        back_light()
        fail_read.touch()
        open_light(None)
        no_light_write(lambda: light_button("plus"))
        no_light_write(lambda: slider_tap(1, 2))
        fail_read.unlink()
        battery_file.write_text(f"{initial_battery}\n")
        back_light()
        open_light(18)
        assert_layout_and_pixels(overlay_height=light_geometry()["panel"])
        outside_close(width // 2, height // 2)
        wait_reader()
        self.assertEqual(records("page-"), before_page, "Brightness menu leaked taps to reading page")
        self.assertEqual(names().count("page-turn"), before_turns)
        self.assertNotIn("unexpected-property", light_operations.read_text())
        assert_layout_and_pixels()
        wait_badge_hidden(closed_badge)
        if closed_refresh is not None:
            wait_refresh_hidden(closed_refresh)

        # Battery is display-only. Neither the text nor its icon dismisses the
        # menu, changes the reading viewport or emits a reading event.
        battery_file.write_text(f"{initial_battery}\n")
        open_menu()
        wait_badge(closed_badge)
        badge_x, badge_y, badge_width, badge_height = badge_geometry()
        dismissals = logs().count("menu outside dismissed")
        icon = logged_geometry("battery icon")
        click(badge_x + badge_width // 2, badge_y + badge_height // 2)
        click(icon["x"] + icon["width"] // 2, icon["y"] + icon["height"] // 2)
        time.sleep(0.25)
        self.assertEqual(logs().count("menu outside dismissed"), dismissals)
        self.assertTrue(title_flags(wt_off))
        self.assertEqual(records("page-"), before_page)
        outside_close(width // 2, height // 2)
        wait_reader()
        wait_badge_hidden(closed_badge)
        self.assertEqual(records("page-"), before_page)
        self.assertEqual(names().count("page-turn"), before_turns)
        assert_layout_and_pixels()

        # The exact lower boundary of the invisible 20% area is an ordinary page tap.
        turns = names().count("page-turn")
        page_click(width // 2, boundary)
        wait_for(lambda: names().count("page-turn") == turns + 1,
                 "Normal below-boundary touch did not turn the website page")
        before_page = records("page-")
        open_menu(x=width // 2, y=boundary - 1)
        self.assertEqual(records("page-"), before_page)
        assert_layout_and_pixels(overlay_height=menu_geometry()["height"])
        no_turn("Page_Down", "next")
        outside_close(width // 2, height // 2)
        wait_reader()
        assert_layout_and_pixels()
        page_click(width // 2, height // 2)

        # The hot zone covers the width; a press on the opposite edge still opens it.
        open_menu(x=5, y=boundary - 1)
        # A second tap at the rightmost edge of the opener cannot hit Exit.
        dismissals = logs().count("menu outside dismissed")
        click(width - 5, boundary - 1)
        time.sleep(0.25)
        self.assertIsNone(process.poll(), "Repeated opener tap exited reading")
        self.assertEqual(logs().count("menu outside dismissed"), dismissals)
        # Pressing Exit and sliding outside its touch area cancels the action.
        g = menu_geometry()
        before_page = records("page-")
        xdotool("mousemove", str(offset_x + (g["exit-x"] + width) // 2),
                str(offset_y + g["footer-y"] + g["footer-height"] // 2),
                "mousedown", "1", "sleep", "0.15",
                "mousemove", str(offset_x + width // 2), str(offset_y + boundary - 1),
                "mouseup", "1")
        time.sleep(0.25)
        self.assertIsNone(process.poll(), "Dragging off Exit exited reading")
        self.assertEqual(records("page-"), before_page)
        self.assertEqual(logs().count("menu outside dismissed"), dismissals)
        outside_close(width - 5, g["height"] + 10)
        wait_reader()

        # Long presses and drags in the hot zone belong to the website's interactions.
        for displacement, hold, y in ((0, "0.55", boundary // 2),
                                      (40, "0.15", boundary - 12)):
            x = width // 3
            before = logs().count("menu opened")
            before_turns = names().count("page-turn")
            before_clicks = len(records("page-click-"))
            down = records("page-").count(f"mousedown-{x}x{y}")
            up = records("page-").count(f"mouseup-{x}x{y + displacement}")
            xdotool("mousemove", str(offset_x + x), str(offset_y + y), "mousedown", "1",
                    "sleep", hold, "mousemove", str(offset_x + x), str(offset_y + y + displacement),
                    "mouseup", "1")
            wait_for(lambda: records("page-").count(f"mousedown-{x}x{y}") == down + 1 and
                     records("page-").count(f"mouseup-{x}x{y + displacement}") == up + 1,
                     "Hot-zone gesture did not reach WebView")
            time.sleep(0.25)
            self.assertEqual(logs().count("menu opened"), before, "Long press or drag opened menu")
            self.assertEqual(names().count("page-turn"), before_turns,
                             f"Hot-zone gesture caused a short page turn: {records('gesture:')[-1:]}")
            self.assertEqual(len(records("page-click-")), before_clicks,
                             "Hot-zone gesture emitted an accidental click")

        turns = names().count("page-turn")
        page_click(width // 2, height // 2)
        wait_for(lambda: names().count("page-turn") == turns + 1,
                 "Normal page click did not recover after a replayed gesture")
        open_menu()
        outside_close(width // 2, height // 2)
        wait_reader()

        # Selection temporarily leaves the website in control and pauses mapped turns.
        selection_x, selection_y = width // 5, (height - 60) // 2 + 20
        page_click(selection_x, selection_y)
        wait_for(lambda: "selection-set" in names() and title_flags(wt_off),
                 "Text selection did not pause PagePress")
        no_turn("Page_Down", "next")
        page_click(width // 3, boundary - 1)
        wait_for(lambda: "selection-cleared" in names(), "Website could not clear selection")
        wait_reader()

        open_menu()
        menu_cell("bookshelf")
        wait_for(lambda: names().count("control-bookshelf") == 1, "Bookshelf action did not reach page")
        self.assertIn("action bookshelf result=accepted", logs())
        wait_reader()
        open_menu()
        menu_cell("contents")
        wait_for(lambda: names().count("control-contents") == 1, "Contents action did not reach page")
        self.assertIn("action contents result=accepted", logs())
        wait_reader()
        page_turn("Page_Down", "next")
        page_turn("Page_Up", "previous")
        self.assertIn("input x11-mapped direction=next", logs())
        self.assertIn("input x11-mapped direction=previous", logs())

        # Original controls stay visible by default. Hiding is a single explicit action.
        self.assertEqual(toolbar_state(), "vvvvv")
        open_menu()
        menu_cell("toolbar")
        if not mixed:
            wait_for(lambda: "action hide-toolbar result=accepted" in logs(),
                     "Explicit toolbar hiding was unavailable")
            wait_toolbar("hhhhh")
            wait_reader()
            page_turn("Page_Down", "next")
            page_turn("Page_Up", "previous")
            assert_layout_and_pixels()
            open_menu()
            menu_cell("toolbar")
            wait_for(lambda: "action restore-toolbar result=accepted" in logs(),
                     "Toolbar restoration was unavailable")
            wait_toolbar("vvvvv")
            wait_reader()
        else:
            wait_for(lambda: "action hide-toolbar result=unavailable" in logs(),
                     "Mixed drawing content did not reject hiding")
            wait_reader()
            wait_toolbar("vvvvv")
        page_turn("Page_Down", "next")
        page_turn("Page_Up", "previous")
        self.assertEqual(toolbar_state(), "vvvvv", "Mapped page turn hid the original toolbar")
        assert_layout_and_pixels()

        click(width // 2, height - 30)
        wait_for(lambda: names().count("control-font") == 1 and title_flags(wt_off),
                 "Official toolbar font dialogue did not pause PagePress")
        no_turn("Page_Down", "next")
        open_menu(compact=True)
        controls = [line for line in logs().splitlines() if "menu controls " in line]
        self.assertIn("bookshelf=0 contents=0 toolbar=0", controls[-1],
                      "Modal must pause page actions")
        # Dismissing the native menu must not dismiss the website's own dialog.
        outside_close(width // 2, height // 2)
        self.assertNotIn("modal-dismissed", names())
        page_click(width // 3, boundary - 1)
        wait_for(lambda: "modal-dismissed" in names(), "Website modal could not be dismissed")
        wait_reader()
        page_turn("Page_Down", "next")
        page_turn("Page_Up", "previous")
        self.assertEqual(toolbar_state(), "vvvvv")
        assert_layout_and_pixels()

        wait_for(lambda: "fixture-resource-404" in names(), "Fixture missing image did not fail")
        wait_for(lambda: re.search(r"resources cycle=.* http4xx=[1-9][0-9]* ", logs()) is not None,
                 "Missing resource was not included in diagnostic counts")
        self.assertNotIn("fixture-missing-resource.png", logs(),
                         "Resource diagnostic leaked the request path")

        open_menu()
        if not mixed:
            # Exiting the process remains immediate even when a getter is blocked.
            hold_read.touch()
            blocked = operations().count("get-blocked 0")
            open_light_panel(timeout=2)
            wait_for(lambda: operations().count("get-blocked 0") == blocked + 1,
                     "Blocked getter did not begin before exit", timeout=2)
            light_button("exit")
            self.assertEqual(process.wait(timeout=2), 0, logs())
            hold_read.unlink()
        else:
            menu_cell("exit")
            self.assertEqual(process.wait(timeout=5), 0, logs())
        self.assertIn("menu exit clicked", logs())
        if quick_result is None:
            self.assertFalse(quick_calls.exists())
            self.assertNotIn("brightness native-request=", logs())
        print(f"GTK viewport {width}x{height}; 20% boundary {boundary}; mixed={mixed}; brightness passed")


if __name__ == "__main__":
    unittest.main()
