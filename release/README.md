# Install Jadard JD9522TS touch support on the Mangmi Air X MQ66B

This guide installs ROCKNIX support for the Jadard JD9522TS touchscreen
controller on the MQ66B model with the BM5460BB1 display panel.

## Check the target and prepare an SD card

- **Handheld.** Use [OpenABL v1.4](https://github.com/OpenHandheldCollective/OpenABL/releases/tag/v1.4)
  with MQ66B selected and an SD card running one of the pinned ROCKNIX SM6115
  nightlies. All four use AArch64 Linux `7.3.5`. [Boot controls](https://github.com/OpenHandheldCollective/OpenABL/blob/v1.4/README.md#using-it)
- **Computer.** Use a shell with `sha256sum`, SSH and SCP clients, and root
  SSH access to ROCKNIX on the SD card.

| ROCKNIX SM6115 nightly | Distribution build ID |
| --- | --- |
| [20261225](https://github.com/ROCKNIX/distribution-nightly/releases/tag/nightly-20261225) | `ee0f2ff591ccae8a89176d1d7c6e1e66e33b9a81` |
| [20261226](https://github.com/ROCKNIX/distribution-nightly/releases/tag/nightly-20261226) | `39580f60ab8815971d4cdc4d7b3c742fa5ab6cf7` |
| [20261227](https://github.com/ROCKNIX/distribution-nightly/releases/tag/nightly-20261227) | `74962532e9c9a92e47e7fa1d27a01b6d2ec5bd3e` |
| [20261230](https://github.com/ROCKNIX/distribution-nightly/releases/tag/nightly-20261230) | `434bb0281d03eecbca42fcb17e7d8da65f0d2fbe` |

Installation replaces the DTB on the SD card. [Uninstall before updating ROCKNIX](#update-rocknix).
Run commands on your computer unless the step says to run them on ROCKNIX.
If you open a new shell, set any variables from earlier steps again.

## Choose an installation path

Use the prebuilt release below or follow the [source build appendix](#build-from-git-source).
Both paths use the same [firmware steps](#copy-the-firmware-from-android).

### Use the prebuilt release

Put the v0.1.0-rc2 package and its SHA-256 sidecar in the same directory.
From that directory, verify and extract the package, then verify the extracted
files.

```sh
sha256sum -c jd9522ts-mq66b-v0.1.0-rc2.tar.gz.sha256 &&
  tar -xzf jd9522ts-mq66b-v0.1.0-rc2.tar.gz &&
  cd jd9522ts-mq66b-v0.1.0-rc2 &&
  sha256sum -c SHA256SUMS &&
  package_dir="$PWD"
```

If a check fails, obtain a fresh copy. Keep the extracted directory for
installation and rollback.

The published v0.1.0-rc1 installer supports only nightly `20261225`.
[v0.1.0-rc1 release](https://github.com/JerryK13/jd9522ts-linux/releases/tag/v0.1.0-rc1)

## Copy the firmware from Android

Set the firmware directory on your computer.

```sh
firmware_dir="$HOME/jd9522ts-firmware"
mkdir -p "$firmware_dir"
```

If you already have `Jadard_firmware.bin`, [verify it before reusing it](#verify-an-existing-or-manually-copied-file).
If it is stored elsewhere, set `firmware_dir` to that directory's absolute path.

To extract the firmware, use a USB data cable and Android SDK Platform-Tools
with `adb` on your `PATH`. [Android SDK Platform-Tools](https://developer.android.com/tools/releases/platform-tools)

1. Boot Android.
   Enable **USB debugging** in developer options. Connect the handheld to
   your computer, unlock it, and tap **Allow** on the debugging prompt.
2. Run `adb devices -l`. Check that the handheld appears with status
   `device`. If ADB lists multiple devices, note the handheld's serial.
3. Choose one copy method.

### Use the firmware helper

The helper needs Python 3.7 or later and a filesystem that supports hard
links, such as a typical Linux home directory. It verifies the SHA-256
before saving `Jadard_firmware.bin` and refuses to replace an existing file.
By default it saves to the current directory. These commands use
`firmware_dir`.

- **Prebuilt release.** Download the helper and run it with `curl` and Python.
  [Download the helper directly](https://raw.githubusercontent.com/JerryK13/jd9522ts-linux/main/release/extract_firmware.py)

  ```sh
  curl -fL https://raw.githubusercontent.com/JerryK13/jd9522ts-linux/main/release/extract_firmware.py \
    -o "$firmware_dir/extract_firmware.py" &&
    python3 "$firmware_dir/extract_firmware.py" --output-dir "$firmware_dir"
  ```

- **Source build.** Run the helper from your Git checkout.

  ```sh
  python3 "$repo/release/extract_firmware.py" --output-dir "$firmware_dir"
  ```

If ADB lists multiple devices, add `--serial SERIAL` to the Python command,
replacing `SERIAL` with the handheld's serial. Once the helper reports that
it saved verified firmware, [upload the files](#verify-and-upload-the-files).

### Copy the firmware manually

Pull the file over ADB. If ADB lists multiple devices, use
`adb -s SERIAL pull` in place of `adb pull`.

```sh
firmware_file="$firmware_dir/Jadard_firmware.bin"
if [ -e "$firmware_file" ] || [ -L "$firmware_file" ]; then
  printf 'Destination already exists: %s\n' "$firmware_file" >&2
else
  adb pull /vendor/firmware/Jadard_firmware.bin "$firmware_file"
fi
```

### Verify an existing or manually copied file

Check the firmware against the required digest.

```sh
printf '%s  %s\n' cf59de4eec51a9baab4da6a0db217df16b1419bf659ab8578072e5c6c9228959 \
  "$firmware_dir/Jadard_firmware.bin" | sha256sum -c -
```

When `sha256sum` reports `OK`, [upload the files](#verify-and-upload-the-files).

### Resolve a firmware copy error

- For `unauthorized`, unlock Android and tap **Allow** on the USB debugging
  prompt. For an absent or `offline` device, check the USB cable and
  debugging setting, then run `adb devices -l` again.
- If ADB cannot read the file, check that the handheld is running the working
  Android installation. If the digest differs, stop. The installer requires
  a matching firmware file.
- If the destination already exists, verify it before reusing it or choose a
  different directory for extraction.

## Verify and upload the files

1. Boot ROCKNIX and find the handheld's IP address on your network.
2. Replace `ROCKNIX_IP` in the command below with that address. The command
   creates a temporary staging directory on ROCKNIX, uploads the four files,
   and opens a ROCKNIX shell in that directory. Leave `XXXXXX` as shown.
   `mktemp` fills it in automatically.

   ```sh
   target=root@ROCKNIX_IP
   stage=$(ssh "$target" 'umask 077; mktemp -d /tmp/jd9522ts.XXXXXX') &&
     scp "$package_dir/jd9522ts.sh" "$package_dir/jd9522ts.ko" \
       "$package_dir/sm6115-mangmi-air-x-mq66b.dtb" \
       "$firmware_dir/Jadard_firmware.bin" "$target:$stage/" &&
     ssh -t "$target" "cd '$stage' && exec sh"
   ```

   If a transfer fails, fix the connection or file error and run the block
   again to create a fresh staging directory.

## Install on the SD card

1. At the ROCKNIX shell, check the target and the uploaded files. Continue
   only if the check succeeds.

   ```sh
   sh jd9522ts.sh check
   ```

2. Install the files to the SD card and verify the original DTB backup.
   The installer sets `load_ram=1` for volatile firmware loading and
   `enable_input=1` for touch events.

   ```sh
   sh jd9522ts.sh install &&
     printf '%s  %s\n' c6d1c9ebac6a3a0bef5e3ba53d86ffe287008918a6405f4b056dfb87fcbaa1ac \
       /storage/.config/jd9522ts/original.dtb | sha256sum -c -
   ```

3. When installation and backup verification succeed, run `reboot` on
   ROCKNIX.

## Verify touch after boot

All five [touchscreen hardware tests](TESTING.md) passed on the MQ66B
with v0.1.0-rc2 and ROCKNIX nightly `20261230`.

## Uninstall

If ROCKNIX boots from the SD card and SSH works, run the same installer
you used for installation. For a source build, this is the copy pinned to your local
module digest. From your computer, use the same `target` and `package_dir`.
If you opened a new terminal, set `target` to `root@` followed by the
handheld's IP address and `package_dir` to the local directory containing your
installer.

```sh
stage=$(ssh "$target" 'umask 077; mktemp -d /tmp/jd9522ts.XXXXXX') &&
  scp "$package_dir/jd9522ts.sh" "$target:$stage/" &&
  ssh "$target" "cd '$stage' && sh jd9522ts.sh uninstall"
```

The installer restores the original DTB, removes the overlay files, and
keeps the DTB backup. After successful uninstall, reboot ROCKNIX.

## Update ROCKNIX

The SM6115 updater replaces the patched DTB on the SD card with the stock
DTB and invokes the internal bootloader updater, `updateabl`.
[ROCKNIX SM6115 update script](https://github.com/ROCKNIX/distribution/blob/39580f60ab8815971d4cdc4d7b3c742fa5ab6cf7/projects/ROCKNIX/devices/SM6115/bootloader/update.sh)

1. [Uninstall touch support](#uninstall) while still on the current nightly.
   If you installed manually without the installer backup, first use your
   manual rollback procedure to restore a verified stock DTB and remove or
   move the manual overlay files out of the installer-managed paths.
2. Update ROCKNIX and boot the new nightly. Confirm the nightly and build ID
   match a pair in [the supported builds table](#check-the-target-and-prepare-an-sd-card).
3. [Upload the v0.1.0-rc2 files](#verify-and-upload-the-files) and
   [install the driver](#install-on-the-sd-card). After rebooting, [verify touch](#verify-touch-after-boot).

## Recover with an SD reader

If ROCKNIX fails to boot or SSH is unavailable, power off the handheld and
insert the ROCKNIX SD card into a reader. Mount its boot partition and ext4
storage partition on a computer that can access both.

1. Verify `.config/jd9522ts/original.dtb` on the storage partition with
   `sha256sum`. Its expected digest is
   `c6d1c9ebac6a3a0bef5e3ba53d86ffe287008918a6405f4b056dfb87fcbaa1ac`.
   If the backup is absent or the digest differs, stop before replacing the DTB.
2. On the storage partition, rename
   `.cache/kernel-overlays/jd9522ts.conf` and
   `.config/modprobe.d/jd9522ts.conf` to `jd9522ts.conf.disabled` in their
   respective directories if present.
3. Copy the verified file to
   `dtbs/sm6115-mangmi-air-x-mq66b.dtb` on the boot partition. Verify that
   the destination has the same digest, then safely eject the SD card.

## Build from Git source

Use Bash on a Linux build host with Git, GNU patch, GNU Make, an AArch64 GCC
and binutils toolchain, and standard kernel build dependencies including
Flex, Bison, bc, and the OpenSSL and ELF development headers. The prebuilt
module used GCC 16.2.0. Use a fresh build directory and the same Bash session
for all steps.

1. Put `linux-7.3.5.tar.xz` in the build directory. Verify and unpack it, then
   clone the driver source and check out the pinned ROCKNIX distribution.
   [Linux 7.3.5 source archive](https://cdn.kernel.org/pub/linux/kernel/v7.x/linux-7.3.5.tar.xz)

   ```bash
   set -e
   export LC_ALL=C ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
   printf '%s  %s\n' 8f293f83d54f0b7b9be56863ebc5e4ea79d73e530b4ae55c572be97ef39f0990 \
     linux-7.3.5.tar.xz | sha256sum -c -
   tar -xf linux-7.3.5.tar.xz
   git clone --branch main https://github.com/JerryK13/jd9522ts-linux.git
   repo="$PWD/jd9522ts-linux"
   git clone https://github.com/ROCKNIX/distribution.git rocknix
   git -C rocknix checkout --detach ee0f2ff591ccae8a89176d1d7c6e1e66e33b9a81
   ```

2. Apply the board patch from the driver checkout to the distribution
   checkout. Apply the ROCKNIX patch stack to the unpacked kernel, then copy
   the SM6115 configuration and device tree sources.

   ```bash
   d=rocknix/projects/ROCKNIX
   k=linux-7.3.5
   git -C rocknix apply "$repo/board/0001-sm6115-mq66b-add-jd9522ts-touchscreen.patch"
   for f in "$d"/packages/linux/patches/{mainline,7.3}/*.patch "$d"/devices/SM6115/patches/linux/*.patch; do
     patch -d "$k" -p1 --batch --forward < "$f"
   done
   cp -r "$d/devices/SM6115/linux/dts/." "$k/arch/arm64/boot/dts/"
   cp "$d/devices/SM6115/linux/linux.aarch64.conf" "$k/.config"
   "$k/scripts/config" --file "$k/.config" --set-str INITRAMFS_SOURCE ""
   ```

3. Build the kernel, matching symbol table, standalone module, and MQ66B DTB.

   ```bash
   make -C "$k" olddefconfig
   make -C "$k" -j2 vmlinux
   make -C "$k" -j2 drivers/input/touchscreen/himax_hx83112a.ko
   mkdir -p "$PWD/module-build"
   make -C "$k" M="$repo/driver" MO="$PWD/module-build" W=1 modules
   aarch64-linux-gnu-strip --strip-debug "$PWD/module-build/jd9522ts.ko"
   make -C "$k" DTC_FLAGS=-@ qcom/sm6115-mangmi-air-x-mq66b.dtb
   ```

   The module is in `module-build/jd9522ts.ko`. The DTB is in
   `linux-7.3.5/arch/arm64/boot/dts/qcom/`. Toolchains and build settings can
   change the module's digest.

4. Verify the built DTB against the installer's required digest. Copy the
   module and DTB to a private staging directory on your computer. Pin the
   installer copy to the module you built from trusted local source. Leave
   `XXXXXX` as shown for `mktemp` to fill in.

   ```bash
   dtb=sm6115-mangmi-air-x-mq66b.dtb
   dtb_file="$k/arch/arm64/boot/dts/qcom/$dtb"
   printf '%s  %s\n' c7e958c4f6896d879ca7e006fd69289691aac632f8bb731f847b684cbbbbb05d \
     "$dtb_file" | sha256sum -c -
   local_stage=$(mktemp -d "$PWD/jd9522ts-local.XXXXXX")
   cp "$PWD/module-build/jd9522ts.ko" "$dtb_file" "$local_stage/"
   module_hash_line=$(sha256sum < "$local_stage/jd9522ts.ko")
   module_hash=${module_hash_line%% *}
   sed "s/^module_sha=[0-9a-f]*$/module_sha=$module_hash/" \
     "$repo/release/jd9522ts.sh" > "$local_stage/jd9522ts.sh"
   grep -qx "module_sha=$module_hash" "$local_stage/jd9522ts.sh"
   sh -n "$local_stage/jd9522ts.sh"
   package_dir="$local_stage"
   printf 'Local installer and build outputs staged in %s\n' "$package_dir"
   set +e
   ```

   If the DTB digest differs, stop and check your sources, patches, and build
   settings. The staging command changes only the expected module digest
   in your installer copy. Keep the staging directory and use that copy
   to uninstall later.

Continue in the same terminal at [Copy the firmware from Android](#copy-the-firmware-from-android).

For developer tests and distribution image builds, see the
[contributor guide](https://github.com/JerryK13/jd9522ts-linux/blob/main/CONTRIBUTING.md).

## Source and notices

The driver package includes the module's production source and Kbuild, the
device tree binding and patches, and the applicable license texts under
`source/`. In the Git checkout, these files are at the repository root or
in `driver/`, `board/`, and `licenses/`. The driver uses GPL version 2 only.
The binding is dual licensed under GPL version 2 only or BSD-2-Clause.
See `GPL-2.0` and `BSD-2-Clause` in the licenses directory.

The MQ66B DTB is built from the pinned ROCKNIX and Linux sources identified
above. The modified `sm6115-mangmi-air-x-mq66b.dts` and included
`sm6115-mangmi-air-x-base.dtsi` carry the notice Copyright (c) 2025, ROCKNIX.
The included `sm6115.dtsi` carries the notice Copyright (c) 2021, Iskren
Chernev. See `BSD-3-Clause` in the licenses directory
for the terms that apply to these device tree sources.
