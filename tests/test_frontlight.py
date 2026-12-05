from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class FrontlightTests(unittest.TestCase):
    def test_lipc_frontlight_backend(self):
        compiler = shutil.which("cc")
        if not compiler:
            self.skipTest("C compiler unavailable")
        source = Path(__file__).with_suffix(".c")
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / "test-frontlight"
            subprocess.run(
                [compiler, "-std=gnu99", "-Wall", "-Wextra", "-Werror",
                 str(source), "-o", str(executable)],
                check=True,
            )
            subprocess.run([str(executable)], check=True)

    def test_async_frontlight_serializes_and_cancels(self):
        compiler = shutil.which("cc")
        if not compiler:
            self.skipTest("C compiler unavailable")
        root = Path(__file__).resolve().parents[1]
        source = root / "tests" / "test_frontlight_async.c"
        worker = root / "native" / "frontlight_async.c"
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / "test-frontlight-async"
            subprocess.run(
                [compiler, "-std=gnu99", "-Wall", "-Wextra", "-Werror", "-pthread",
                 str(source), str(worker), "-o", str(executable)],
                check=True,
            )
            subprocess.run([str(executable)], check=True, timeout=30)


if __name__ == "__main__":
    unittest.main()
