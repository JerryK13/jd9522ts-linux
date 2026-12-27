#!/usr/bin/env python3
"""Use ADB to extract and verify the Android firmware required by the driver package."""

import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile


FIRMWARE_NAME = "Jadard_firmware.bin"
ANDROID_PATH = f"/vendor/firmware/{FIRMWARE_NAME}"
FIRMWARE_SHA256 = "cf59de4eec51a9baab4da6a0db217df16b1419bf659ab8578072e5c6c9228959"


def extract_firmware(output_dir, serial):
    output_dir = output_dir.absolute()
    if not output_dir.is_dir():
        raise RuntimeError(f"Expected an existing output directory at {output_dir}.")

    destination = output_dir / FIRMWARE_NAME
    if os.path.lexists(destination):
        raise FileExistsError(destination)

    command = ["adb"]
    if serial is not None:
        command.extend(["-s", serial])

    with tempfile.TemporaryDirectory(prefix=".jd9522ts-", dir=output_dir) as temporary_dir:
        firmware = Path(temporary_dir) / FIRMWARE_NAME
        try:
            result = subprocess.run(
                [*command, "pull", ANDROID_PATH, str(firmware)],
                capture_output=True,
                text=True,
                errors="replace",
            )
        except FileNotFoundError as error:
            raise RuntimeError("ADB was not found. Put Android Platform-Tools on PATH.") from error

        if result.returncode:
            detail = result.stderr.strip() or result.stdout.strip()
            detail = detail or f"ADB exited with status {result.returncode}."
            raise RuntimeError(f"ADB could not read {ANDROID_PATH}.\n{detail}")

        digest = hashlib.sha256(firmware.read_bytes()).hexdigest()
        if digest != FIRMWARE_SHA256:
            raise RuntimeError(
                f"Unexpected SHA-256 for {FIRMWARE_NAME}.\n"
                f"Expected {FIRMWARE_SHA256}.\n"
                f"Received {digest}."
            )

        firmware.chmod(0o600)
        # A hard link publishes the verified file without replacing an existing entry.
        os.link(firmware, destination)

    return destination


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--serial", help="ADB serial of the Android device")
    parser.add_argument(
        "--output-dir",
        type=Path,
        default=Path("."),
        help="existing output directory (default: current directory)",
    )
    args = parser.parse_args()

    try:
        destination = extract_firmware(args.output_dir, args.serial)
    except FileExistsError:
        parser.exit(1, f"Refusing to overwrite {args.output_dir.absolute() / FIRMWARE_NAME}.\n")
    except (OSError, RuntimeError) as error:
        parser.exit(1, f"Could not extract firmware. {error}\n")
    except KeyboardInterrupt:
        parser.exit(1, "Firmware extraction interrupted.\n")

    print(f"Saved verified firmware to {destination}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
