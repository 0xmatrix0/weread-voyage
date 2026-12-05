import os
from pathlib import Path
import subprocess
import tempfile
import unittest


SCRIPT = (
    Path(__file__).resolve().parents[1]
    / "extensions/weread-voyage/input/pagepress.sh"
)
PROPERTIES = (
    "fsrkeypadEnable",
    "fsrkeypadPrevEnable",
    "fsrkeypadNextEnable",
)
USER_PREFERENCE = "keypadEnableUserSetting"


class PagePressTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.sys_input = self.root / "input"
        self.state = self.root / "session"
        self.lipc = self.root / "lipc"
        self.bin = self.root / "bin"
        self.writes = self.root / "writes"
        for directory in (self.sys_input, self.state, self.lipc, self.bin):
            directory.mkdir()

        self.env = os.environ.copy()
        self.env.update(
            PATH=f"{self.bin}{os.pathsep}{self.env['PATH']}",
            PAGEPRESS_SYS_INPUT_DIR=str(self.sys_input),
            PAGEPRESS_WORD_BITS="32",
            TEST_LIPC=str(self.lipc),
            TEST_WRITES=str(self.writes),
        )
        self.make_command(
            "lipc-get-prop",
            '#!/bin/sh\n[ "$1" = com.lab126.deviced ] || exit 1\n'
            'cat "$TEST_LIPC/$2"\n',
        )
        self.make_command(
            "lipc-set-prop",
            '#!/bin/sh\n[ "$1" = com.lab126.deviced ] || exit 1\n'
            'printf "%s %s\\n" "$2" "$3" >> "$TEST_WRITES"\n'
            '[ ! -f "$TEST_LIPC/fail-$2-$3" ] || exit 1\n'
            'printf "%s\\n" "$3" > "$TEST_LIPC/$2"\n',
        )
        self.set_properties((0, 1, 0))
        (self.lipc / USER_PREFERENCE).write_text("1\n")

    def make_command(self, name, contents):
        path = self.bin / name
        path.write_text(contents)
        path.chmod(0o755)

    def add_device(self, name="fsr_keypad", keys="2100 0 0 0", event="event7"):
        device = self.sys_input / event / "device"
        (device / "capabilities").mkdir(parents=True)
        (device / "name").write_text(name + "\n")
        (device / "capabilities/key").write_text(keys + "\n")

    def set_properties(self, values):
        for property_name, value in zip(PROPERTIES, values):
            (self.lipc / property_name).write_text(f"{value}\n")

    def properties(self):
        return tuple((self.lipc / name).read_text().strip() for name in PROPERTIES)

    def written(self):
        return self.writes.read_text().splitlines() if self.writes.exists() else []

    def run_script(self, action, expected=0):
        command = [str(SCRIPT), action]
        if action != "discover":
            command.append(str(self.state))
        result = subprocess.run(command, env=self.env, text=True, capture_output=True)
        self.assertEqual(result.returncode, expected, result.stderr)
        return result

    def test_discovery_uses_both_name_and_capabilities(self):
        self.add_device("power_button", event="event0")
        self.add_device(keys="100 0 0 0", event="event1")
        self.add_device(keys="2000 0 0 0", event="event2")
        self.add_device(keys="", event="event3")
        self.add_device(keys="0 0 0 0", event="event4")
        self.run_script("discover", expected=1)
        self.run_script("enable")
        self.assertEqual(self.written(), [])

        self.add_device()
        result = self.run_script("discover")
        self.assertEqual(result.stdout, "/dev/input/event7\n")

    def test_discovery_handles_64_bit_native_word_bitmap(self):
        self.env["PAGEPRESS_WORD_BITS"] = "64"
        self.add_device(keys="210000000000 0")
        self.assertEqual(self.run_script("discover").stdout, "/dev/input/event7\n")

    def test_only_disabled_properties_are_changed_and_restored(self):
        self.add_device()
        self.run_script("enable")
        self.assertEqual((self.state / "pagepress.preference").read_text(), "enabled\n")
        self.assertEqual(self.properties(), ("1", "1", "1"))
        self.assertEqual(self.written(), [f"{PROPERTIES[0]} 1", f"{PROPERTIES[2]} 1"])
        journal = self.state / "pagepress-fsr"
        self.assertEqual({p.name for p in journal.iterdir()}, {PROPERTIES[0], PROPERTIES[2]})

        self.run_script("enable")
        self.run_script("restore")
        self.run_script("restore")
        self.assertEqual(self.properties(), ("0", "1", "0"))
        self.assertEqual(self.written()[-2:], [f"{PROPERTIES[2]} 0", f"{PROPERTIES[0]} 0"])
        self.assertFalse(journal.exists())
        self.assertFalse((self.state / "pagepress.preference").exists())

    def test_explicit_user_disable_prevents_manual_fsr_enable(self):
        self.add_device()
        (self.lipc / USER_PREFERENCE).write_text("0\n")
        result = self.run_script("enable")
        self.assertEqual(self.written(), [])
        self.assertEqual(self.properties(), ("0", "1", "0"))
        self.assertEqual((self.state / "pagepress.preference").read_text(), "disabled\n")
        self.assertFalse((self.state / "pagepress-fsr").exists())
        self.assertIn("keypadEnableUserSetting=0 source=lipc preference=disabled", result.stderr)
        self.assertIn("explicitly disabled", result.stderr)

    def test_unknown_user_preference_preserves_system_routing(self):
        self.add_device()
        (self.lipc / USER_PREFERENCE).unlink()
        result = self.run_script("enable")
        self.assertEqual(self.written(), [])
        self.assertEqual((self.state / "pagepress.preference").read_text(), "unknown\n")
        self.assertFalse((self.state / "pagepress-fsr").exists())
        self.assertIn("source=lipc preference=unknown", result.stderr)
        self.assertIn("using system routing", result.stderr)

    def test_preference_refresh_requires_no_device_and_never_writes_settings(self):
        marker = self.state / "pagepress.preference"
        self.run_script("preference")
        self.assertEqual(marker.read_text(), "enabled\n")

        (self.lipc / USER_PREFERENCE).write_text("0\n")
        self.run_script("preference")
        self.assertEqual(marker.read_text(), "disabled\n")

        (self.lipc / USER_PREFERENCE).write_text("invalid\n")
        self.run_script("preference")
        self.assertEqual(marker.read_text(), "unknown\n")
        self.assertEqual(self.written(), [])

    def test_unreadable_property_causes_no_writes(self):
        self.add_device()
        (self.lipc / PROPERTIES[1]).unlink()
        result = self.run_script("enable")
        self.assertEqual(self.written(), [])
        self.assertFalse((self.state / "pagepress-fsr").exists())
        self.assertIn(f"{PROPERTIES[0]} initial=0 source=lipc", result.stderr)
        self.assertIn(f"{PROPERTIES[1]} initial=unavailable source=lipc", result.stderr)
        self.assertIn(f"{PROPERTIES[2]} initial=0 source=lipc", result.stderr)
        self.assertIn("FSR enable skipped", result.stderr)

    def test_invalid_property_value_causes_no_writes(self):
        self.add_device()
        self.set_properties((0, "unknown", 0))
        self.run_script("enable")
        self.assertEqual(self.written(), [])

    def test_all_enabled_properties_preserved(self):
        self.add_device()
        self.set_properties((1, 1, 1))
        result = self.run_script("enable")
        self.assertIn("FSR already enabled", result.stderr)
        self.run_script("restore")
        self.assertEqual(self.written(), [])

    def test_diagnostics_report_verified_origin_and_readback(self):
        self.add_device()
        enabled = self.run_script("enable")
        self.assertIn("detected FSR device /dev/input/event7", enabled.stderr)
        for name, original in zip(PROPERTIES, (0, 1, 0)):
            self.assertIn(f"{name} initial={original} source=lipc", enabled.stderr)
            if not original:
                self.assertIn(f"{name} set_status=0 enable readback=1 source=lipc", enabled.stderr)
        self.assertIn("FSR enable completed", enabled.stderr)

        restored = self.run_script("restore")
        for name in (PROPERTIES[0], PROPERTIES[2]):
            self.assertIn(f"{name} restore readback=0 source=lipc", restored.stderr)

    def test_partial_enable_failure_rolls_back(self):
        self.add_device()
        self.set_properties((0, 0, 1))
        (self.lipc / f"fail-{PROPERTIES[1]}-1").touch()
        self.run_script("enable", expected=1)
        self.assertEqual(self.properties(), ("0", "0", "1"))
        self.assertEqual(
            self.written(),
            [f"{PROPERTIES[0]} 1", f"{PROPERTIES[1]} 1", f"{PROPERTIES[0]} 0"],
        )
        self.assertFalse((self.state / "pagepress-fsr").exists())

    def test_recovery_retries_only_unrestored_property(self):
        self.add_device()
        self.run_script("enable")
        failure = self.lipc / f"fail-{PROPERTIES[2]}-0"
        failure.touch()
        self.run_script("restore", expected=1)
        self.assertEqual(self.properties(), ("0", "1", "1"))
        journal = self.state / "pagepress-fsr"
        self.assertEqual([p.name for p in journal.iterdir()], [PROPERTIES[2]])

        failure.unlink()
        self.run_script("restore")
        self.assertEqual(self.properties(), ("0", "1", "0"))
        self.assertFalse(journal.exists())

    def test_restore_does_not_depend_on_current_device_discovery(self):
        self.add_device()
        self.run_script("enable")
        (self.sys_input / "event7/device/name").unlink()
        self.run_script("restore")
        self.assertEqual(self.properties(), ("0", "1", "0"))

    def test_reenable_preserves_prior_record_and_already_restored_state(self):
        self.add_device()
        self.run_script("enable")
        self.set_properties((0, 1, 1))
        self.run_script("enable")
        self.set_properties((1, 1, 0))
        self.run_script("restore")
        self.assertEqual(self.properties(), ("0", "1", "0"))
        self.assertEqual(
            self.written(),
            [f"{PROPERTIES[0]} 1", f"{PROPERTIES[2]} 1", f"{PROPERTIES[0]} 1", f"{PROPERTIES[0]} 0"],
        )


if __name__ == "__main__":
    unittest.main()
