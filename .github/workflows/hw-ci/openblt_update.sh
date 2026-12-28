#!/usr/bin/env bash

# Verify that an OpenBLT firmware update flashes a viable image.
#
# Assumes OpenOCD has just flashed the bootloader+firmware to the target. We
# wait for the firmware to enumerate (matching the chip's USB serial), then
# hand off to HwCiOpenbltUpdate which sends the reboot command, finds the
# bootloader (potentially under a different by-id name with a different -ifNN
# suffix), and pushes deliver/fome_update.srec via XCP.
#
# Usage: openblt_update.sh <serial-substring>

set -euo pipefail

SN=$1

# The ECU's USB device number, which is new every time it enumerates. Empty while it's off the bus
usb_device_number() {
    local port
    port=$(ls /dev/serial/by-id/ 2>/dev/null | grep -F "$SN" | head -n1) || return 0
    cat "/sys/class/tty/$(basename "$(readlink "/dev/serial/by-id/$port")")/device/../devnum" 2>/dev/null || true
}

# Wait for any by-id entry that contains the chip serial — confirms the
# firmware is alive on the bus before we attempt to talk to it.
.github/workflows/hw-ci/resolve_ecu_port.sh "$SN" 30 >/dev/null

SREC=firmware/deliver/fome_update.srec
if [ ! -f "$SREC" ]; then
    echo "ERROR: $SREC not found — did the firmware build run?"
    exit 1
fi

echo "Ports in /dev/serial/by-id matching $SN:"
ls /dev/serial/by-id | grep -F "$SN" || echo "(none)"

BOOTLOADER_DEVICE=$(usb_device_number)

if ! java -cp java_console/autotest/build/libs/autotest-all.jar \
        com.rusefi.HwCiOpenbltUpdate --skip-reboot "$SN" "$SREC"; then
    echo "OpenBLT update failed. Ports in /dev/serial/by-id after failure:"
    ls /dev/serial/by-id || echo "(directory not present)"
    exit 1
fi

# The bootloader's port can stay listed for several seconds after it resets into the firmware (the first boot also
# rewrites the bootloader before starting USB): wait for a new enumeration, or the tests would open the old port
echo "OpenBLT update completed; waiting for the new firmware to enumerate..."
for _ in $(seq 60); do
    device=$(usb_device_number)
    if [ -n "$device" ] && [ "$device" != "$BOOTLOADER_DEVICE" ]; then
        echo "Firmware is up: USB device $BOOTLOADER_DEVICE -> $device"
        sleep 1
        exit 0
    fi
    sleep 0.5
done

echo "ERROR: the ECU didn't enumerate again within 30s of the update. Ports in /dev/serial/by-id:"
ls /dev/serial/by-id || echo "(directory not present)"
exit 1
