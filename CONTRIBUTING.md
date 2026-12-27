# Contribute to the JD9522TS Linux driver

For installing or testing touch on the handheld, use the
[installation guide](release/README.md). It covers the prebuilt release,
the standalone module and device tree build, and SD card recovery.

## Find the source

- [Driver sources and Kbuild](driver/) cover SPI communication, hardware
  identification, firmware loading, and touch reporting.
- [Board sources](board/) contain the device tree binding and the MQ66B
  device tree patch for standalone builds.
- [Installer](release/jd9522ts.sh) and [firmware helper](release/extract_firmware.py)
  prepare the driver and firmware for installation on the SD card.

## Run the offline tests

On a Linux host with Python 3.7 or later and standard shell utilities, run
the installer syntax check and both test suites from the repository root.
The suites use synthetic inputs and simulate device commands.

```sh
sh -n release/jd9522ts.sh &&
  python3 -B -m unittest discover -s release -v
```

## Build a ROCKNIX distribution image

This optional procedure is for ROCKNIX maintainers. The distribution patch
includes the MQ66B board change, adds the binding and driver to the kernel
patch stack, and sets `CONFIG_TOUCHSCREEN_JD9522TS=m` for SM6115.
[Distribution patch](rocknix-sm6115-jd9522ts.patch)

1. Prepare a clean ROCKNIX distribution checkout at
   `ee0f2ff591ccae8a89176d1d7c6e1e66e33b9a81`. From the driver repository
   root, set `ROCKNIX_CHECKOUT` to the absolute path of that checkout.
   Check the patch before applying it.

   ```sh
   ROCKNIX_CHECKOUT=/path/to/rocknix-distribution
   git -C "$ROCKNIX_CHECKOUT" apply --check "$PWD/rocknix-sm6115-jd9522ts.patch" &&
     git -C "$ROCKNIX_CHECKOUT" apply "$PWD/rocknix-sm6115-jd9522ts.patch"
   ```

2. After the patch applies, build the image from the ROCKNIX checkout using
   the distribution's build environment.

   ```sh
   cd "$ROCKNIX_CHECKOUT" &&
     PROJECT=ROCKNIX DEVICE=SM6115 ARCH=aarch64 make image
   ```

Both module parameters default to off in a distribution image. To enable
touch, provide the verified `Jadard_firmware.bin`, set `load_ram=1` to load it
into volatile controller RAM, and set `enable_input=1` to report touch
events. The full distribution image with this patch still needs hardware
verification. [Firmware extraction guide](release/README.md#copy-the-firmware-from-android)
