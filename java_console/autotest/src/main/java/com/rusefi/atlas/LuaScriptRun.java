package com.rusefi.atlas;

import com.rusefi.config.generated.Fields;
import com.rusefi.core.MessagesCentral;
import com.rusefi.functional_tests.EcuTestHelper;

import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/**
 * Runs a Lua script from this package's resources on the ECU, and collects what it prints.
 * <p>
 * FOME's Lua has no base library (no pairs/ipairs/tostring), and a script that fails to load says so once, as it loads.
 * A script that tests something itself prints "NAME PASS ..." or "NAME FAIL ..." for {@link #awaitVerdict}.
 */
public class LuaScriptRun implements AutoCloseable {
    private static final String LUA_PRINT = "LUA: ";

    private final EcuTestHelper ecu;
    private final List<String> luaMessages = new ArrayList<>();
    private final MessagesCentral.MessageListener listener = (clazz, message) -> {
        if (message.contains("LUA") || message.contains("Lua")) {
            synchronized (luaMessages) {
                luaMessages.add(message);
                luaMessages.notifyAll();
            }
        }
    };

    /**
     * Write the script, burn, and restart Lua to load it: a burn alone doesn't restart it. Listens from before the
     * restart, so a load error, printed once as the script loads, isn't missed.
     */
    public static LuaScriptRun start(EcuTestHelper ecu, String resource) {
        LuaScriptRun run = new LuaScriptRun(ecu);
        writeScript(ecu, load(resource));
        ecu.burn();
        MessagesCentral.getInstance().addListener(run.listener);
        ecu.sendCommand("luareset");
        return run;
    }

    private LuaScriptRun(EcuTestHelper ecu) {
        this.ecu = ecu;
    }

    /**
     * Wait for the script's first "NAME PASS/FAIL ..." line or a Lua error, and return it without the "LUA: " prefix
     */
    public String awaitVerdict(String name, long timeoutSec) throws InterruptedException {
        String prefix = LUA_PRINT + name + " ";
        long deadline = System.currentTimeMillis() + timeoutSec * 1000;
        synchronized (luaMessages) {
            while (true) {
                for (String message : luaMessages) {
                    int at = message.indexOf(prefix);
                    if (at >= 0)
                        return message.substring(at + LUA_PRINT.length());
                    if (isError(message))
                        return message;
                }
                long left = deadline - System.currentTimeMillis();
                if (left <= 0)
                    throw new AssertionError("No verdict from the " + name + " script in " + timeoutSec + "s. Lua said: "
                            + luaMessages);
                luaMessages.wait(left);
            }
        }
    }

    /**
     * For a script that only drives the bus: fail on anything it reported as an error so far
     */
    public void assertNoErrors() {
        synchronized (luaMessages) {
            for (String message : luaMessages) {
                if (isError(message))
                    throw new AssertionError("Lua: " + message);
            }
        }
    }

    /**
     * Empty the script and restart Lua, which runs the script in RAM: no burn needed. The next test's engine type reset
     * rewrites the tune anyway.
     */
    public static void clear(EcuTestHelper ecu) {
        writeScript(ecu, "");
        ecu.sendCommand("luareset");
    }

    @Override
    public void close() {
        MessagesCentral.getInstance().removeListener(listener);
    }

    private static boolean isError(String message) {
        return message.contains("LUA ERROR") || message.contains("LUA error");
    }

    private static void writeScript(EcuTestHelper ecu, String script) {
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

    private static String load(String resource) {
        try (InputStream in = LuaScriptRun.class.getResourceAsStream(resource)) {
            if (in == null)
                throw new IllegalStateException(resource + " missing from the jar");
            return new String(in.readAllBytes(), StandardCharsets.US_ASCII);
        } catch (IOException e) {
            throw new IllegalStateException(e);
        }
    }
}
