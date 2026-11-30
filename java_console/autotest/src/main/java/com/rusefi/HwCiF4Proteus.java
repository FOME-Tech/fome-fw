package com.rusefi;

import com.rusefi.common.ConfigFieldsTest;
import com.rusefi.common.MiscTest;
import com.rusefi.proteus.ButtonInputTest;
import com.rusefi.proteus.EcuTemperatureTest;
import com.rusefi.proteus.FlexLoopTest;
import com.rusefi.proteus.FrequencyLoopTest;
import com.rusefi.proteus.HardwareTriggerTest;
import com.rusefi.proteus.HighRevTest;
import com.rusefi.proteus.OutputFrequencyTest;
import com.rusefi.proteus.ProteusAnalogTest;
import com.rusefi.proteus.RigPresetTest;

public class HwCiF4Proteus {
    public static void main(String[] args) {
        CmdJUnitRunner.runHardwareTestAndExit(new Class[]{
                MiscTest.class,
                ConfigFieldsTest.class,
                RigPresetTest.class,
                EcuTemperatureTest.class,
                FlexLoopTest.class,
                FrequencyLoopTest.class,
                OutputFrequencyTest.class,
                ButtonInputTest.class,
                HardwareTriggerTest.class,
                HighRevTest.class,
                ProteusAnalogTest.class,
        });
    }
}
