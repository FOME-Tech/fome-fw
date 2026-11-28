package com.rusefi.atlas;

import com.rusefi.RusefiTestBase;
import com.rusefi.config.generated.Fields;
import com.rusefi.core.MessagesCentral;
import com.rusefi.enums.engine_type_e;
import org.junit.After;
import org.junit.Test;

import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;

import static org.junit.Assert.assertTrue;
import static org.junit.Assert.fail;

/**
 * CAN1 and CAN2 bridged on the rig (both terminated on board). A Lua script on the ECU sends frames each way and
 * checks they arrive (can_loop.lua); this test loads it and waits for its verdict.
 */
public class CanLoopTest extends RusefiTestBase {
    private static final String VERDICT = "LUA: CAN LOOP ";
    private static final long VERDICT_TIMEOUT_SEC = 20;

    @Test
    public void testCanLoop() throws InterruptedException {
        ecu.setEngineType(engine_type_e.HW_CI_RIG);
        ecu.readConfigurationFromEcu();
        writeLuaScript(loadScript());
        ecu.burn();

        CountDownLatch decided = new CountDownLatch(1);
        AtomicReference<String> verdict = new AtomicReference<>();
        List<String> luaMessages = Collections.synchronizedList(new ArrayList<>());
        MessagesCentral.MessageListener listener = (clazz, message) -> {
            if (message.contains("LUA") || message.contains("Lua"))
                luaMessages.add(message);
            int at = message.indexOf(VERDICT);
            if (at >= 0) {
                verdict.compareAndSet(null, message.substring(at + "LUA: ".length()));
                decided.countDown();
            } else if (message.contains("LUA ERROR") || message.contains("LUA error")) {
                // printed once, at load or on the failing call
                verdict.compareAndSet(null, message);
                decided.countDown();
            }
        };
        // A load error is printed once, at boot, and arrives as soon as we reconnect
        MessagesCentral.getInstance().addListener(listener);
        try {
            // CAN and Lua both start at boot
            ecu.reboot();

            if (!decided.await(VERDICT_TIMEOUT_SEC, TimeUnit.SECONDS))
                fail("No verdict from the CAN loop script in " + VERDICT_TIMEOUT_SEC + "s. Lua said: " + luaMessages);
        } finally {
            MessagesCentral.getInstance().removeListener(listener);
        }

        System.out.println(verdict.get());
        assertTrue(verdict.get(), verdict.get().startsWith("CAN LOOP PASS"));
    }

    /**
     * Lua isn't restarted by a burn, so stop the script explicitly or it keeps transmitting into later tests
     */
    @After
    public void clearLuaScript() {
        if (ecu == null)
            return;
        writeLuaScript("");
        ecu.burn();
        ecu.sendCommand("luareset");
    }

    private void writeLuaScript(String script) {
        byte[] bytes = script.getBytes(StandardCharsets.US_ASCII);
        if (bytes.length >= Fields.LUA_SCRIPT_SIZE)
            throw new IllegalArgumentException("Lua script too long: " + bytes.length);
        byte[] padded = new byte[Fields.LUA_SCRIPT_SIZE];
        System.arraycopy(bytes, 0, padded, 0, bytes.length);
        ecu.writeConfiguration(image -> {
            ByteBuffer buffer = image.getByteBuffer(Fields.LUASCRIPT.getOffset(), Fields.LUA_SCRIPT_SIZE);
            buffer.put(padded);
        });
    }

    private static String loadScript() {
        try (InputStream in = CanLoopTest.class.getResourceAsStream("can_loop.lua")) {
            if (in == null)
                throw new IllegalStateException("can_loop.lua missing from the jar");
            return new String(in.readAllBytes(), StandardCharsets.US_ASCII);
        } catch (IOException e) {
            throw new IllegalStateException(e);
        }
    }
}
