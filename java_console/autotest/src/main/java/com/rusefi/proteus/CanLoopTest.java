package com.rusefi.proteus;

import com.rusefi.RusefiTestBase;
import com.rusefi.config.generated.Fields;
import com.rusefi.enums.engine_type_e;
import com.rusefi.functional_tests.TestHelper;
import org.junit.After;
import org.junit.Test;

import static org.junit.Assert.assertTrue;

/**
 * CAN1 and CAN2 bridged on the rig (both terminated on board). A Lua script on the ECU sends frames each way and
 * checks they arrive (can_loop.lua); this test loads it and waits for its verdict.
 */
public class CanLoopTest extends RusefiTestBase {
    private static final int RUNNING_RPM = 1000;

    @Test
    public void testCanLoop() throws InterruptedException {
        ecu.setEngineType(engine_type_e.HW_CI_RIG);
        ecu.readConfigurationFromEcu();

        try (LuaScriptRun run = LuaScriptRun.start(ecu, "can_loop.lua")) {
            String verdict = run.awaitVerdict("CAN LOOP", 20);
            System.out.println(verdict);
            assertTrue(verdict, verdict.startsWith("CAN LOOP PASS"));
        }
    }

    /**
     * A burned bitrate applies without a reboot, engine stopped or running. With only one bus changed nothing gets
     * through, which shows that the bitrate really changed, and leaves both buses full of errors and unsent frames: the
     * next burn has to recover from that.
     */
    @Test
    public void testBitrateFollowsBurn() throws InterruptedException {
        ecu.setEngineType(engine_type_e.HW_CI_RIG);
        ecu.readConfigurationFromEcu();

        assertLoop("500kbps", "500kbps", true);
        assertLoop("250kbps", "250kbps", true);
        assertLoop("250kbps", "500kbps", false);
        assertLoop("500kbps", "500kbps", true);

        ecu.startEngine(RUNNING_RPM);
        assertLoop("500kbps", "250kbps", false);
        assertLoop("250kbps", "250kbps", true);
        assertLoop("500kbps", "500kbps", true);
    }

    /**
     * Burn these bitrates, then run the loop script from the start
     */
    private void assertLoop(String can1Bitrate, String can2Bitrate, boolean expectFrames) throws InterruptedException {
        String what = "CAN1 " + can1Bitrate + ", CAN2 " + can2Bitrate + ": ";

        // Stop the previous run first: it repeats its verdict every second, and the burn gives it time to go quiet
        LuaScriptRun.clear(ecu);
        ecu.setField(Fields.CANBAUDRATE, can1Bitrate);
        ecu.setField(Fields.CAN2BAUDRATE, can2Bitrate);
        ecu.burn();
        TestHelper.INSTANCE.assertNotFatal();

        try (LuaScriptRun run = LuaScriptRun.start(ecu, "can_loop.lua")) {
            String verdict = what + run.awaitVerdict("CAN LOOP", 20);
            System.out.println(verdict);
            String expected = expectFrames
                    ? "CAN LOOP PASS"
                    : "CAN LOOP FAIL timed out: CAN1->CAN2 0/50 CAN2->CAN1 0/50";
            assertTrue(verdict, verdict.startsWith(what + expected));
        }
        TestHelper.INSTANCE.assertNotFatal();
    }

    @After
    public void stopEngineAndClearLuaScript() {
        if (ecu == null)
            return;
        ecu.stopEngine();
        LuaScriptRun.clear(ecu);
    }
}
