package com.rusefi.newparse.parsing;

public class StructField extends PrototypeField {
    public final Struct struct;

    public StructField(Struct struct, String name, boolean noLog) {
        super(name, noLog);

        this.struct = struct;
    }
}
