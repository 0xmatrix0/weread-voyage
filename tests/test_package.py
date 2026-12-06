import json
from pathlib import Path
import os
import stat
import struct
import tempfile
import unittest
from zipfile import ZipFile

from scripts import build_package


class PackageTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.extension = self.root / "weread-voyage"

        self.write(
            "config.xml",
            '<extension><menus><menu type="json">menu.json</menu></menus></extension>',
        )
        self.menu = {
            "items": [
                {
                    "name": "页航",
                    "items": [
                        {"name": "打开微信读书", "action": "/bin/sh", "params": "./bin/launch.sh normal"},
                        {"name": "no framework", "action": "/bin/sh", "params": "./bin/launch.sh no-framework"},
                        {"name": "Exit · 返回首页", "action": "/bin/sh", "params": "./bin/exit.sh"},
                    ],
                }
            ]
        }
        self.write("menu.json", json.dumps(self.menu))
        for name in build_package.REQUIRED_FILES:
            if name.endswith(".sh"):
                self.write(name, "#!/bin/sh\nexit 0\n", executable=True)
        self.write("bin/common.sh", f"#!/bin/sh\nAPP_ID={build_package.APP_ID}\n", executable=True)
        self.write(
            "waf/config.xml",
            f'<widget xmlns="http://www.w3.org/ns/widgets" id="{build_package.APP_ID}">'
            '<content src="index.html"/></widget>',
        )
        self.write(
            "waf/index.html",
            '<script src="/var/local/mesquite/shared/javascripts/Kindle.js"></script>'
            '<script src="shell.js"></script>',
        )
        self.write("waf/shell.js", 'window.ready = true;')
        self.write("waf/header.html", '<script src="shell.js"></script>')
        self.write("waf/error.html", '<script src="shell.js"></script>')
        self.write("waf/reader-adapter.js", "window.adapter = {};")
        interpreter = b"/lib/ld-linux.so.3\x00"
        interpreter_offset = 52 + 2 * 32
        header = bytearray(interpreter_offset + len(interpreter))
        header[:7] = b"\x7fELF\x01\x01\x01"
        struct.pack_into("<HH", header, 16, 2, 40)
        struct.pack_into("<I", header, 28, 52)
        struct.pack_into("<I", header, 36, 0x05000200)
        struct.pack_into("<HHH", header, 40, 52, 32, 2)
        struct.pack_into("<8I", header, 52, 1, 0, 0x10000, 0, len(header), len(header), 5, 4)
        struct.pack_into(
            "<8I", header, 84, 3, interpreter_offset, 0, 0, len(interpreter), len(interpreter), 4, 1
        )
        header[interpreter_offset:] = interpreter
        self.write("native/weread-host", bytes(header), executable=True)

    def write(self, name, contents, executable=False):
        destination = self.extension / name
        destination.parent.mkdir(parents=True, exist_ok=True)
        if isinstance(contents, str):
            destination.write_text(contents, encoding="utf-8")
        else:
            destination.write_bytes(contents)
        destination.chmod(0o755 if executable else 0o644)
        return destination

    def test_reproducible_install_archive(self):
        self.write("diagnostics.log", "runtime diagnostics")
        self.write("exit.request", "")
        self.write("uninstall.request", "")
        self.write("last-launch.txt", "backend=gtk\n")
        self.write("pagepress.mode", "native\n")
        self.write("waf/.DS_Store", "system metadata")
        self.write("waf/tests/test.html", "development fixture")
        self.write("native/weread-host.o", "object file")
        files = build_package.validate(self.extension)
        first = self.root / "one.zip"
        second = self.root / "two.zip"
        build_package.build_archive(first, files)
        for path in files.values():
            os.utime(path, (1700000000, 1700000000))
        build_package.build_archive(second, build_package.validate(self.extension))
        self.assertEqual(first.read_bytes(), second.read_bytes())
        with ZipFile(first) as archive:
            expected = {build_package.PREFIX + name for name in build_package.REQUIRED_FILES}
            expected.add(build_package.PREFIX + "waf/shell.js")
            self.assertEqual(set(archive.namelist()), expected)
            for name in archive.namelist():
                mode = archive.getinfo(name).external_attr >> 16
                if name.endswith(".sh") or name.endswith("/weread-host"):
                    self.assertEqual(mode, stat.S_IFREG | 0o755)
                else:
                    self.assertEqual(mode, stat.S_IFREG | 0o644)

    def test_missing_menu_action(self):
        del self.menu["items"][0]["items"][1]
        self.write("menu.json", json.dumps(self.menu))
        with self.assertRaisesRegex(build_package.PackageError, "both launch modes"):
            build_package.validate(self.extension)

    def test_direct_script_action_is_rejected(self):
        self.menu["items"][0]["items"][0].update(action="./bin/launch.sh", params="normal")
        self.write("menu.json", json.dumps(self.menu))
        with self.assertRaisesRegex(build_package.PackageError, "must use /bin/sh"):
            build_package.validate(self.extension)

    def test_action_arguments_must_be_fixed(self):
        self.menu["items"][0]["items"][0]["params"] = "./bin/launch.sh normal unexpected"
        self.write("menu.json", json.dumps(self.menu))
        with self.assertRaisesRegex(build_package.PackageError, "fixed script parameters"):
            build_package.validate(self.extension)

    def test_missing_waf_resource(self):
        self.write("waf/index.html", '<script src="missing.js"></script>')
        with self.assertRaisesRegex(build_package.PackageError, "Missing WAF resource"):
            build_package.validate(self.extension)

    def test_wrong_app_id(self):
        config = self.extension / "waf/config.xml"
        config.write_text(config.read_text().replace(build_package.APP_ID, "wrong"), encoding="utf-8")
        with self.assertRaisesRegex(build_package.PackageError, "WAF config.xml"):
            build_package.validate(self.extension)

    def test_shell_not_executable(self):
        (self.extension / "input/pagepress.sh").chmod(0o644)
        with self.assertRaisesRegex(build_package.PackageError, "not executable"):
            build_package.validate(self.extension)

    def test_shell_syntax_error(self):
        self.write("input/pagepress.sh", "#!/bin/sh\nif true; then\n", executable=True)
        with self.assertRaisesRegex(build_package.PackageError, "Shell syntax error"):
            build_package.validate(self.extension)

    def test_wrong_host_architecture(self):
        path = self.extension / "native/weread-host"
        data = bytearray(path.read_bytes())
        struct.pack_into("<H", data, 18, 62)
        path.write_bytes(data)
        with self.assertRaisesRegex(build_package.PackageError, "ARM EABI5"):
            build_package.validate(self.extension)

    def test_invalid_host_segment(self):
        path = self.extension / "native/weread-host"
        path.write_bytes(path.read_bytes()[:52])
        with self.assertRaisesRegex(build_package.PackageError, "invalid ELF program headers"):
            build_package.validate(self.extension)

    def test_hard_float_host(self):
        path = self.extension / "native/weread-host"
        data = bytearray(path.read_bytes())
        struct.pack_into("<I", data, 36, 0x05000400)
        path.write_bytes(data)
        with self.assertRaisesRegex(build_package.PackageError, "soft-float ABI"):
            build_package.validate(self.extension)

    def test_wrong_interpreter(self):
        path = self.extension / "native/weread-host"
        data = bytearray(path.read_bytes())
        interpreter = b"/lib/ld-linux-armhf.so.3\x00"
        struct.pack_into(
            "<8I", data, 84, 3, len(data), 0, 0, len(interpreter), len(interpreter), 4, 1
        )
        data.extend(interpreter)
        path.write_bytes(data)
        with self.assertRaisesRegex(build_package.PackageError, "ld-linux.so.3"):
            build_package.validate(self.extension)

    def test_missing_interpreter(self):
        path = self.extension / "native/weread-host"
        data = bytearray(path.read_bytes())
        struct.pack_into("<I", data, 84, 0)
        path.write_bytes(data)
        with self.assertRaisesRegex(build_package.PackageError, "ld-linux.so.3"):
            build_package.validate(self.extension)

    def test_position_independent_host(self):
        path = self.extension / "native/weread-host"
        data = bytearray(path.read_bytes())
        struct.pack_into("<H", data, 16, 3)
        path.write_bytes(data)
        build_package.validate(self.extension)


if __name__ == "__main__":
    unittest.main()
