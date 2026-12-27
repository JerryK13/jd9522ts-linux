# Mangmi Air X MQ66B Touchscreen Driver

This driver enables the **Jadard JD9522TS touchscreen controller** in ROCKNIX
on the Mangmi Air X **MQ66B**, the model with the **BM5460BB1 display panel**. A
patched device tree blob (DTB) identifies the controller to Linux. The
driver loads its firmware into volatile RAM and reports touch events
without writing to controller flash.

## Choose an installation path

Both paths require the SM6115 build of
[ROCKNIX nightly 20261225](https://github.com/ROCKNIX/distribution-nightly/releases/tag/nightly-20261225)
on an SD card. The release excludes `Jadard_firmware.bin`. Use a copy from the handheld's Android
installation. The installer configures RAM firmware loading and touch input.
There is no separate configuration download.
[Requirements](release/README.md#check-the-target-and-prepare-an-sd-card)
· [Firmware extraction](release/README.md#copy-the-firmware-from-android)
· [SD card recovery](release/README.md#recover-with-an-sd-reader)

1. **Use the prebuilt release.** The driver package includes the module, DTB,
   and installer. [v0.1.0-rc1 release](https://github.com/JerryK13/jd9522ts-linux/releases/tag/v0.1.0-rc1)
   · [Install the prebuilt release](release/README.md#use-the-prebuilt-release)
2. **Build from Git source.** Compile the module and DTB from the pinned
   sources, then use the same installation procedure. [Build from Git source](release/README.md#build-from-git-source)

## Test status

A manual module load verified firmware startup, five simultaneous contacts
with independent releases, and touch after resume. A subsequent cold boot
verified automatic module loading and touch in the ROCKNIX interface. The
installer passed offline tests. The full distribution image with the source
patch and touch after resume on an automatic-load boot still need hardware
verification.

## Contribute

For source layout, offline tests, and ROCKNIX distribution integration,
see the [contributor guide](CONTRIBUTING.md).

## Licenses

The driver uses [GPL version 2 only](licenses/GPL-2.0). The binding is
dual licensed under GPL version 2 only or [BSD-2-Clause](licenses/BSD-2-Clause).
See [BSD-3-Clause](licenses/BSD-3-Clause) and the [device tree notices](release/README.md#source-and-notices).
