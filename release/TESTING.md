# Test touch on the Mangmi Air X MQ66B

Run the shell commands over root SSH on ROCKNIX. Ensure `evtest`, `timeout`,
and `stdbuf` are on `PATH`. Run the tests in order. If touch fails, the controller
repeatedly resets, or the touchscreen interrupt counters keep rising while
idle, stop and follow the [uninstall](README.md#uninstall) or
[SD card recovery](README.md#recover-with-an-sd-reader) instructions.

## Test 1: Check startup and idle interrupts

1. Reconnect after reboot. Record the nightly, build ID, and kernel version.
   Check the kernel log, module options, and input registration.

   ```sh
   grep -E '^(OS_VERSION|BUILD_ID)=' /etc/os-release
   uname -r
   dmesg | grep -i jd9522ts
   cat /sys/module/jd9522ts/parameters/load_ram \
       /sys/module/jd9522ts/parameters/enable_input
   grep -A5 'Jadard JD9522TS Touchscreen' /proc/bus/input/devices
   ```

   Check that the module and firmware overlays loaded during boot, the log
   shows product ID `0x9525` and `JD9522TS RAM firmware ready`, and both options
   read `Y`. A single `-ENODATA` report immediately after startup is acceptable.
   Note the `event` handler from the touchscreen's `Handlers=` line.
2. Leave the screen untouched while you sample the GPIO69 touchscreen IRQ
   twice, five seconds apart. Confirm that every CPU counter on the matching
   row stays unchanged.

   ```sh
   grep -E '[[:space:]]69[[:space:]]+(Edge|Level)[[:space:]]+spi[0-9]+\.[0-9]+$' /proc/interrupts
   sleep 5
   grep -E '[[:space:]]69[[:space:]]+(Edge|Level)[[:space:]]+spi[0-9]+\.[0-9]+$' /proc/interrupts
   ```

## Test 2: Check five simultaneous contacts and independent releases

1. Set `TOUCH_EVENT` to the touchscreen handler from the startup check.
   Replace `eventN` with that handler. Start a 20-second capture with
   exclusive access to the touchscreen.

   ```sh
   TOUCH_EVENT=eventN
   timeout 20 stdbuf -oL evtest --grab "/dev/input/$TOUCH_EVENT" |
     tee /tmp/jd9522ts-evtest.log
   ```

2. When `evtest` prints `Testing ...`, put five fingers on the screen and
   hold them together for about two seconds. Lift them one at a time, keeping
   the other fingers down until their turn. Wait for the capture to end and
   release its grab.
3. Filter the recorded events by slot and tracking ID.

   ```sh
   grep -E '^Event: .*ABS_MT_(SLOT|TRACKING_ID)' /tmp/jd9522ts-evtest.log
   ```

   Each nonnegative `ABS_MT_TRACKING_ID` starts a contact in the selected slot.
   If the first tracking ID has no preceding `ABS_MT_SLOT` event, use the
   initial `ABS_MT_SLOT` value from the capture header. Confirm that five
   slots are active together, each lifted finger clears its slot with
   tracking ID `-1` while the other contacts stay active, and all slots are
   clear at the end.

## Test 3: Check three suspend and wake cycles

1. Record the cumulative suspend counters and kernel log before the first
   cycle. The two counter lines are `success` and `fail`, in that order.

   ```sh
   cat /sys/power/suspend_stats/success /sys/power/suspend_stats/fail
   dmesg | grep -Ei 'PM: suspend (entry|exit)|jd9522ts'
   ```

2. Briefly press the power button to suspend. After the screen turns off,
   wait 15 seconds, then press the power button again to wake.
3. Tap and drag in the ROCKNIX interface. Confirm that touch responds, then
   repeat the suspend, wake, and touch check twice more.
4. Reconnect over SSH if needed and run the commands from step 1 again.
   Confirm three more successes, no increase in failures, and three new
   `PM: suspend entry (deep)` and `PM: suspend exit` pairs. Check that the
   driver verifies product ID `0x9525` and reports RAM firmware ready on
   each wake. A single `-ENODATA` report immediately after each reload is
   acceptable.
5. After the third wake, repeat the five-second IRQ comparison from
   [the startup check](#test-1-check-startup-and-idle-interrupts). Confirm that the
   GPIO69 counters stay unchanged.

## Test 4: Check touch after a ROCKNIX cold boot

1. Shut down from the ROCKNIX power menu and wait until the handheld is fully off.
2. Leave the SD card in place and use the power button to start ROCKNIX.
3. Tap and drag in the ROCKNIX interface. Touch must respond without manually
   loading the module.

## Test 5: Check touch after booting Android

1. Shut down ROCKNIX and wait until the handheld is fully off.
2. Boot Android.
3. Unlock Android and tap and swipe in its interface. Confirm that taps and
   swipes respond.
