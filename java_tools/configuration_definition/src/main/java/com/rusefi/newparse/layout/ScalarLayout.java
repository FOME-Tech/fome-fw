package com.rusefi.newparse.layout;

import com.rusefi.newparse.outputs.ILayoutVisitor;
import com.rusefi.newparse.parsing.FieldOptions;
import com.rusefi.newparse.parsing.ScalarField;
import com.rusefi.newparse.parsing.Type;

import java.io.PrintStream;

public class ScalarLayout extends Layout {
    public final String name;
    public final Type type;
    public final FieldOptions options;
    public final boolean autoscale;
    public final boolean autotemp;
    public final boolean noLog;

    public ScalarLayout(ScalarField field) {
        this.name = field.name;
        this.options = field.options;
        this.type = field.type;
        this.autoscale = field.autoscale;
        this.autotemp = field.autotemp;
        this.noLog = field.noLog;
    }

    @Override
    public int getSize() {
        return this.type.size;
    }

    @Override
    public String toString() {
        return "Scalar " + type.cType + " " + name + " " + super.toString();
    }

    /**
     * @return the C++ type of the member, including the scaled_channel of an autoscale field
     */
    public String makeCTypeName() {
        String cTypeName = type.cType.replaceAll("^int32_t$", "int");

        if (autoscale) {
            cTypeName = "scaled_channel<" + cTypeName + ", " + makeScaleString() + ">";
        }

        return cTypeName;
    }

    public String makeScaleString() {
        long[] mulDiv = getScaleMulDiv();
        return mulDiv[0] + ", " + mulDiv[1];
    }

    /**
     * @return the scaled_channel's multiplier and divider for an autoscale field
     */
    public long[] getScaleMulDiv() {
        double scale = this.options.scale;

        long mul, div;

        if (scale < 1) {
            mul = Math.round(1 / scale);
            div = 1;
        } else {
            mul = 1;
            div = Math.round(scale);
        }

        double actualScale = (double)mul / div;

        if (mul < 1 || div < 1 || (Math.abs(scale - actualScale) < 0.0001)) {
            throw new RuntimeException("assertion failure: scale string generation failure for " + this.name + " mul " + mul + " div " + div + " (unnecessary autoscale?)");
        }

        return new long[]{mul, div};
    }

    @Override
    public void writeCOffsetCheck(PrintStream ps, String parentTypeName) {
        ps.print("static_assert(offsetof(");
        ps.print(parentTypeName);
        ps.print(", ");
        ps.print(this.name);
        ps.print(") == ");
        ps.print(this.offsetWithinStruct);
        ps.println(");");
    }

    @Override
    protected void doVisit(ILayoutVisitor v, PrintStream ps, StructNamePrefixer pfx, int offsetAdd, int[] arrayDims) {
        v.visit(this, ps, pfx, offsetAdd, arrayDims);
    }
}
