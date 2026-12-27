# Mangmi Air X MQ66B touchscreen driver

This driver enables the **Jadard JD9522TS touchscreen controller** in ROCKNIX
on the Mangmi Air X **MQ66B**, the model with the **BM5460BB1 display panel**. A
patched device tree blob (DTB) identifies the controller to Linux. The
driver loads its firmware into volatile RAM and reports touch events
without writing to controller flash.

## Choose an installation path

Both paths require an SD card running one of the pinned ROCKNIX SM6115
nightlies `20261225`, `20261226`, `20261227`, or `20261230`. Use
`Jadard_firmware.bin` from the handheld's Android installation.
The installer configures RAM firmware loading and touch input.
[Requirements](release/README.md#check-the-target-and-prepare-an-sd-card)
· [Firmware extraction](release/README.md#copy-the-firmware-from-android)
· [ROCKNIX updates](release/README.md#update-rocknix)
· [SD card recovery](release/README.md#recover-with-an-sd-reader)

1. **Use the prebuilt release.** The v0.1.0-rc2 package includes the module,
   DTB, and installer. [Install the prebuilt release](release/README.md#use-the-prebuilt-release)
2. **Build from Git source.** Compile the module and DTB from the pinned
   sources, then use the same installation procedure. [Build from Git source](release/README.md#build-from-git-source)

## Test status

All five [touchscreen hardware tests](release/TESTING.md) passed on the MQ66B
with v0.1.0-rc2 and ROCKNIX nightly `20261230`.

## Contribute

For source layout, offline tests, and ROCKNIX distribution integration,
see the [contributor guide](CONTRIBUTING.md).

## Licenses

The driver uses [GPL version 2 only](licenses/GPL-2.0). The binding is
dual licensed under GPL version 2 only or [BSD-2-Clause](licenses/BSD-2-Clause).
See [BSD-3-Clause](licenses/BSD-3-Clause) and the [device tree notices](release/README.md#source-and-notices).
