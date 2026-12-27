"""Exercise the installer with synthetic files and simulated device commands."""

import hashlib
from itertools import permutations
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest


INSTALLER = Path(__file__).with_name("jd9522ts.sh")
DTB = "sm6115-mangmi-air-x-mq66b.dtb"
MODULE = "jd9522ts.ko"
FIRMWARE = "Jadard_firmware.bin"
MODEL = b"MANGMI Air X MQ66B\0"
VERMAGIC = "7.3.5 SMP preempt mod_unload aarch64"
ORIGINAL = b"synthetic original dtb\n"
PAYLOAD = {
    DTB: b"synthetic patched dtb\n",
    MODULE: b"synthetic module\n",
    FIRMWARE: b"synthetic firmware\n",
}
SUPPORTED_BUILDS = {
    "20261225": "ee0f2ff591ccae8a89176d1d7c6e1e66e33b9a81",
    "20261226": "39580f60ab8815971d4cdc4d7b3c742fa5ab6cf7",
    "20261227": "74962532e9c9a92e47e7fa1d27a01b6d2ec5bd3e",
    "20261230": "434bb0281d03eecbca42fcb17e7d8da65f0d2fbe",
}


def os_release(date, build):
    return (
        'OS_NAME="ROCKNIX"\n'
        f'OS_VERSION="{date}"\n'
        'OS_BUILD="nightly"\n'
        f'BUILD_ID="{build}"\n'
    )


OS_RELEASE = os_release("20261225", SUPPORTED_BUILDS["20261225"])

DEVICE_COMMANDS = r"""
import os
from pathlib import Path
import sys

root = Path(os.environ["INSTALLER_FIXTURE"])
command = Path(sys.argv[0]).name
arguments = sys.argv[1:]
if command == "uname":
    values = {"-r": ("TEST_KERNEL", "7.3.5"), "-m": ("TEST_ARCH", "aarch64")}
    key, default = values[arguments[0]]
    print(os.environ.get(key, default))
elif command == "id":
    assert arguments == ["-u"], arguments
    print(os.environ.get("TEST_UID", "0"))
elif command == "modinfo":
    assert arguments[:2] == ["-F", "vermagic"], arguments
    if arguments[2] == "himax_hx83112a":
        name = "TEST_REFERENCE_VERMAGIC"
    else:
        assert Path(arguments[2]) == root / "tester files/jd9522ts.ko", arguments
        name = "TEST_CANDIDATE_VERMAGIC"
    print(os.environ.get(name, "7.3.5 SMP preempt mod_unload aarch64"))
elif command == "mount":
    assert arguments[0] == "-o" and Path(arguments[2]) == root / "flash", arguments
    mode = {"remount,ro": "ro", "remount,rw": "rw"}[arguments[1]]
    with (root / "mount-calls").open("a") as log:
        log.write(mode + "\n")
    if mode == os.environ.get("TEST_FAIL_MOUNT"):
        sys.exit(1)
    mountinfo = root / "mountinfo"
    lines = []
    for line in mountinfo.read_text().splitlines():
        fields = line.split()
        if Path(fields[4]) == root / "flash":
            fields[5] = mode + ",noatime"
        lines.append(" ".join(fields) + "\n")
    mountinfo.write_text("".join(lines))
elif command == "mv":
    if os.environ.get("TEST_FAIL_DTB_RENAME") and Path(arguments[-1]).parent == root / "flash/dtbs":
        sys.exit(1)
    os.execv(os.environ["TEST_REAL_MV"], ["mv", *arguments])
else:
    raise AssertionError(f"Unexpected device command {command}")
"""


class InstallerTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.flash = self.root / "flash"
        self.storage = self.root / "storage"
        self.dtb = self.flash / "dtbs" / DTB
        self.mountinfo = self.root / "mountinfo"
        self.os_release = self.root / "os-release"
        self.model = self.root / "device-tree-model"
        self.card_type = self.root / "sys/block/mmcblk4/device/type"
        self.kit = self.root / "tester files"
        self.script = self.kit / INSTALLER.name
        self.overlay = self.storage / ".config/jd9522ts"
        self.backup = self.overlay / "original.dtb"
        self.module = self.overlay / "lib/modules/7.3.5/extra" / MODULE
        self.firmware = self.overlay / "lib/firmware" / FIRMWARE
        self.options = self.storage / ".config/modprobe.d/jd9522ts.conf"
        self.overlay_conf = self.storage / ".cache/kernel-overlays/jd9522ts.conf"
        self.installed_files = {
            self.module: PAYLOAD[MODULE],
            self.firmware: PAYLOAD[FIRMWARE],
            self.options: b"options jd9522ts load_ram=1 enable_input=1\n",
            self.overlay_conf: b"/storage/.config/jd9522ts\n",
        }

        self.write(self.dtb, ORIGINAL)
        self.storage.mkdir()
        self.set_mounts()
        self.os_release.write_text(OS_RELEASE)
        self.model.write_bytes(MODEL)
        self.write(self.card_type, b"SD\n")
        for name, contents in PAYLOAD.items():
            self.write(self.kit / name, contents)
        self.write_fixture_installer()
        self.env = self.mock_device_commands()

    @staticmethod
    def write(path, contents):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(contents)

    def set_mounts(self, flash_mode="ro", storage_mode="rw", storage_disk="4", storage_fs="ext4"):
        self.mountinfo.write_text(
            f"31 24 179:33 / {self.flash} {flash_mode},noatime - vfat /dev/mmcblk4p1 ro\n"
            f"32 24 179:34 / {self.storage} {storage_mode},noatime"
            f" - {storage_fs} /dev/mmcblk{storage_disk}p2 rw\n"
        )

    def write_fixture_installer(self):
        # The installed script has fixed target paths and artifact hashes.
        # Change only those literals in this temporary copy.
        paths = {
            "flash": self.flash,
            "storage": self.storage,
            "mountinfo": self.mountinfo,
            "os_release": self.os_release,
            "model": self.model,
            "sys_block": self.root / "sys/block",
        }
        inputs = {
            "original_sha": ORIGINAL,
            "patched_sha": PAYLOAD[DTB],
            "module_sha": PAYLOAD[MODULE],
            "firmware_sha": PAYLOAD[FIRMWARE],
        }
        substitutions = {key: shlex.quote(str(value)) for key, value in paths.items()}
        substitutions.update(
            {key: hashlib.sha256(contents).hexdigest() for key, contents in inputs.items()}
        )
        script = INSTALLER.read_text()
        for key, value in substitutions.items():
            script, count = re.subn(rf"^{key}=.*$", f"{key}={value}", script, flags=re.MULTILINE)
            self.assertEqual(count, 1, key)
        self.script.write_text(script)

    def mock_device_commands(self):
        bin_path = self.root / "bin"
        bin_path.mkdir()
        shim = bin_path / "device-command"
        shim.write_text(f"#!{sys.executable}\n{DEVICE_COMMANDS}")
        shim.chmod(0o755)
        for name in ("uname", "id", "modinfo", "mount", "mv"):
            (bin_path / name).symlink_to(shim)
        real_mv = shutil.which("mv")
        self.assertIsNotNone(real_mv)
        return {
            "PATH": f"{bin_path}:{os.defpath}",
            "INSTALLER_FIXTURE": str(self.root),
            "TEST_REAL_MV": real_mv,
        }

    def run_installer(self, *args, **env):
        return subprocess.run(
            ["sh", str(self.script.relative_to(self.root)), *args],
            cwd=self.root,
            env=self.env | env,
            capture_output=True,
            text=True,
            timeout=10,
        )

    def mount_calls(self):
        path = self.root / "mount-calls"
        return path.read_text().splitlines() if path.exists() else []

    def snapshot(self):
        artifacts = {}
        for top in (self.flash, self.storage):
            for path in top.rglob("*"):
                if path.is_symlink():
                    state = ("link", os.readlink(path))
                elif path.is_file():
                    state = ("file", path.read_bytes())
                else:
                    state = ("directory",)
                artifacts[path] = state
        return artifacts

    def assert_refused(self, action, diagnostic, **env):
        before = self.snapshot()
        old_mounts = self.mount_calls()
        completed = self.run_installer(action, **env)
        self.assertNotEqual(completed.returncode, 0)
        self.assertIn(diagnostic, completed.stderr)
        self.assertEqual(self.snapshot(), before)
        self.assertEqual(self.mount_calls(), old_mounts)

    def assert_success(self, *args, **env):
        completed = self.run_installer(*args, **env)
        self.assertEqual(completed.returncode, 0, completed.stderr)
        return completed.stdout

    def test_default_check_is_read_only_without_root(self):
        before = self.snapshot()
        self.assertIn("checks passed", self.assert_success(TEST_UID="1000"))
        self.assertEqual(self.snapshot(), before)
        self.assertEqual(self.mount_calls(), [])

    def test_wrong_release_fields_are_rejected(self):
        for field, value in (
            ("OS_NAME", "another-system"),
            ("OS_BUILD", "stable"),
            ("OS_VERSION", "20261228"),
            ("BUILD_ID", "another-build"),
        ):
            with self.subTest(field=field):
                self.os_release.write_text(re.sub(rf'{field}="[^"]*"', f'{field}="{value}"', OS_RELEASE))
                self.assert_refused("install", "exact ROCKNIX nightly")
        self.os_release.write_text(OS_RELEASE + 'OS_BUILD="nightly"\n')
        self.assert_refused("install", "exact ROCKNIX nightly")

    def test_mismatched_nightly_dates_and_build_ids_are_rejected(self):
        for date, build_date in permutations(SUPPORTED_BUILDS, 2):
            build = SUPPORTED_BUILDS[build_date]
            self.os_release.write_text(os_release(date, build))
            for action in ("check", "install", "uninstall"):
                with self.subTest(date=date, build=build, action=action):
                    self.assert_refused(action, "exact ROCKNIX nightly")

    def test_wrong_model_kernel_and_vermagic_are_rejected(self):
        self.model.write_bytes(b"MANGMI Air X MQ66\0")
        self.assert_refused("install", "MANGMI Air X MQ66B")
        self.model.write_bytes(MODEL)
        self.assert_refused("install", "AArch64 ROCKNIX kernel", TEST_ARCH="x86_64")
        self.assert_refused("install", "AArch64 ROCKNIX kernel", TEST_KERNEL="7.3.6")
        self.assert_refused("install", "Himax module vermagic", TEST_REFERENCE_VERMAGIC="wrong")
        self.assert_refused("install", "candidate module vermagic", TEST_CANDIDATE_VERMAGIC="wrong")

    def test_non_sd_or_unexpected_mounts_are_rejected(self):
        self.card_type.write_text("MMC\n")
        self.assert_refused("install", "must be an SD card")
        self.card_type.write_text("SD\n")
        self.set_mounts(flash_mode="rw")
        self.assert_refused("install", "read-only FAT mount")
        self.set_mounts(storage_mode="ro")
        self.assert_refused("install", "writable ext4 mount")
        self.set_mounts(storage_fs="btrfs")
        self.assert_refused("install", "writable ext4 mount")
        self.set_mounts(storage_disk="3")
        self.assert_refused("install", "same SD card")
        self.set_mounts()
        with self.mountinfo.open("a") as mountinfo:
            mountinfo.write(f"33 31 0:44 / {self.dtb.parent} rw - tmpfs tmpfs rw\n")
        self.assert_refused("install", "Unexpected mount")

    def test_install_requires_root(self):
        self.assert_refused("install", "as root", TEST_UID="1000")

    def test_missing_modified_and_symlinked_payloads_are_rejected(self):
        firmware = self.kit / FIRMWARE
        firmware.unlink()
        self.assert_refused("check", FIRMWARE)
        firmware.write_bytes(b"wrong firmware")
        self.assert_refused("install", "Unexpected SHA-256")
        alternate = self.root / "firmware-copy"
        alternate.write_bytes(PAYLOAD[FIRMWARE])
        firmware.unlink()
        firmware.symlink_to(alternate)
        self.assert_refused("install", "Expected a regular file")

    def test_symlinked_directory_and_dangling_destination_are_rejected(self):
        target = self.root / "elsewhere"
        target.mkdir()
        config = self.storage / ".config"
        config.symlink_to(target, target_is_directory=True)
        self.assert_refused("install", "Expected a directory")
        self.assertEqual(list(target.iterdir()), [])
        config.unlink()
        self.options.parent.mkdir(parents=True)
        self.options.symlink_to(target / "missing")
        self.assert_refused("install", "Expected a regular file")
        self.assertEqual(list(target.iterdir()), [])

    def test_conflicting_managed_and_overlay_files_are_rejected(self):
        self.write(self.options, b"options jd9522ts load_ram=0\n")
        self.assert_refused("install", "Unexpected SHA-256")
        self.assert_refused("uninstall", "Unexpected SHA-256")
        self.options.unlink()
        other_overlay_file = self.firmware.parent / ".foreign-firmware"
        self.write(other_overlay_file, b"unrelated\n")
        self.assert_refused("install", "Unexpected overlay entry")
        other_overlay_file.unlink()
        self.write(self.storage / ".config/firmware" / FIRMWARE, PAYLOAD[FIRMWARE])
        self.assert_refused("check", "competing firmware")

    def test_unknown_dtb_and_missing_or_wrong_backup_are_rejected(self):
        self.dtb.write_bytes(b"unknown dtb")
        self.assert_refused("install", "Unexpected MQ66B DTB")
        self.assert_refused("uninstall", "Unexpected MQ66B DTB")
        self.dtb.write_bytes(PAYLOAD[DTB])
        self.assert_refused("uninstall", "original.dtb")
        self.write(self.backup, b"unknown original")
        self.assert_refused("uninstall", "Unexpected SHA-256")
        self.assert_refused("install", "Unexpected SHA-256")

    def test_uninstall_refuses_changed_overlay_before_restoring_dtb(self):
        self.assert_success("install")
        self.module.write_bytes(b"unknown module")
        self.assert_refused("uninstall", "Unexpected SHA-256")
        self.assertEqual(self.dtb.read_bytes(), PAYLOAD[DTB])

    def test_existing_matching_files_without_backup_are_not_claimed_or_removed(self):
        for path, contents in self.installed_files.items():
            self.write(path, contents)
        for action in ("check", "install", "uninstall"):
            with self.subTest(action=action):
                self.assert_refused(action, "original.dtb")

    def test_round_trip_and_retries_with_no_source_payload_for_uninstall(self):
        unrelated = self.storage / ".config/modprobe.d/unrelated.conf"
        self.write(unrelated, b"# leave this file alone\n")
        self.assertIn("Installation verified", self.assert_success("install"))
        self.assertEqual(self.mount_calls(), ["rw", "ro"])
        self.assertEqual(self.dtb.read_bytes(), PAYLOAD[DTB])
        self.assertEqual(self.backup.read_bytes(), ORIGINAL)
        for path, contents in self.installed_files.items():
            self.assertEqual(path.read_bytes(), contents, path)
        self.assert_success("check")
        self.assert_success("install")
        self.assertEqual(self.mount_calls(), ["rw", "ro"])

        for name in PAYLOAD:
            (self.kit / name).unlink()
        self.assertIn("Original DTB verified", self.assert_success("uninstall"))
        self.assertEqual(self.mount_calls(), ["rw", "ro", "rw", "ro"])
        self.assertEqual(self.dtb.read_bytes(), ORIGINAL)
        self.assertEqual(self.backup.read_bytes(), ORIGINAL)
        self.assertEqual(unrelated.read_bytes(), b"# leave this file alone\n")
        for path in self.installed_files:
            self.assertFalse(path.exists(), path)
        self.assert_success("uninstall")
        self.assertEqual(self.mount_calls(), ["rw", "ro", "rw", "ro"])

    def test_supported_nightly_round_trips(self):
        for date, build in SUPPORTED_BUILDS.items():
            with self.subTest(date=date):
                self.os_release.write_text(os_release(date, build))
                self.assert_success("check")
                self.assert_success("install")
                self.assertEqual(self.dtb.read_bytes(), PAYLOAD[DTB])
                self.assert_success("uninstall")
                self.assertEqual(self.dtb.read_bytes(), ORIGINAL)

    def test_failed_rename_leaves_verified_original_and_restores_read_only(self):
        completed = self.run_installer("install", TEST_FAIL_DTB_RENAME="1")
        self.assertNotEqual(completed.returncode, 0)
        self.assertIn("Could not replace the MQ66B DTB", completed.stderr)
        self.assertEqual(self.mount_calls(), ["rw", "ro"])
        self.assertEqual(self.dtb.read_bytes(), ORIGINAL)
        self.assertEqual(self.backup.read_bytes(), ORIGINAL)
        self.assertEqual(list(self.dtb.parent.iterdir()), [self.dtb])
        self.assertFalse((self.storage / ".jd9522ts.lock").exists())
        self.assert_success("install")

    def test_read_only_remount_failure_is_reported(self):
        completed = self.run_installer("install", TEST_FAIL_MOUNT="ro")
        self.assertNotEqual(completed.returncode, 0)
        self.assertIn("Could not restore", completed.stderr)
        self.assertNotIn("Installation verified", completed.stdout)
        self.assertEqual(self.mount_calls(), ["rw", "ro", "ro"])
        self.assertEqual(self.backup.read_bytes(), ORIGINAL)

    def test_existing_installer_lock_is_preserved(self):
        (self.storage / ".jd9522ts.lock").mkdir()
        self.assert_refused("install", "acquire the installer lock")


if __name__ == "__main__":
    unittest.main()
