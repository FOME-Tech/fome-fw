package com.rusefi.newparse.parsing;

public abstract class PrototypeField implements Field {
    public final String name;
    public final boolean noLog;

    protected PrototypeField(String name) {
        this(name, false);
    }

    protected PrototypeField(String name, boolean noLog) {
        this.name = name;
        this.noLog = noLog;
    }
}
