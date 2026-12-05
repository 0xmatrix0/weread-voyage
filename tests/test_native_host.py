import os
import shutil
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / "extensions" / "weread-voyage"


class NativeHostTest(unittest.TestCase):
    def test_host_policy_and_state(self):
        compiler = shutil.which("cc")
        if compiler is None:
            self.skipTest("a native C compiler is required")
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / "host-tests"
            command = [
                compiler, "-std=gnu99", "-Wall", "-Wextra", "-Werror",
                str(ROOT / "tests" / "test_native_host.c"), "-o", str(executable),
            ]
            if os.uname().sysname == "Linux":
                command.append("-ldl")
            subprocess.run(command, check=True)
            subprocess.run([str(executable), str(APP)], check=True)

    def test_packaged_host_arm_abi(self):
        executable = APP / "native" / "weread-host"
        data = executable.read_bytes()
        self.assertEqual(data[:6], b"\x7fELF\x01\x01")
        self.assertEqual(struct.unpack_from("<H", data, 16)[0], 3)  # ET_DYN / PIE
        self.assertEqual(struct.unpack_from("<H", data, 18)[0], 40)  # EM_ARM
        flags = struct.unpack_from("<I", data, 36)[0]
        self.assertEqual(flags & 0xFF000000, 0x05000000)  # EABI 5
        self.assertEqual(flags & 0x400, 0)  # no hard-float procedure-call ABI
        self.assertIn(b"/lib/ld-linux.so.3\0", data)
        self.assertIn(b"__fxstat64\0", data)  # Stock glibc 2.20 stat ABI.
        self.assertNotIn(b"__fxstat\0", data)

        # Kindle's stock glibc loader needs lazy binding. Check all three
        # ELF dynamic-tag encodings of eager binding used by modern linkers.
        program_headers = struct.unpack_from("<I", data, 28)[0]
        entry_size, entry_count = struct.unpack_from("<HH", data, 42)
        dynamic_tags = {}
        for index in range(entry_count):
            position = program_headers + index * entry_size
            segment = struct.unpack_from("<IIIIIIII", data, position)
            if segment[0] == 2:  # PT_DYNAMIC
                for offset in range(segment[1], segment[1] + segment[4], 8):
                    tag, value = struct.unpack_from("<II", data, offset)
                    if tag == 0:
                        break
                    dynamic_tags[tag] = value
        self.assertTrue(dynamic_tags)
        self.assertNotIn(24, dynamic_tags)  # DT_BIND_NOW
        self.assertEqual(dynamic_tags.get(30, 0) & 8, 0)  # DT_FLAGS / DF_BIND_NOW
        self.assertEqual(dynamic_tags.get(0x6FFFFFFB, 0) & 1, 0)  # DT_FLAGS_1 / DF_1_NOW
        self.assertTrue(os.access(executable, os.X_OK))


if __name__ == "__main__":
    unittest.main()
