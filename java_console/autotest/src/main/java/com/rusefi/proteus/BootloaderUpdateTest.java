package com.rusefi.proteus;

import com.rusefi.RusefiTestBase;
import com.rusefi.core.MessagesCentral;
import com.rusefi.functional_tests.EcuTestHelper;
import org.junit.Test;

import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

/**
 * The firmware rewriting its own bootloader (F7 and H7, bootloader_updater.cpp).
 * <p>
 * CI flashes the raw bootloader over SWD, which has no checksum, so the first firmware boot after the OpenBLT update
 * has to find it corrupt and replace it with the checksummed copy it carries. The result only lasts until the next
 * reboot, so this has to run before any other test reboots the ECU: keep it first in the suite.
 * <p>
 * The first boot may also report "up to date" (an SWD flash of the full image, or no flash at all, as local runs can
 * do). That can't happen after the raw bootloader, whose word at the CRC offset is a vector table entry. A failed
 * update leaves the old bootloader or the boot address on the firmware, which the state checks catch.
 */
public class BootloaderUpdateTest extends RusefiTestBase {
    private static final int FLASH_BASE = 0x08000000;
    private static final int TEXT_TIMEOUT_SEC = 10;
    private static final Pattern INFO = Pattern.compile(
            "Bootloader info: update (.+), intact (\\d), CRC 0x([0-9a-f]+), embedded CRC 0x([0-9a-f]+), boot address 0x([0-9a-f]+)");

    @Test
    public void testFirmwareRewritesBootloader() {
        BootloaderInfo first = BootloaderInfo.query(ecu);
        assertTrue("first boot: " + first, first.update.equals("updated") || first.update.equals("up to date"));
        first.assertCurrent("after the first boot");

        // The rewritten bootloader is what starts the firmware now
        ecu.reboot();
        BootloaderInfo second = BootloaderInfo.query(ecu);
        assertEquals("after a reboot: " + second, "up to date", second.update);
        second.assertCurrent("after a reboot");
    }

    private static class BootloaderInfo {
        final String line;
        final String update;
        final boolean intact;
        final long crc;
        final long embeddedCrc;
        final long bootAddress;

        BootloaderInfo(String line, Matcher m) {
            this.line = line;
            update = m.group(1);
            intact = "1".equals(m.group(2));
            crc = Long.parseLong(m.group(3), 16);
            embeddedCrc = Long.parseLong(m.group(4), 16);
            bootAddress = Long.parseLong(m.group(5), 16);
        }

        /**
         * The state a successful update (or none needed) leaves: the embedded bootloader, booting first
         */
        void assertCurrent(String when) {
            assertTrue("bootloader intact " + when + ": " + line, intact);
            assertEquals("bootloader CRC matches the embedded one " + when + ": " + line, embeddedCrc, crc);
            assertEquals("boot address " + when + ": " + line, FLASH_BASE, bootAddress);
        }

        static BootloaderInfo query(EcuTestHelper ecu) {
            CountDownLatch received = new CountDownLatch(1);
            AtomicReference<BootloaderInfo> info = new AtomicReference<>();
            MessagesCentral.MessageListener listener = (clazz, message) -> {
                Matcher m = INFO.matcher(message);
                if (m.find()) {
                    info.set(new BootloaderInfo(message, m));
                    received.countDown();
                }
            };
            MessagesCentral.getInstance().addListener(listener);
            try {
                ecu.sendCommand("bootloaderinfo");
                if (!received.await(TEXT_TIMEOUT_SEC, TimeUnit.SECONDS))
                    throw new AssertionError("No reply to bootloaderinfo in " + TEXT_TIMEOUT_SEC + "s");
            } catch (InterruptedException e) {
                throw new IllegalStateException(e);
            } finally {
                MessagesCentral.getInstance().removeListener(listener);
            }
            return info.get();
        }

        @Override
        public String toString() {
            return line;
        }
    }
}
