package com.rusefi.atlas;

import com.rusefi.RusefiTestBase;
import com.rusefi.enums.engine_type_e;
import org.junit.After;
import org.junit.Test;

import static org.junit.Assert.assertTrue;

/**
 * CAN1 and CAN2 bridged on the rig (both terminated on board). A Lua script on the ECU sends frames each way and
 * checks they arrive (can_loop.lua); this test loads it and waits for its verdict.
 */
public class CanLoopTest extends RusefiTestBase {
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

    @After
    public void clearLuaScript() {
        if (ecu != null)
            LuaScriptRun.clear(ecu);
    }
}
