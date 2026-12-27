"""Exercise the firmware extraction CLI with synthetic files and a fake ADB."""

import hashlib
import json
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import tempfile
import unittest


EXTRACTOR = Path(__file__).with_name("extract_firmware.py")
INSTALLER = Path(__file__).with_name("jd9522ts.sh")
FIRMWARE_NAME = "Jadard_firmware.bin"
ANDROID_PATH = f"/vendor/firmware/{FIRMWARE_NAME}"
FIRMWARE = b"synthetic firmware\n"

FAKE_ADB = r"""
import json
import os
from pathlib import Path
import sys

arguments = sys.argv[1:]
Path(os.environ["ADB_LOG"]).write_text(json.dumps(arguments))
assert arguments[-3:-1] == ["pull", "/vendor/firmware/Jadard_firmware.bin"], arguments
Path(arguments[-1]).write_bytes(os.environ["ADB_PAYLOAD"].encode())
if "ADB_ERROR" in os.environ:
    sys.exit(os.environ["ADB_ERROR"])
"""


class ExtractFirmwareTests(unittest.TestCase):
    def setUp(self):
        temporary_dir = tempfile.TemporaryDirectory()
        self.addCleanup(temporary_dir.cleanup)
        self.root = Path(temporary_dir.name)
        self.output = self.root / "output files"
        self.output.mkdir()
        self.bin = self.root / "bin"
        self.bin.mkdir()
        self.adb = self.bin / "adb"
        self.adb.write_text(f"#!{sys.executable}\n{FAKE_ADB}")
        self.adb.chmod(0o700)
        self.log = self.root / "adb.log"
        self.env = {
            **os.environ,
            "PATH": str(self.bin),
            "ADB_LOG": str(self.log),
            "ADB_PAYLOAD": FIRMWARE.decode(),
        }

        self.extractor = self.root / EXTRACTOR.name
        installer_hash = self.installer_hash()
        self.extractor.write_text(
            EXTRACTOR.read_text().replace(installer_hash, hashlib.sha256(FIRMWARE).hexdigest())
        )

    def installer_hash(self):
        return re.search(r"^firmware_sha=([a-f0-9]{64})$", INSTALLER.read_text(), re.M)[1]

    def run_extractor(self, *args, **overrides):
        return subprocess.run(
            [sys.executable, str(self.extractor), *args],
            cwd=self.output,
            env={**self.env, **overrides},
            text=True,
            capture_output=True,
        )

    def assert_pull(self, *adb_options):
        arguments = json.loads(self.log.read_text())
        self.assertEqual(arguments[:-1], [*adb_options, "pull", ANDROID_PATH])

    def test_digest_matches_installer(self):
        self.assertIn(f'FIRMWARE_SHA256 = "{self.installer_hash()}"', EXTRACTOR.read_text())

    def test_pulls_verified_firmware_into_current_directory_with_private_permissions(self):
        result = self.run_extractor()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assert_pull()
        destination = self.output / FIRMWARE_NAME
        self.assertEqual(destination.read_bytes(), FIRMWARE)
        self.assertEqual(stat.S_IMODE(destination.stat().st_mode), 0o600)
        self.assertIn(str(destination), result.stdout)
        self.assertEqual(list(self.output.iterdir()), [destination])

    def test_selects_device_serial_and_output_directory(self):
        result = self.run_extractor("--serial", "TEST-123", "--output-dir", str(self.root))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assert_pull("-s", "TEST-123")
        self.assertEqual((self.root / FIRMWARE_NAME).read_bytes(), FIRMWARE)
        self.assertEqual(list(self.output.iterdir()), [])

    def test_missing_adb(self):
        self.adb.unlink()
        result = self.run_extractor()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("ADB was not found", result.stderr)
        self.assertEqual(list(self.output.iterdir()), [])

    def test_adb_failure_cleans_up_partial_pull(self):
        for error in (
            "no devices/emulators found",
            "more than one device/emulator",
            "device unauthorized",
            "remote open failed: Permission denied",
        ):
            with self.subTest(error=error):
                result = self.run_extractor(ADB_ERROR=error)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(error, result.stderr)
                self.assertEqual(list(self.output.iterdir()), [])

    def test_unexpected_digest_leaves_no_output(self):
        result = self.run_extractor(ADB_PAYLOAD="unexpected synthetic firmware")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Unexpected SHA-256", result.stderr)
        self.assertEqual(list(self.output.iterdir()), [])

    def test_refuses_to_replace_existing_output(self):
        destination = self.output / FIRMWARE_NAME
        destination.write_bytes(b"existing firmware")
        result = self.run_extractor()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Refusing to overwrite", result.stderr)
        self.assertFalse(self.log.exists())
        self.assertEqual(destination.read_bytes(), b"existing firmware")

    def test_refuses_to_replace_dangling_output_symlink(self):
        destination = self.output / FIRMWARE_NAME
        target = self.root / "absent"
        destination.symlink_to(target)
        result = self.run_extractor()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Refusing to overwrite", result.stderr)
        self.assertFalse(self.log.exists())
        self.assertEqual(destination.readlink(), target)
        self.assertFalse(target.exists())

    def test_refuses_to_create_output_directory(self):
        destination = self.root / "absent"
        result = self.run_extractor("--output-dir", str(destination))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Expected an existing output directory", result.stderr)
        self.assertFalse(self.log.exists())
        self.assertFalse(destination.exists())


if __name__ == "__main__":
    unittest.main()
