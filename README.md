# JD9522TS Linux driver

This driver enables the Jadard JD9522TS SPI touchscreen on the Mangmi Air X
**MQ66B** with the BM5460BB1 panel. Tester release `v0.1.0-rc1` targets
OpenABL v1.4 with MQ66B selected and ROCKNIX nightly 2026-12-25, build
`ee0f2ff591ccae8a89176d1d7c6e1e66e33b9a81`, with AArch64 Linux `7.3.5`.

## Test on a spare SD card

Open **Releases** on the repository page and select `v0.1.0-rc1`. Download the
tester archive and its SHA-256 sidecar. Use a spare ROCKNIX SD card, keep a
known-good card available, and provide your own `Jadard_firmware.bin` from
your working Android installation. Follow the [tester guide](release/README.md)
to verify the firmware and kit, install over SSH, and restore the original
device tree if needed.

On the spare card, a manual module load verified firmware startup, five
simultaneous contacts with independent releases, and touch after resume. A
subsequent cold boot verified automatic module loading and touch in the
ROCKNIX interface. The tester installer passed offline tests. A full
distribution image with the source patch still needs hardware testing.

## Apply the ROCKNIX distribution patch

From this repository root, set `ROCKNIX_CHECKOUT` to the absolute path of a
clean ROCKNIX distribution checkout at
`ee0f2ff591ccae8a89176d1d7c6e1e66e33b9a81`. Check the
[distribution patch](rocknix-sm6115-jd9522ts.patch) before applying it.

```sh
ROCKNIX_CHECKOUT=/path/to/rocknix-distribution
git -C "$ROCKNIX_CHECKOUT" apply --check "$PWD/rocknix-sm6115-jd9522ts.patch" &&
  git -C "$ROCKNIX_CHECKOUT" apply "$PWD/rocknix-sm6115-jd9522ts.patch"
```

The patch adds the MQ66B device tree node and enables the driver as an SM6115
kernel module. Touch input requires the owner's firmware and module parameters
`load_ram=1 enable_input=1`. The tester guide also documents the standalone
module and DTB build from the pinned public sources.

## Run the installer tests

On a Linux host with Python 3 and standard shell utilities, run the tests from
this repository root. They use synthetic inputs and simulated device commands.

```sh
sh -n release/jd9522ts.sh
python3 -B -m unittest discover -s release -p test_installer.py -v
```

## Licenses

The driver uses [GPL version 2 only](licenses/GPL-2.0). The binding is
dual licensed under GPL version 2 only or [BSD-2-Clause](licenses/BSD-2-Clause).
See [BSD-3-Clause](licenses/BSD-3-Clause) and the tester guide for
Device Tree source notices.
