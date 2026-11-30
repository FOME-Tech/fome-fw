package com.rusefi.proteus;

import com.rusefi.Rig;
import com.rusefi.RusefiTestBase;
import com.rusefi.config.generated.Fields;
import com.rusefi.core.MessagesCentral;
import com.rusefi.enums.engine_type_e;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;

import java.util.HashMap;
import java.util.Map;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotEquals;
import static org.junit.Assert.fail;

/**
 * A button input (ButtonDebounce) follows its pin on a burn, stopped and running (hw_ci_plan.md T19). Loop A's
 * source, Ign 9, is held high and loop B's, Ign 8, low, both by GPPWM in on/off mode, so the A/C switch reads on on
 * Digital 3 and off on Digital 4.
 * <p>
 * The switch state ({@code acButtonState}) is a bit channel, which SensorCentral can't read, so this reads the
 * button itself from the {@code debounce} console text: "physical state" is the level of the pin it reads, "value" its
 * debounced state. The {@code pins} text shows which pins it holds.
 */
public class ButtonInputTest extends RusefiTestBase {
    private static final String BUTTON = "ac_switch";
    private static final int RUNNING_RPM = 1000;
    private static final int TEXT_TIMEOUT_SEC = 10;
    // The debounced state follows the pin on the engine's next switch input update
    private static final int SETTLE_MS = 3000;

    private static final Pattern PHYSICAL = Pattern.compile("physical state (\\d+) value (\\d+)");
    private static final Pattern PIN = Pattern.compile("^pin (.+): (.+)$");

    @Before
    public void setUpLevels() {
        ecu.setEngineType(engine_type_e.HW_CI_RIG);
        ecu.readConfigurationFromEcu();

        ecu.writeConfiguration(image -> {
            FrequencyLoops.writeSources(image, 100);
            // On/off mode: GPPWM 1 at 100 drives loop A high, GPPWM 2 at 0 drives loop B low
            Fields.GPPWM1_PWMFREQUENCY.setValue(image, 0);
            Fields.GPPWM2_PWMFREQUENCY.setValue(image, 0);
            Fields.GPPWM2_DUTYIFERROR.setValue(image, 0);
            Fields.ACSWITCHMODE.setValue(image, Fields.pin_input_mode_e_PI_DEFAULT);
        });
        ecu.burn();
    }

    @After
    public void stopEngineAfter() {
        if (ecu != null)
            ecu.stopEngine();
    }

    @Test
    public void testMovesStopped() {
        moveAround();
    }

    @Test
    public void testMovesRunning() {
        ecu.startEngine(RUNNING_RPM);
        moveAround();
    }

    private void moveAround() {
        for (int i = 0; i < 2; i++) {
            moveTo(Rig.FREQUENCY_A_IN, true, "on Digital 3, pass " + i);
            moveTo(Rig.FREQUENCY_B_IN, false, "moved to Digital 4, pass " + i);
        }
        moveTo(Rig.FREQUENCY_A_IN, true, "back on Digital 3");

        ecu.setField(Fields.ACSWITCH, Rig.NONE);
        ecu.burn();
        assertPhysicalState("unassigned", false);
        Map<String, String> pins = pinOwners();
        assertNotEquals("Digital 3 released once unassigned: " + pins, BUTTON, pins.get(Rig.FREQUENCY_A_IN));
        assertNotEquals("Digital 4 not held once unassigned: " + pins, BUTTON, pins.get(Rig.FREQUENCY_B_IN));
    }

    private void moveTo(String input, boolean expectOn, String what) {
        ecu.setField(Fields.ACSWITCH, input);
        ecu.burn();

        assertButton(what, expectOn);

        String other = input.equals(Rig.FREQUENCY_A_IN) ? Rig.FREQUENCY_B_IN : Rig.FREQUENCY_A_IN;
        Map<String, String> pins = pinOwners();
        assertEquals(what + ": " + input + " held by the button: " + pins, BUTTON, pins.get(input));
        assertNotEquals(what + ": " + other + " released: " + pins, BUTTON, pins.get(other));
    }

    /**
     * Both the pin level the button reads and its debounced state, which follows on the next switch input update
     */
    private void assertButton(String what, boolean expectOn) {
        long deadline = System.currentTimeMillis() + SETTLE_MS;
        int[] state;
        do {
            state = readButton();
            if (state[0] == (expectOn ? 1 : 0) && state[1] == (expectOn ? 1 : 0))
                return;
            sleep(200);
        } while (System.currentTimeMillis() < deadline);
        fail(what + ": expected " + (expectOn ? "on" : "off") + ", got physical state " + state[0] + " value " + state[1]);
    }

    /**
     * Only the pin level: an unassigned button doesn't update its debounced state any more
     */
    private void assertPhysicalState(String what, boolean expectOn) {
        assertEquals(what + ": physical state", expectOn ? 1 : 0, readButton()[0]);
    }

    /**
     * The button's "physical state" and "value" from the {@code debounce} text, which prints each button as its name
     * line followed by its state line
     */
    private int[] readButton() {
        CountDownLatch received = new CountDownLatch(1);
        AtomicReference<int[]> result = new AtomicReference<>();
        boolean[] ours = {false};
        MessagesCentral.MessageListener listener = (clazz, message) -> {
            if (message.startsWith(BUTTON + " timeLast")) {
                ours[0] = true;
                return;
            }
            if (ours[0]) {
                Matcher m = PHYSICAL.matcher(message);
                if (m.find()) {
                    result.set(new int[]{Integer.parseInt(m.group(1)), Integer.parseInt(m.group(2))});
                    received.countDown();
                }
                ours[0] = false;
            }
        };
        MessagesCentral.getInstance().addListener(listener);
        try {
            ecu.sendCommand("debounce");
            if (!received.await(TEXT_TIMEOUT_SEC, TimeUnit.SECONDS))
                throw new AssertionError("No " + BUTTON + " state in the debounce text in " + TEXT_TIMEOUT_SEC + "s");
        } catch (InterruptedException e) {
            throw new IllegalStateException(e);
        } finally {
            MessagesCentral.getInstance().removeListener(listener);
        }
        return result.get();
    }

    /**
     * Pin name -> owner, from the {@code pins} text, which ends with a "Total pins used" line
     */
    private Map<String, String> pinOwners() {
        Map<String, String> owners = new HashMap<>();
        CountDownLatch done = new CountDownLatch(1);
        MessagesCentral.MessageListener listener = (clazz, message) -> {
            Matcher m = PIN.matcher(message);
            if (m.find()) {
                synchronized (owners) {
                    owners.put(m.group(1), m.group(2));
                }
            } else if (message.startsWith("Total pins used")) {
                done.countDown();
            }
        };
        MessagesCentral.getInstance().addListener(listener);
        try {
            ecu.sendCommand("pins");
            if (!done.await(TEXT_TIMEOUT_SEC, TimeUnit.SECONDS))
                throw new AssertionError("No end to the pins text in " + TEXT_TIMEOUT_SEC + "s");
        } catch (InterruptedException e) {
            throw new IllegalStateException(e);
        } finally {
            MessagesCentral.getInstance().removeListener(listener);
        }
        synchronized (owners) {
            return new HashMap<>(owners);
        }
    }

    private static void sleep(int ms) {
        try {
            Thread.sleep(ms);
        } catch (InterruptedException e) {
            throw new IllegalStateException(e);
        }
    }
}
