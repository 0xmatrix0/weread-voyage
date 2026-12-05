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


if __name__ == "__main__":
    unittest.main()
