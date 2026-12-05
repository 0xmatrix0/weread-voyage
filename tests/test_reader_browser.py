import html
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest


def find_chromium():
    candidates = [
        os.environ.get("CHROME_EXECUTABLE"),
        "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
        shutil.which("chromium"),
        shutil.which("chromium-browser"),
        shutil.which("google-chrome"),
    ]
    return next((candidate for candidate in candidates if candidate and Path(candidate).is_file()), None)


class ReaderBrowserTest(unittest.TestCase):
    def test_synthetic_reading_page(self):
        chrome = find_chromium()
        if not chrome:
            self.skipTest("A local Chromium browser is needed for real-DOM checks")
        fixture = Path(__file__).with_name("test_reader_browser.html").resolve()
        with tempfile.TemporaryDirectory(prefix="weread-browser-test-") as profile:
            run = subprocess.run(
                [chrome, "--headless", f"--user-data-dir={profile}",
                 "--no-first-run", "--no-default-browser-check", "--disable-gpu",
                 "--disable-sync", "--disable-background-networking", "--disable-extensions",
                 "--window-size=800,600", "--virtual-time-budget=2000", "--dump-dom",
                 fixture.as_uri()],
                capture_output=True, text=True, timeout=45,
            )
        self.assertEqual(run.returncode, 0, run.stderr)
        result = re.search(r'<pre id="test-results">(.*?)</pre>', run.stdout, re.S)
        self.assertIsNotNone(result, "Browser test did not render its results")
        checks = json.loads(html.unescape(result.group(1)))
        self.assertEqual(len(checks), 10)
        for check in checks:
            with self.subTest(check=check["name"]):
                self.assertTrue(check["passed"], check.get("error"))


if __name__ == "__main__":
    unittest.main()
