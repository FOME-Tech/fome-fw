package com.rusefi.core;

import com.rusefi.config.Field;
import com.rusefi.config.FieldType;
import com.rusefi.config.generated.TriggerState;
import com.rusefi.config.generated.TsOutputs;
import org.jetbrains.annotations.NotNull;

import java.nio.ByteBuffer;
import java.util.Set;
import java.util.TreeSet;

import static com.rusefi.config.generated.Fields.*;

public enum Sensor {
    // RPM, vss
    RPMValue(GAUGE_NAME_RPM, FieldType.UINT16, TsOutputs.RPMVALUE, 1, "RPM"),
    vehicleSpeedKph("Vehicle Speed", FieldType.UINT8, TsOutputs.VEHICLESPEEDKPH, 1, "kph"),
    wheelSpeedLf("Wheel Speed LF", FieldType.UINT16, TsOutputs.WHEELSPEEDLF, 0.01, "kph"),
    wheelSpeedRf("Wheel Speed RF", FieldType.UINT16, TsOutputs.WHEELSPEEDRF, 0.01, "kph"),
    wheelSpeedLr("Wheel Speed LR", FieldType.UINT16, TsOutputs.WHEELSPEEDLR, 0.01, "kph"),
    wheelSpeedRr("Wheel Speed RR", FieldType.UINT16, TsOutputs.WHEELSPEEDRR, 0.01, "kph"),
    // Frequency, Hz
    auxSpeed1("Aux Speed 1", FieldType.UINT16, TsOutputs.AUXSPEED1, 1, "Hz"),
    auxSpeed2("Aux Speed 2", FieldType.UINT16, TsOutputs.AUXSPEED2, 1, "Hz"),

    // Flex fuel sensor
    flexPercent("Flex Ethanol", FieldType.UINT8, TsOutputs.FLEXPERCENT, 0.5, "%"),
    fuelTemp("Fuel Temperature", FieldType.INT16, TsOutputs.FUELTEMP, 1.0 / TsOutputs.PACK_MULT_TEMPERATURE, "C"),

    // Temperatures
    INT_TEMP(GAUGE_NAME_ECU_TEMPERATURE, FieldType.INT8, TsOutputs.INTERNALMCUTEMPERATURE, 1, "C"),
    // throttle, pedal
    TPS(GAUGE_NAME_TPS, FieldType.INT16, TsOutputs.TPSVALUE, 1.0 / PACK_MULT_PERCENT, "%"), // throttle position sensor

    // air flow/mass measurement
    MAF(GAUGE_NAME_MAF, FieldType.UINT16, TsOutputs.MAFMEASURED, 1.0 / PACK_MULT_MASS_FLOW, "Volts"),
    MAP(GAUGE_NAME_MAP, FieldType.UINT16, TsOutputs.MAPVALUE, 1.0 / PACK_MULT_PRESSURE, "kPa"),
    BARO("Baro", FieldType.UINT16, TsOutputs.BAROPRESSURE, 1.0 / PACK_MULT_PRESSURE, "kPa"),

    VBATT(GAUGE_NAME_VBAT, FieldType.UINT16, TsOutputs.VBATT, 1.0 / PACK_MULT_VOLTAGE, "Volts"),
    SENSOR_SUPPLY("Sensor 5V supply", FieldType.UINT16, TsOutputs.SENSORSUPPLYVOLTAGE, 1.0 / PACK_MULT_VOLTAGE, "Volts"),
    VBOOST("Vboost", FieldType.UINT16, TsOutputs.VBOOSTVOLTAGE, 1.0 / PACK_MULT_VOLTAGE, "Volts"),
    // Mode, firmware, protocol, run time
    TIME_SECONDS(GAUGE_NAME_TIME, FieldType.INT, TsOutputs.SECONDS, 1, ""),

    // Errors
    totalTriggerErrorCounter("TriggerErrorCount", FieldType.UINT16, TriggerState.TRIGGERERRORCOUNTER),

    // Raw sensors
    rawClt("raw CLT", FieldType.INT16, TsOutputs.RAWCLT, 1.0 / PACK_MULT_VOLTAGE, "volts"),
    rawIat("raw IAT", FieldType.INT16, TsOutputs.RAWIAT, 1.0 / PACK_MULT_VOLTAGE, "volts"),
    ;

    private final String name;

    @NotNull
    private final FieldType type;
    private final int offset;
    private final double scale;

    static {
        Set<String> NAMES = new TreeSet<>(String.CASE_INSENSITIVE_ORDER);

        for (Sensor s : Sensor.values()) {
            if (!NAMES.add(s.name))
                throw new IllegalArgumentException("Unique name expected " + s.name);
        }
    }

    Sensor(String name, FieldType type, Field field, double scale, String units) {
        this.name = name == null ? name() : name;
        this.type = type;
        this.offset = field.getTotalOffset();
        this.scale = scale;
    }

    Sensor(String name, FieldType type, Field field) {
        this(name, type, field, 1.0, "n/a");
    }

    public double getValueForChannel(ByteBuffer bb) {
        switch (getType()) {
            case FLOAT:
                return bb.getFloat();
            case INT:
                return bb.getInt();
            case UINT16:
                // no cast - we want to discard sign
                return bb.getInt() & 0xFFFF;
            case INT16:
                // cast - we want to retain sign
                return  (short)(bb.getInt() & 0xFFFF);
            case UINT8:
                // no cast - discard sign
                return bb.getInt() & 0xFF;
            case INT8:
                // cast - retain sign
                return (byte)(bb.getInt() & 0xFF);
            default:
                throw new UnsupportedOperationException("type " + getType());
        }
    }

    public int getOffset() {
        return offset;
    }

    public double getScale() {
        return scale;
    }

    public FieldType getType() {
        return type;
    }

    static {
        if (TS_FILE_VERSION_OFFSET != TsOutputs.TSCONFIGVERSION.getOffset())
            throw new IllegalStateException("static assert failed TS_FILE_VERSION_OFFSET");
    }
}
