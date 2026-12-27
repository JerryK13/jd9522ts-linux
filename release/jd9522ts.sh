#!/bin/sh

set -eu
export LC_ALL=C
umask 022

flash=/flash
storage=/storage
mountinfo=/proc/self/mountinfo
os_release=/etc/os-release
model=/sys/firmware/devicetree/base/model
sys_block=/sys/block

kernel=7.3.5
vermagic='7.3.5 SMP preempt mod_unload aarch64'
dtb_name=sm6115-mangmi-air-x-mq66b.dtb
module_name=jd9522ts.ko
firmware_name=Jadard_firmware.bin

original_sha=c6d1c9ebac6a3a0bef5e3ba53d86ffe287008918a6405f4b056dfb87fcbaa1ac
patched_sha=c7e958c4f6896d879ca7e006fd69289691aac632f8bb731f847b684cbbbbb05d
module_sha=7025be231f954ee2cb17e7c69e3e88c8d1e2bd7c60cadc16df3baa961b7406fa
firmware_sha=cf59de4eec51a9baab4da6a0db217df16b1419bf659ab8578072e5c6c9228959
options_sha=699f04ad503d3875b1d00b2362bf0ae8bdad79d0332a425f1e9b4728a1e17d36
overlay_sha=e4cea450138cb00fd0b2764ffadc73dd0fbc7f26b43a423969d5de4ca3ada004
options_line='options jd9522ts load_ram=1 enable_input=1'
overlay_line=/storage/.config/jd9522ts

dtb=$flash/dtbs/$dtb_name
overlay=$storage/.config/jd9522ts
backup=$overlay/original.dtb
module=$overlay/lib/modules/$kernel/extra/$module_name
firmware=$overlay/lib/firmware/$firmware_name
options=$storage/.config/modprobe.d/jd9522ts.conf
overlay_conf=$storage/.cache/kernel-overlays/jd9522ts.conf
lock=$storage/.jd9522ts.lock

error() {
    printf 'jd9522ts: %s\n' "$*" >&2
}

fail() {
    error "$@"
    exit 1
}

exists() {
    [ -e "$1" ] || [ -L "$1" ]
}

require_dir() {
    [ ! -L "$1" ] && [ -d "$1" ] || fail "Expected a directory at $1."
}

known_dir() {
    if exists "$1"; then
        require_dir "$1"
    fi
}

file_hash() {
    [ ! -L "$1" ] && [ -f "$1" ] || fail "Expected a regular file at $1."
    hash_line=$(sha256sum < "$1") || fail "Could not read $1."
    printf '%s\n' "${hash_line%% *}"
}

require_hash() {
    actual_hash=$(file_hash "$1") || exit 1
    [ "$actual_hash" = "$2" ] || fail "Unexpected SHA-256 for $1."
}

known_file() {
    if exists "$1"; then
        require_hash "$1" "$2"
    fi
}

# Read the generated metadata as data and require exactly one matching key.
os_field_is() {
    awk -v key="$1" -v expected="$2" '
        index($0, key "=") == 1 {
            count++
            value = substr($0, length(key) + 2)
            if (value == expected || value == "\"" expected "\"") found++
        }
        END { exit !(count == 1 && found == 1) }
    ' "$os_release"
}

# Use the mount namespace of this process. Refuse stacked mounts and subdirectory binds.
mount_source() {
    awk -v path="$1" -v mode="$2" -v fs="${3-}" '
        $5 == path {
            count++
            if ($4 != "/" || index("," $6 ",", "," mode ",") == 0) next
            for (i = 7; i <= NF; i++) {
                if ($i != "-") continue
                if (fs == "" || $(i+1) == fs) source = $(i+2)
                break
            }
        }
        END {
            if (count != 1 || source == "") exit 1
            print source
        }
    ' "$mountinfo"
}

check_target() {
    if ! {
        os_field_is OS_NAME ROCKNIX &&
        os_field_is OS_BUILD nightly && {
            { os_field_is OS_VERSION 20261225 &&
              os_field_is BUILD_ID ee0f2ff591ccae8a89176d1d7c6e1e66e33b9a81; } ||
            { os_field_is OS_VERSION 20261226 &&
              os_field_is BUILD_ID 39580f60ab8815971d4cdc4d7b3c742fa5ab6cf7; } ||
            { os_field_is OS_VERSION 20261227 &&
              os_field_is BUILD_ID 74962532e9c9a92e47e7fa1d27a01b6d2ec5bd3e; } ||
            { os_field_is OS_VERSION 20261230 &&
              os_field_is BUILD_ID 434bb0281d03eecbca42fcb17e7d8da65f0d2fbe; }
        }
    }; then
        fail "This installer requires an exact ROCKNIX nightly build for 20261225, 20261226, 20261227, or 20261230."
    fi
    [ "$(uname -r)" = "$kernel" ] && [ "$(uname -m)" = aarch64 ] ||
        fail "This installer requires the AArch64 ROCKNIX kernel $kernel."
    board=$(tr -d '\000' < "$model") || fail "Could not read the device-tree model."
    [ "$board" = 'MANGMI Air X MQ66B' ] || fail "This installer requires the MANGMI Air X MQ66B."
    ref_vermagic=$(modinfo -F vermagic himax_hx83112a) ||
        fail "Could not read the installed Himax module vermagic."
    [ "$ref_vermagic" = "$vermagic" ] || fail "Unexpected installed Himax module vermagic."

    require_dir "$flash"
    require_dir "$storage"
    flash_dev=$(mount_source "$flash" ro vfat) || fail "Expected one read-only FAT mount at $flash."
    storage_dev=$(mount_source "$storage" rw ext4) || fail "Expected one writable ext4 mount at $storage."
    case "$flash_dev" in
        /dev/mmcblk*p1) sd_disk=${flash_dev%p1} ;;
        *) fail "Expected $flash on the first partition of an SD card." ;;
    esac
    case "${sd_disk#/dev/mmcblk}" in
        ''|*[!0-9]*) fail "Unexpected boot device $flash_dev." ;;
    esac
    [ "$storage_dev" = "${sd_disk}p2" ] || fail "Expected $flash and $storage on the same SD card."
    card_type=$(cat "$sys_block/${sd_disk##*/}/device/type") || fail "Could not read the boot card type."
    [ "$card_type" = SD ] || fail "The boot device must be an SD card."

    awk -v boot="$flash/dtbs" -v config="$storage/.config" -v cache="$storage/.cache" '
        $5 == boot || index($5, boot "/") == 1 ||
        $5 == config || index($5, config "/") == 1 ||
        $5 == cache || $5 == cache "/kernel-overlays" ||
        index($5, cache "/kernel-overlays/") == 1 { bad = 1 }
        END { exit bad }
    ' "$mountinfo" || fail "Unexpected mount under a managed path."
}

check_managed_files() {
    require_dir "${dtb%/*}"
    for dir in "$storage/.config" "$storage/.cache" "$overlay" "$overlay/lib" \
        "$overlay/lib/modules" "$overlay/lib/modules/$kernel" "${module%/*}" \
        "${firmware%/*}" "${options%/*}" "${overlay_conf%/*}"; do
        known_dir "$dir"
    done
    dtb_hash=$(file_hash "$dtb") || exit 1
    case "$dtb_hash" in
        "$original_sha"|"$patched_sha") ;;
        *) fail "Unexpected MQ66B DTB SHA-256 at $dtb." ;;
    esac
    known_file "$module" "$module_sha"
    known_file "$firmware" "$firmware_sha"
    known_file "$options" "$options_sha"
    known_file "$overlay_conf" "$overlay_sha"
    if [ "$dtb_hash" = "$patched_sha" ] ||
        exists "$module" || exists "$firmware" || exists "$options" || exists "$overlay_conf"; then
        require_hash "$backup" "$original_sha"
    else
        known_file "$backup" "$original_sha"
    fi
}

only_entry() {
    for entry in "$1"/* "$1"/.[!.]* "$1"/..?*; do
        if exists "$entry" && [ "${entry##*/}" != "$2" ]; then
            fail "Unexpected overlay entry at $entry."
        fi
    done
}

check_payload() {
    case "$0" in
        /*) script=$0 ;;
        *) script=$PWD/$0 ;;
    esac
    [ ! -L "$script" ] || fail "Run the installer from its actual location."
    source_dir=$(CDPATH='' cd -P "${script%/*}/" && pwd -P) ||
        fail "Could not locate the installer payload."
    require_hash "$source_dir/$module_name" "$module_sha"
    require_hash "$source_dir/$dtb_name" "$patched_sha"
    require_hash "$source_dir/$firmware_name" "$firmware_sha"
    candidate_vermagic=$(modinfo -F vermagic "$source_dir/$module_name") ||
        fail "Could not read the candidate module vermagic."
    [ "$candidate_vermagic" = "$vermagic" ] || fail "Unexpected candidate module vermagic."

    only_entry "$overlay/lib/modules/$kernel" extra
    only_entry "${module%/*}" "$module_name"
    only_entry "${firmware%/*}" "$firmware_name"
    user_firmware=$storage/.config/firmware
    known_dir "$user_firmware"
    if exists "$user_firmware/$firmware_name"; then
        fail "Remove the competing firmware from $user_firmware before installing."
    fi
}

staged=
locked=no
flash_remount=no
result=

flash_is() {
    [ "$(mount_source "$flash" "$1" vfat)" = "$flash_dev" ]
}

cleanup() {
    status=$?
    trap - 0
    trap '' HUP INT TERM
    if [ -n "$staged" ] && ! rm -f -- "$staged"; then
        error "Could not remove the staging file $staged."
        status=1
    fi
    if [ "$flash_remount" = yes ] && ! flash_is ro; then
        if ! flash_is rw || ! mount -o remount,ro "$flash" || ! flash_is ro; then
            error "Could not restore $flash to read-only. Check its mount state before rebooting."
            status=1
        fi
    fi
    if [ "$locked" = yes ] && ! rmdir -- "$lock"; then
        error "Could not remove $lock."
        status=1
    fi
    if [ "$status" -eq 0 ]; then
        printf '%s\n' "$result"
    fi
    exit "$status"
}

begin_mutation() {
    [ "$(id -u)" = 0 ] || fail "Run this command as root on the test SD card."
    trap cleanup 0
    trap 'exit 1' HUP INT TERM
    mkdir -- "$lock" || fail "Could not acquire the installer lock at $lock."
    locked=yes
    check_managed_files
}

add_file() {
    if exists "$1"; then
        require_hash "$1" "$2"
        return
    fi
    staged=$(mktemp "${1%/*}/.jd9522ts.XXXXXX") || fail "Could not stage $1."
    if [ "$3" = text ]; then
        printf '%s\n' "$4" > "$staged" || fail "Could not stage $1."
    else
        cat "$4" > "$staged" || fail "Could not stage $1."
    fi
    chmod 0644 "$staged" || fail "Could not set permissions on $staged."
    require_hash "$staged" "$2"
    mv -nT -- "$staged" "$1" || fail "Could not place $1."
    if exists "$staged"; then
        fail "The destination appeared while staging $1."
    fi
    staged=
    require_hash "$1" "$2"
}

replace_dtb() {
    require_hash "$backup" "$original_sha"
    require_hash "$dtb" "$1"
    flash_is ro || fail "Expected $flash to still be read-only."
    flash_remount=yes
    if ! mount -o remount,rw "$flash" || ! flash_is rw; then
        fail "Could not make $flash writable."
    fi
    staged=$(mktemp "${dtb%/*}/.jd9522ts.XXXXXX") || fail "Could not stage the replacement DTB."
    cat "$2" > "$staged" || fail "Could not copy the replacement DTB."
    require_hash "$staged" "$3"
    sync || fail "Could not sync the staged DTB."
    require_hash "$dtb" "$1"
    mv -fT -- "$staged" "$dtb" || fail "Could not replace the MQ66B DTB."
    staged=
    sync || fail "Could not sync the replacement DTB."
    require_hash "$dtb" "$3"
    if ! mount -o remount,ro "$flash" || ! flash_is ro; then
        fail "Could not make $flash read-only."
    fi
    flash_remount=no
}

remove_file() {
    if exists "$1"; then
        require_hash "$1" "$2"
        rm -- "$1" || fail "Could not remove $1."
    fi
}

install() {
    begin_mutation
    mkdir -p -- "${module%/*}" "${firmware%/*}" "${options%/*}" "${overlay_conf%/*}" ||
        fail "Could not create the overlay directories."
    if [ "$dtb_hash" = "$original_sha" ]; then
        add_file "$backup" "$original_sha" file "$dtb"
    fi
    add_file "$module" "$module_sha" file "$source_dir/$module_name"
    add_file "$firmware" "$firmware_sha" file "$source_dir/$firmware_name"
    add_file "$options" "$options_sha" text "$options_line"
    add_file "$overlay_conf" "$overlay_sha" text "$overlay_line"
    sync || fail "Could not sync the storage overlay."
    if [ "$dtb_hash" = "$original_sha" ]; then
        replace_dtb "$original_sha" "$source_dir/$dtb_name" "$patched_sha"
    fi
    result='Installation verified. Reboot the test SD card when ready.'
}

uninstall() {
    begin_mutation
    if [ "$dtb_hash" = "$patched_sha" ]; then
        replace_dtb "$patched_sha" "$backup" "$original_sha"
    fi
    remove_file "$overlay_conf" "$overlay_sha"
    remove_file "$options" "$options_sha"
    remove_file "$firmware" "$firmware_sha"
    remove_file "$module" "$module_sha"
    sync || fail "Could not sync the overlay removal."
    result='Original DTB verified and managed overlay files removed. Reboot the test SD card when ready.'
}

action=${1-check}
if [ "$#" -gt 1 ]; then
    action=
fi
case "$action" in
    check|install|uninstall) ;;
    *) fail "Usage: sh jd9522ts.sh [check|install|uninstall]" ;;
esac
check_target
check_managed_files
if [ "$action" != uninstall ]; then
    check_payload
fi
case "$action" in
    check) printf '%s\n' 'Target, installer payload and on-card file checks passed.' ;;
    install) install ;;
    uninstall) uninstall ;;
esac
