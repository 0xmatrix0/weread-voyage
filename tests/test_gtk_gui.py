"""Optional real GTK2/WebKitGTK1 X11 integration test.

Run in an isolated disposable Linux Docker container as root, with the checkout
mounted read-only. It needs Python 3, cc, Xvfb, xdotool, OpenSSL, GTK2, WebKitGTK1,
libsoup and the system CA tools. The fixture is served on 127.0.0.1:443 and a
temporary test CA is added only to that container and removed on completion.

    docker exec -e WEREAD_GTK_GUI_TEST=1 <container> \
        python3 /src/tests/test_gtk_gui.py
"""

from contextlib import ExitStack
from ctypes.util import find_library
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
from pathlib import Path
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


def serve_fixture(cert, key, events, stack):
    fixture = (ROOT / "tests/test_gtk_gui.html").read_bytes()

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_GET(self):
            parsed = urlsplit(self.path)
            if parsed.path == "/":
                content = fixture
                content_type = "text/html; charset=utf-8"
            elif parsed.path == "/event":
                events.append(parse_qs(parsed.query).get("name", [""])[0])
                content = b"ok"
                content_type = "text/plain"
            else:
                self.send_error(404)
                return
            self.send_response(200)
            self.send_header("Content-Type", content_type)
            self.send_header("Content-Length", str(len(content)))
            self.send_header("Cache-Control", "no-store")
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


def start_display(stack):
    reader, writer = os.pipe()
    try:
        xvfb = subprocess.Popen(
            ["Xvfb", "-displayfd", str(writer), "-screen", "0", "1080x1440x24",
             "-nolisten", "tcp"],
            pass_fds=(writer,), stdout=subprocess.DEVNULL,
        )
        stack.callback(stop_process, xvfb)
        os.close(writer)
        writer = None
        if not select.select([reader], [], [], 10)[0]:
            raise RuntimeError("Xvfb did not start")
        number = os.read(reader, 64).decode().strip()
        if not number.isdigit():
            raise RuntimeError("Xvfb did not supply a display number")
        return ":" + number
    finally:
        os.close(reader)
        if writer is not None:
            os.close(writer)


@unittest.skipUnless(os.environ.get("WEREAD_GTK_GUI_TEST") == "1", "optional GTK GUI test")
class GtkGuiTest(unittest.TestCase):
    def test_native_menu_and_reader_input(self):
        if not Path("/.dockerenv").is_file() or os.geteuid() != 0:
            self.skipTest("requires an isolated root-owned Linux Docker container")
        commands = ("cc", "Xvfb", "xdotool", "openssl", "update-ca-certificates")
        if any(shutil.which(name) is None for name in commands):
            self.skipTest("GTK GUI test dependencies are not installed")
        if not find_library("gtk-x11-2.0") or not find_library("webkitgtk-1.0"):
            self.skipTest("GTK2 and WebKitGTK1 shared libraries are needed")

        with ExitStack() as stack:
            directory = Path(stack.enter_context(tempfile.TemporaryDirectory(prefix="weread-gtk-")))
            host = directory / "weread-host"
            command(
                "cc", "-D_FILE_OFFSET_BITS=64", "-std=gnu99", "-Wall", "-Wextra", "-Werror",
                "-O2", str(ROOT / "native/weread_host.c"), str(ROOT / "native/fsr_input.c"),
                "-o", str(host), "-ldl", "-pthread",
            )
            env = {key: value for key, value in os.environ.items() if key.lower() not in
                   ("http_proxy", "https_proxy", "all_proxy", "no_proxy")}
            env["DISPLAY"] = start_display(stack)
            probe = subprocess.run([str(host), "--probe"], env=env, capture_output=True, timeout=15)
            self.assertEqual(probe.returncode, 0, probe.stderr.decode())

            cert, key = install_test_trust(directory, stack)
            events = []
            serve_fixture(cert, key, events, stack)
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
                 "--awake-file", str(awake), "--input", "adapter"],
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

            wait_for(lambda: ready.exists() and "ready" in events, "Fixture did not load")
            wait_for(lambda: bool(window_id()), "Native window did not appear")
            window = window_id()
            xdotool("windowfocus", "--sync", window)
            wait_for(lambda: "reader turn-ready=1" in logs(), "Reader controls were not recognized")
            self.assertIn("reader discovery reason=", logs(), "Reader discovery diagnostics are missing")
            wt_on = "_WT:true_WTPB:true_WTNB:true"
            wt_off = "_WT:false_WTPB:false_WTNB:false"
            wait_for(lambda: xdotool("getwindowname", window).strip().endswith(wt_on),
                     "Window title did not enable the stock PagePress route")
            geometry = dict(line.split("=", 1) for line in
                            xdotool("getwindowgeometry", "--shell", window).splitlines())
            width, height = int(geometry["WIDTH"]), int(geometry["HEIGHT"])
            self.assertEqual((width, height), (1080, 1440))

            def click(x, y):
                xdotool("mousemove", str(int(geometry["X"]) + x),
                        str(int(geometry["Y"]) + y), "click", "1")

            def open_menu():
                previous = logs().count("menu opened")
                click(width // 2, 32)
                wait_for(lambda: logs().count("menu opened") == previous + 1,
                         "Native menu handle was unreachable")
                self.assertTrue(xdotool("getwindowname", window).strip().endswith(wt_off),
                                "Expanded menu did not disable the stock PagePress route")

            def page_events():
                return [event for event in events if event.startswith("page-")]

            click(width // 2, height // 2)
            wait_for(lambda: "page-click" in events, "Reading page did not receive a normal click")
            wait_for(lambda: any(event.startswith("viewport-") for event in events),
                     "Reading page did not report its viewport")
            time.sleep(0.2)
            initial_page_events = page_events()
            initial_viewports = {event for event in events if event.startswith("viewport-")}

            open_menu()
            self.assertIn("menu controls bookshelf=1 contents=1 more=1", logs())
            xdotool("key", "Page_Down")
            click(width // 2, height // 2)
            wait_for(lambda: "menu outside dismissed" in logs(), "Outside click did not close menu")
            wait_for(lambda: xdotool("getwindowname", window).strip().endswith(wt_on),
                     "Reader PagePress route did not resume after closing the menu")
            time.sleep(0.3)
            self.assertEqual(page_events(), initial_page_events, "Menu events leaked into the web page")
            self.assertNotIn("control-next", events, "PagePress turned while the menu was expanded")
            previous_clicks = events.count("page-click")
            click(width // 2, height // 2)
            wait_for(lambda: events.count("page-click") == previous_clicks + 1,
                     "Reading page did not recover its normal click after dismiss")
            time.sleep(0.2)
            initial_page_events = page_events()

            open_menu()
            click(width * 3 // 10, 32)
            wait_for(lambda: events.count("control-bookshelf") == 1, "Bookshelf action did not reach page")
            self.assertIn("action bookshelf result=accepted", logs())
            open_menu()
            click(width // 2, 32)
            wait_for(lambda: events.count("control-contents") == 1, "Contents action did not reach page")
            self.assertIn("action contents result=accepted", logs())

            xdotool("key", "Page_Down")
            wait_for(lambda: events.count("control-next") == 1, "Mapped PageDown did not turn once")
            xdotool("key", "Page_Up")
            wait_for(lambda: events.count("control-previous") == 1, "Mapped PageUp did not turn once")
            self.assertIn("input x11-mapped direction=next", logs())
            self.assertIn("input x11-mapped direction=previous", logs())

            open_menu()
            click(width * 7 // 10, 32)
            wait_for(lambda: "action more result=accepted" in logs(), "More action was unavailable")
            time.sleep(0.2)
            self.assertEqual(page_events(), initial_page_events)
            self.assertEqual({event for event in events if event.startswith("viewport-")},
                             initial_viewports, "Menu changed the reading viewport")
            self.assertEqual(window_id(), window, "Menu replaced the main window")

            click(width // 2, height - 30)
            wait_for(lambda: events.count("control-font") == 1,
                     "More did not expose the website's original controls")
            open_menu()
            self.assertIn("menu controls bookshelf=0 contents=0 more=0", logs(),
                          "Page actions must be unavailable over the website's modal dialog")
            click(width * 9 // 10, 32)
            self.assertEqual(process.wait(timeout=5), 0, logs())
            self.assertIn("menu exit clicked", logs())
            print("GTK viewport:", ", ".join(sorted(initial_viewports)))


if __name__ == "__main__":
    unittest.main()
