import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


NATIVE = Path(__file__).resolve().parents[1] / "native"


class BatteryTests(unittest.TestCase):
    def test_cached_battery_capacity(self):
        compiler = shutil.which("cc")
        if not compiler:
            self.skipTest("C compiler unavailable")

        source = r'''
            #include <assert.h>
            #include <stdio.h>
            #include "battery.h"

            int main(void)
            {
                int percent = -1;
                assert(!battery_read_percent(NULL));
                int valid = battery_read_percent(&percent);
                printf("%d %d\n", valid, percent);
                return 0;
            }
        '''
        with tempfile.TemporaryDirectory(prefix="weread-battery-") as directory:
            root = Path(directory)
            capacity = root / "battery_capacity"
            harness = root / "test.c"
            executable = root / "test-battery"
            harness.write_text(source)
            subprocess.run(
                [compiler, "-std=gnu99", "-Wall", "-Wextra", "-Werror",
                 "-I", str(NATIVE), f'-DBATTERY_CAPACITY_PATH="{capacity}"',
                 str(harness), str(NATIVE / "battery.c"), "-o", str(executable)],
                check=True,
            )

            def read_result():
                return subprocess.check_output([str(executable)], text=True, timeout=2).strip()

            for contents, expected in (
                (b"0\n", "1 0"),
                (b"100\n", "1 100"),
                (b"57\n", "1 57"),
                (b"9", "1 9"),
                (b" \t32\r\n", "1 32"),
                (b"", "0 -1"),
                (b"\n", "0 -1"),
                (b"-1\n", "0 -1"),
                (b"101\n", "0 -1"),
                (b"12%\n", "0 -1"),
                (b"50\n60\n", "0 -1"),
                (b"50\0\n", "0 -1"),
                (b"12345678901234567890\n", "0 -1"),
                (b"42" + b" " * 20, "0 -1"),
            ):
                with self.subTest(contents=contents):
                    capacity.write_bytes(contents)
                    self.assertEqual(read_result(), expected)

            capacity.unlink()
            self.assertEqual(read_result(), "0 -1")

            # Unusual filesystem errors must leave the UI responsive.
            capacity.mkdir()
            self.assertEqual(read_result(), "0 -1")
            capacity.rmdir()
            os.mkfifo(capacity)
            self.assertEqual(read_result(), "0 -1")
            capacity.unlink()

            other = root / "other"
            other.write_text("99\n")
            capacity.symlink_to(other)
            self.assertEqual(read_result(), "0 -1")


if __name__ == "__main__":
    unittest.main()
