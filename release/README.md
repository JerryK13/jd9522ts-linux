# JD9522TS touchscreen tester kit for the Mangmi Air X MQ66B

Version `0.1.0-rc1` targets the Mangmi Air X **MQ66B** with the BM5460BB1
panel, OpenABL v1.4 with MQ66B selected, and the ROCKNIX nightly dated
2026-12-25. The nightly uses Linux `7.3.5` on AArch64 and ROCKNIX
distribution build `ee0f2ff591ccae8a89176d1d7c6e1e66e33b9a81`.
Use only that combination. A matching kernel release alone does not establish
compatibility. Uninstall before updating ROCKNIX.

Use an owner-approved spare ROCKNIX SD card. Keep a known-good card and an SD
reader available in case the test card fails to boot. You need root SSH access
to the test system and your own copy of `Jadard_firmware.bin` from the
working Android installation. Keep that file private. The required SHA-256 is
`cf59de4eec51a9baab4da6a0db217df16b1419bf659ab8578072e5c6c9228959`.

If your computer already has authorized ADB access to the device while it
runs Android, copy the readable firmware to a private directory on your
computer.

```sh
adb pull /vendor/firmware/Jadard_firmware.bin ./Jadard_firmware.bin
sha256sum Jadard_firmware.bin
```

Compare the digest with the required SHA-256 before uploading the file.

The supplied module started firmware in volatile controller RAM and reported five
simultaneous contacts with independent releases during a supervised manual
load. Touch passed a gesture check after resume on that manual-load boot. A
subsequent spare-card cold boot loaded the module automatically, and touch
worked in the ROCKNIX graphical interface. The tester installer was verified
offline. The full distribution image with the source patch and post-resume
touch after an automatic load still need verification.

## Verify and upload the kit

1. On your computer, put the archive and its `.sha256` sidecar in the same
   directory. Verify the archive before extracting it, then verify every
   packaged file.

   ```sh
   sha256sum -c jd9522ts-mq66b-20261225-v0.1.0-rc1.tar.gz.sha256 &&
     tar -xzf jd9522ts-mq66b-20261225-v0.1.0-rc1.tar.gz &&
     cd jd9522ts-mq66b-20261225-v0.1.0-rc1 &&
     sha256sum -c SHA256SUMS
   ```

2. From the extracted kit, set your device address and the path to your copy
   of the firmware. Create a fresh private staging directory on ROCKNIX and
   upload the four runtime files.

   ```sh
   target=root@ROCKNIX_IP
   firmware=/path/to/Jadard_firmware.bin
   stage=$(ssh "$target" 'umask 077; mktemp -d /tmp/jd9522ts.XXXXXX') &&
     scp jd9522ts.sh jd9522ts.ko sm6115-mangmi-air-x-mq66b.dtb "$target:$stage/" &&
     scp "$firmware" "$target:$stage/Jadard_firmware.bin" &&
     printf 'Staged on ROCKNIX in %s\n' "$stage"
   ```

   Replace `ROCKNIX_IP` with the device's IP address and
   `/path/to/Jadard_firmware.bin` with the path on your computer. The firmware
   must be named `Jadard_firmware.bin` in the same staging directory as the
   installer. Keep the printed staging path for the next step.

## Install on the spare SD card

1. Connect over SSH and check compatibility and inputs before installation.

   ```sh
   ssh "$target"
   ```

   On ROCKNIX, replace `/tmp/jd9522ts.XXXXXX` with the printed staging path.

   ```sh
   cd /tmp/jd9522ts.XXXXXX &&
     sh jd9522ts.sh check
   ```

   Continue only if the check succeeds. Stop if the script reports an
   unexpected firmware hash, device, build, DTB, or existing installation.

2. From that directory, install the module, firmware, overlay configuration,
   and MQ66B device tree. This writes persistent files to the test SD card.
   The driver uploads firmware to controller RAM and never programs the
   controller's flash.

   ```sh
   sh jd9522ts.sh install
   ```

   The installer preserves the original device tree at
   `/storage/.config/jd9522ts/original.dtb`. Before rebooting, verify the backup.

   ```sh
   printf '%s  %s\n' c6d1c9ebac6a3a0bef5e3ba53d86ffe287008918a6405f4b056dfb87fcbaa1ac \
     /storage/.config/jd9522ts/original.dtb | sha256sum -c -
   ```

3. If installation and backup verification succeeded, reboot manually.

   ```sh
   reboot
   ```

## Verify touch after boot

On ROCKNIX, look for the firmware-ready message and the named kernel input
device. The two module parameters should both read `Y`.

```sh
dmesg | grep -i jd9522ts
grep -A5 'Jadard JD9522TS Touchscreen' /proc/bus/input/devices
cat /sys/module/jd9522ts/parameters/load_ram /sys/module/jd9522ts/parameters/enable_input
```

Expect `JD9522TS RAM firmware ready` in the kernel log and
`Jadard JD9522TS Touchscreen` in the input list. Tap near each corner of
the screen and drag in the ROCKNIX interface. To inspect raw input, use
`evtest` on the event handler shown for the touchscreen. Check that contacts
move in the expected direction and that every contact releases. If the screen
fails, the controller repeatedly resets, or the touch interrupt count rises
continuously while idle, stop the test and restore the known-good card.

## Uninstall

If ROCKNIX boots and SSH works, upload only `jd9522ts.sh` from the extracted
kit to a fresh `/tmp` directory. Run uninstall as root over SSH.

```sh
target=root@ROCKNIX_IP
stage=$(ssh "$target" 'umask 077; mktemp -d /tmp/jd9522ts.XXXXXX') &&
  scp jd9522ts.sh "$target:$stage/" &&
  ssh "$target" "cd '$stage' && sh jd9522ts.sh uninstall"
```

The script restores the original DTB from its verified backup before removing
the installed overlay files and retains `/storage/.config/jd9522ts/original.dtb`.
After a successful uninstall, manually reboot to complete the rollback.

## Recover with an SD reader

If the test system fails to boot, power it down and switch to the known-good
SD card. To recover the spare card, insert only that card into an SD reader
and mount its boot and storage partitions on your computer.

1. On the storage partition, rename
   `.cache/kernel-overlays/jd9522ts.conf` and
   `.config/modprobe.d/jd9522ts.conf` to `jd9522ts.conf.disabled` in their
   respective directories if present.
2. Verify `.config/jd9522ts/original.dtb` on the storage partition with
   `sha256sum`. Its expected digest is
   `c6d1c9ebac6a3a0bef5e3ba53d86ffe287008918a6405f4b056dfb87fcbaa1ac`.
   If it differs or the backup is absent, keep using the known-good card.
3. Copy that verified file to
   `dtbs/sm6115-mangmi-air-x-mq66b.dtb` on the spare card's boot partition.
   Verify that the destination has the same digest, then safely eject the
   spare card.

## Rebuild the module and device tree

Use Bash on a Linux build host with Git, GNU patch, GNU Make, an AArch64 GCC
and binutils toolchain, and standard kernel build dependencies including
Flex, Bison, bc, and the OpenSSL and ELF development headers. The tested
module was built with GCC 16.2.0. Keep newly built binaries separate from the
pinned installer inputs.

1. In a fresh build directory, obtain `linux-7.3.5.tar.xz` and check its
   digest. Use the same Bash session for the remaining steps.
   [Linux 7.3.5 source archive](https://cdn.kernel.org/pub/linux/kernel/v7.x/linux-7.3.5.tar.xz)

   ```bash
   set -e
   export LC_ALL=C ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
   printf '%s  %s\n' 8f293f83d54f0b7b9be56863ebc5e4ea79d73e530b4ae55c572be97ef39f0990 \
     linux-7.3.5.tar.xz | sha256sum -c -
   tar -xf linux-7.3.5.tar.xz
   git clone https://github.com/ROCKNIX/distribution.git rocknix
   git -C rocknix checkout --detach ee0f2ff591ccae8a89176d1d7c6e1e66e33b9a81
   ```

2. Set `kit` to the absolute path of your extracted tester kit. Apply the
   included board patch to the pinned distribution checkout, apply the ROCKNIX
   patch stack to the unpacked kernel, and copy the SM6115 configuration and
   device tree sources.

   ```bash
   kit=/path/to/jd9522ts-mq66b-20261225-v0.1.0-rc1
   d=rocknix/projects/ROCKNIX
   k=linux-7.3.5
   git -C rocknix apply "$kit/source/board/0001-sm6115-mq66b-add-jd9522ts-touchscreen.patch"
   for f in "$d"/packages/linux/patches/{mainline,7.3}/*.patch "$d"/devices/SM6115/patches/linux/*.patch; do
     patch -d "$k" -p1 --batch --forward < "$f"
   done
   cp -r "$d/devices/SM6115/linux/dts/." "$k/arch/arm64/boot/dts/"
   cp "$d/devices/SM6115/linux/linux.aarch64.conf" "$k/.config"
   "$k/scripts/config" --file "$k/.config" --set-str INITRAMFS_SOURCE ""
   ```

3. Build the kernel, matching symbol table, external module, and MQ66B DTB.

   ```bash
   make -C "$k" olddefconfig
   make -C "$k" -j2 vmlinux
   make -C "$k" -j2 drivers/input/touchscreen/himax_hx83112a.ko
   mkdir -p "$PWD/module-build"
   make -C "$k" M="$kit/source/driver" MO="$PWD/module-build" W=1 modules
   aarch64-linux-gnu-strip --strip-debug "$PWD/module-build/jd9522ts.ko"
   make -C "$k" DTC_FLAGS=-@ qcom/sm6115-mangmi-air-x-mq66b.dtb
   ```

   The module is in `module-build/jd9522ts.ko`. The DTB is in
   `linux-7.3.5/arch/arm64/boot/dts/qcom/`. This procedure builds the kernel
   and artifacts outside the distribution image build. Toolchains and build
   settings can change the resulting module hash.

For in-tree integration, apply `source/rocknix-sm6115-jd9522ts.patch` to a
separate clean checkout of the same distribution commit with `git apply`.
This patch already includes the board change, adds the binding and driver to
the kernel patch stack, and sets `CONFIG_TOUCHSCREEN_JD9522TS=m` for SM6115.
Build as usual for the pinned distribution with `PROJECT=ROCKNIX
DEVICE=SM6115 ARCH=aarch64 make image`. Both module parameters default to
off. Input requires the owner's firmware and `load_ram=1 enable_input=1`.

## Source and notices

The archive includes the module's production source and Kbuild, the Device
Tree binding and patches, and the applicable license texts. The driver uses
GPL version 2 only. The binding is dual licensed under GPL version 2 only or
BSD-2-Clause. See `source/licenses/GPL-2.0` and
`source/licenses/BSD-2-Clause`.

The MQ66B DTB is built from the pinned ROCKNIX and Linux sources identified
above. The modified `sm6115-mangmi-air-x-mq66b.dts` and included
`sm6115-mangmi-air-x-base.dtsi` carry the notice Copyright (c) 2025, ROCKNIX.
The included `sm6115.dtsi` carries the notice Copyright (c) 2021, Iskren
Chernev. See `source/licenses/BSD-3-Clause` for the licensing
terms for these Device Tree sources.
