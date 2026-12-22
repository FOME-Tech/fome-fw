package com.rusefi.newparse.parsing;

public class ScalarField extends PrototypeField {
    public final Type type;
    public final FieldOptions options;
    public final Boolean autoscale;
    public final boolean autotemp;

    public ScalarField(Type type, String name, FieldOptions options, boolean autoscale, boolean autotemp, boolean noLog) {
        super(name, noLog);

        this.type = type;
        this.options = options;
        this.autoscale = autoscale;
        this.autotemp = autotemp;
    }

    @Override
    public String toString() {
        return type.cType + " " + name;
    }
}
