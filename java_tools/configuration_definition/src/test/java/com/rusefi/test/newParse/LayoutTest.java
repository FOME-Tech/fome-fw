package com.rusefi.test.newParse;

import org.junit.Assert;
import org.junit.Test;

import java.io.IOException;

import static com.rusefi.test.newParse.NewParseHelper.parse;
import static com.rusefi.test.newParse.NewParseHelper.parseToC;
import static com.rusefi.test.newParse.NewParseHelper.parseToOutputChannels;
import static com.rusefi.test.newParse.NewParseHelper.parseToTs;
import static org.junit.Assert.assertEquals;

public class LayoutTest {
    @Test
    public void singleField() throws IOException {
        String input = "struct_no_prefix myStruct\n" +
                "int8_t xyz;comment;\"units\", 1, 2, 3, 4, 5\n" +
                "end_struct";

        Assert.assertEquals(
                "pageSize            = 4\n" +
                "page = 1\n" +
                "xyz = scalar, S08, 0, \"units\", 1, 2, 3, 4, 5\n" +
                "; unused 3 bytes at offset 1\n" +
                "; total TS size = 4\n" +
                "[SettingContextHelp]\n" +
                "\txyz = \"comment\"\n", parseToTs(input));

        Assert.assertEquals(
                "xyz = scalar, S08, 0, \"units\", 1, 2\n" +
                        "; total TS size = 4\n"
                , parseToOutputChannels(input));
    }

    @Test
    public void twoFieldsSameSize() throws IOException {
        String input = "struct_no_prefix myStruct\n" +
                "int32_t abc;;\"\", 1, 2, 3, 4, 5\n" +
                "int32_t xyz;;\"\", 6, 7, 8, 9, 10\n" +
                "end_struct";

        Assert.assertEquals(
                "pageSize            = 8\n" +
                        "page = 1\n" +
                        "abc = scalar, S32, 0, \"\", 1, 2, 3, 4, 5\n" +
                        "xyz = scalar, S32, 4, \"\", 6, 7, 8, 9, 10\n" +
                        "; total TS size = 8\n" +
                        "[SettingContextHelp]\n", parseToTs(input));

        Assert.assertEquals(
                "abc = scalar, S32, 0, \"\", 1, 2\n" +
                "xyz = scalar, S32, 4, \"\", 6, 7\n" +
                "; total TS size = 8\n", parseToOutputChannels(input));
    }

    @Test
    public void twoFieldsBigThenSmall() throws IOException {
        String input = "struct_no_prefix myStruct\n" +
                "int32_t abc;;\"\", 1, 2, 3, 4, 5\n" +
                "int8_t xyz;;\"\", 6, 7, 8, 9, 10\n" +
                "end_struct";

        Assert.assertEquals(
                "pageSize            = 8\n" +
                        "page = 1\n" +
                        "abc = scalar, S32, 0, \"\", 1, 2, 3, 4, 5\n" +
                        "xyz = scalar, S08, 4, \"\", 6, 7, 8, 9, 10\n" +
                        "; unused 3 bytes at offset 5\n" +
                        "; total TS size = 8\n" +
                        "[SettingContextHelp]\n", parseToTs(input));

        Assert.assertEquals(
                "abc = scalar, S32, 0, \"\", 1, 2\n" +
                "xyz = scalar, S08, 4, \"\", 6, 7\n" +
                "; total TS size = 8\n", parseToOutputChannels(input));
    }

    @Test
    public void twoFieldsSmallThenBig() throws IOException {
        String input = "struct_no_prefix myStruct\n" +
                "int8_t abc;;\"\", 1, 2, 3, 4, 5\n" +
                "int32_t xyz;;\"\", 6, 7, 8, 9, 10\n" +
                "end_struct";

        Assert.assertEquals(
                "pageSize            = 8\n" +
                        "page = 1\n" +
                        "abc = scalar, S08, 0, \"\", 1, 2, 3, 4, 5\n" +
                        "; unused 3 bytes at offset 1\n" +
                        "xyz = scalar, S32, 4, \"\", 6, 7, 8, 9, 10\n" +
                        "; total TS size = 8\n" +
                        "[SettingContextHelp]\n", parseToTs(input));

        Assert.assertEquals(
                "abc = scalar, S08, 0, \"\", 1, 2\n" +
                "xyz = scalar, S32, 4, \"\", 6, 7\n" +
                "; total TS size = 8\n", parseToOutputChannels(input));
    }

    @Test
    public void threeFieldsSmallInMisalignment() throws IOException {
        String input = "struct_no_prefix myStruct\n" +
                "int16_t abc\n" +
                "int8_t def\n" +
                "int32_t xyz\n" +
                "end_struct";

        Assert.assertEquals(
                "pageSize            = 8\n" +
                        "page = 1\n" +
                        "abc = scalar, S16, 0, \"\", 1, 0, 0, 0, 0\n" +
                        "def = scalar, S08, 2, \"\", 1, 0, 0, 0, 0\n" +
                        "; unused 1 bytes at offset 3\n" +
                        "xyz = scalar, S32, 4, \"\", 1, 0, 0, 0, 0\n" +
                        "; total TS size = 8\n" +
                        "[SettingContextHelp]\n", parseToTs(input));

        Assert.assertEquals(
                "abc = scalar, S16, 0, \"\", 1, 0\n" +
                "def = scalar, S08, 2, \"\", 1, 0\n" +
                "xyz = scalar, S32, 4, \"\", 1, 0\n" +
                "; total TS size = 8\n", parseToOutputChannels(input));
    }

    @Test
    public void twoFieldsArrayThenBig() throws IOException {
        String input = "struct_no_prefix myStruct\n" +
                "int8_t[10] abc;;\"\", 1, 2, 3, 4, 5\n" +
                "int32_t xyz;;\"\", 6, 7, 8, 9, 10\n" +
                "end_struct";

        Assert.assertEquals(
                "pageSize            = 16\n" +
                        "page = 1\n" +
                        "abc = array, S08, 0, [10], \"\", 1, 2, 3, 4, 5\n" +
                        "; unused 2 bytes at offset 10\n" +
                        "xyz = scalar, S32, 12, \"\", 6, 7, 8, 9, 10\n" +
                        "; total TS size = 16\n" +
                        "[SettingContextHelp]\n", parseToTs(input));

        Assert.assertEquals(
                "abc1 = scalar, S08, 0, \"\", 1, 2\n" +
                "abc2 = scalar, S08, 1, \"\", 1, 2\n" +
                "abc3 = scalar, S08, 2, \"\", 1, 2\n" +
                "abc4 = scalar, S08, 3, \"\", 1, 2\n" +
                "abc5 = scalar, S08, 4, \"\", 1, 2\n" +
                "abc6 = scalar, S08, 5, \"\", 1, 2\n" +
                "abc7 = scalar, S08, 6, \"\", 1, 2\n" +
                "abc8 = scalar, S08, 7, \"\", 1, 2\n" +
                "abc9 = scalar, S08, 8, \"\", 1, 2\n" +
                "abc10 = scalar, S08, 9, \"\", 1, 2\n" +
                "xyz = scalar, S32, 12, \"\", 6, 7\n" +
                "; total TS size = 16\n", parseToOutputChannels(input));
    }

    @Test
    public void autotempScalar() throws IOException {
        String input = "struct_no_prefix myStruct\n" +
                "int32_t autotemp fanOnTemperature;my comment;\"deg C\", 1, 0, 0, 150, 0\n" +
                "end_struct";

        Assert.assertEquals(
                "pageSize            = 4\n" +
                        "page = 1\n" +
                        "#if USE_FAHRENHEIT\n" +
                        "fanOnTemperature = scalar, S32, 0, \"F\", 1.8, 17.77777777777778, 32, 302, 0\n" +
                        "#else\n" +
                        "fanOnTemperature = scalar, S32, 0, \"deg C\", 1, 0, 0, 150, 0\n" +
                        "#endif\n" +
                        "; total TS size = 4\n" +
                        "[SettingContextHelp]\n" +
                        "\tfanOnTemperature = \"my comment\"\n", parseToTs(input));
    }

    @Test
    public void autotempArray() throws IOException {
        String input = "struct_no_prefix myStruct\n" +
                "int8_t[4] autotemp cltBins;bins;\"C\", 1, 0, -40, 120, 0\n" +
                "end_struct";

        Assert.assertEquals(
                "pageSize            = 4\n" +
                        "page = 1\n" +
                        "#if USE_FAHRENHEIT\n" +
                        "cltBins = array, S08, 0, [4], \"F\", 1.8, 17.77777777777778, -40, 248, 0\n" +
                        "#else\n" +
                        "cltBins = array, S08, 0, [4], \"C\", 1, 0, -40, 120, 0\n" +
                        "#endif\n" +
                        "; total TS size = 4\n" +
                        "[SettingContextHelp]\n" +
                        "\tcltBins = \"bins\"\n", parseToTs(input));
    }

    @Test
    public void autotempEitherKeywordOrder() throws IOException {
        // autoscale and autotemp may appear in either order
        String scaleFirst = "struct_no_prefix myStruct\n" +
                "int autoscale autotemp t;;\"C\", 0.01, 0, -40, 200, 1\n" +
                "end_struct";
        String tempFirst = "struct_no_prefix myStruct\n" +
                "int autotemp autoscale t;;\"C\", 0.01, 0, -40, 200, 1\n" +
                "end_struct";

        Assert.assertEquals(parseToTs(scaleFirst), parseToTs(tempFirst));
    }

    @Test
    public void noLogDoesNotChangeLayout() throws IOException {
        // nolog only affects the datalogs, and may sit anywhere among the other modifiers
        String plain = "struct_no_prefix myStruct\n" +
                "int16_t autoscale autotemp t;;\"C\", 0.01, 0, -40, 200, 1\n" +
                "int16_t[4] autoscale arr;;\"C\", 0.01, 0, -40, 200, 1\n" +
                "bit b\n" +
                "end_struct";
        String noLog = "struct_no_prefix myStruct\n" +
                "int16_t autoscale nolog autotemp t;;\"C\", 0.01, 0, -40, 200, 1\n" +
                "int16_t[4] nolog autoscale arr;;\"C\", 0.01, 0, -40, 200, 1\n" +
                "bit nolog b\n" +
                "end_struct";

        Assert.assertEquals(parseToTs(plain), parseToTs(noLog));
        Assert.assertEquals(parseToC(plain), parseToC(noLog));
    }

    @Test(expected = IllegalStateException.class)
    public void duplicateModifierRejected() {
        parse("struct_no_prefix myStruct\n" +
                "int16_t nolog nolog t;;\"C\", 1, 0, -40, 200, 1\n" +
                "end_struct");
    }

    @Test
    public void singleFieldMultiDimArray() throws IOException {
        // 10 rows of 5 in C (abc[10][5]). TunerStudio's shape is [columns x rows].
        String ts = parseToTs("struct_no_prefix myStruct\n" +
                "int8_t[10 x 5] abc;;\"\", 1, 2, 3, 4, 5\n" +
                "end_struct");

        Assert.assertEquals(
                "pageSize            = 52\n" +
                        "page = 1\n" +
                        "abc = array, S08, 0, [5x10], \"\", 1, 2, 3, 4, 5\n" +
                        "; unused 2 bytes at offset 50\n" +
                        "; total TS size = 52\n" +
                        "[SettingContextHelp]\n", ts);
    }

    @Test
    public void structs() throws IOException {
        String ts = parseToTs(
                "struct s1\n" +
                        "int32_t abc\n" +
                        "uint8_t def\n" +
                        "end_struct\n" +
                "struct_no_prefix rootStruct\n" +
                        "s1 a\n" +
                        "s1 b\n" +
                "end_struct");

        Assert.assertEquals(
                "pageSize            = 16\n" +
                        "page = 1\n" +
                        "a_abc = scalar, S32, 0, \"\", 1, 0, 0, 0, 0\n" +
                        "a_def = scalar, U08, 4, \"\", 1, 0, 0, 0, 0\n" +
                        "; unused 3 bytes at offset 5\n" +
                        "b_abc = scalar, S32, 8, \"\", 1, 0, 0, 0, 0\n" +
                        "b_def = scalar, U08, 12, \"\", 1, 0, 0, 0, 0\n" +
                        "; unused 3 bytes at offset 13\n" +
                        "; total TS size = 16\n" +
                        "[SettingContextHelp]\n", ts);
    }

    @Test
    public void arrayIterate() throws IOException {
        String input = "struct_no_prefix rootStruct\n" +
                        "int32_t[4 iterate] myArr\n" +
                        "end_struct";

        Assert.assertEquals(
                "pageSize            = 16\n" +
                        "page = 1\n" +
                        "myArr1 = scalar, S32, 0, \"\", 1, 0, 0, 0, 0\n" +
                        "myArr2 = scalar, S32, 4, \"\", 1, 0, 0, 0, 0\n" +
                        "myArr3 = scalar, S32, 8, \"\", 1, 0, 0, 0, 0\n" +
                        "myArr4 = scalar, S32, 12, \"\", 1, 0, 0, 0, 0\n" +
                        "; total TS size = 16\n" +
                        "[SettingContextHelp]\n", parseToTs(input));

        Assert.assertEquals(
                "myArr1 = scalar, S32, 0, \"\", 1, 0\n" +
                "myArr2 = scalar, S32, 4, \"\", 1, 0\n" +
                "myArr3 = scalar, S32, 8, \"\", 1, 0\n" +
                "myArr4 = scalar, S32, 12, \"\", 1, 0\n" +
                "; total TS size = 16\n", parseToOutputChannels(input));
    }

    @Test
    public void arrayZeroLength() throws IOException {
        String ts = parseToTs(
                "struct_no_prefix rootStruct\n" +
                        "int32_t[0] myArr\n" +
                        "end_struct");

        Assert.assertEquals(
                "pageSize            = 0\n" +
                        "page = 1\n" +
                        "; total TS size = 0\n" +
                        "[SettingContextHelp]\n", ts);
    }

    @Test
    public void arrayOfStructsIterate() throws IOException {
        String input =
                "struct s1\n" +
                "uint8_t var1\n" +
                "uint16_t var2\n" +
                "end_struct\n" +
                "struct_no_prefix rootStruct\n" +
                "int spacer\n" +
                "s1 non_arr\n" +
                "s1[4 iterate] arr\n" +
                "end_struct";

        Assert.assertEquals(
                "pageSize            = 24\n" +
                        "page = 1\n" +
                        "spacer = scalar, S32, 0, \"\", 1, 0, 0, 0, 0\n" +
                        "non_arr_var1 = scalar, U08, 4, \"\", 1, 0, 0, 0, 0\n" +
                        "; unused 1 bytes at offset 5\n" +
                        "non_arr_var2 = scalar, U16, 6, \"\", 1, 0, 0, 0, 0\n" +
                        "arr1_var1 = scalar, U08, 8, \"\", 1, 0, 0, 0, 0\n" +
                        "; unused 1 bytes at offset 9\n" +
                        "arr1_var2 = scalar, U16, 10, \"\", 1, 0, 0, 0, 0\n" +
                        "arr2_var1 = scalar, U08, 12, \"\", 1, 0, 0, 0, 0\n" +
                        "; unused 1 bytes at offset 13\n" +
                        "arr2_var2 = scalar, U16, 14, \"\", 1, 0, 0, 0, 0\n" +
                        "arr3_var1 = scalar, U08, 16, \"\", 1, 0, 0, 0, 0\n" +
                        "; unused 1 bytes at offset 17\n" +
                        "arr3_var2 = scalar, U16, 18, \"\", 1, 0, 0, 0, 0\n" +
                        "arr4_var1 = scalar, U08, 20, \"\", 1, 0, 0, 0, 0\n" +
                        "; unused 1 bytes at offset 21\n" +
                        "arr4_var2 = scalar, U16, 22, \"\", 1, 0, 0, 0, 0\n" +
                        "; total TS size = 24\n" +
                        "[SettingContextHelp]\n", parseToTs(input));

        Assert.assertEquals(
                "spacer = scalar, S32, 0, \"\", 1, 0\n" +
                "non_arr_var1 = scalar, U08, 4, \"\", 1, 0\n" +
                "non_arr_var2 = scalar, U16, 6, \"\", 1, 0\n" +
                "arr1_var1 = scalar, U08, 8, \"\", 1, 0\n" +
                "arr1_var2 = scalar, U16, 10, \"\", 1, 0\n" +
                "arr2_var1 = scalar, U08, 12, \"\", 1, 0\n" +
                "arr2_var2 = scalar, U16, 14, \"\", 1, 0\n" +
                "arr3_var1 = scalar, U08, 16, \"\", 1, 0\n" +
                "arr3_var2 = scalar, U16, 18, \"\", 1, 0\n" +
                "arr4_var1 = scalar, U08, 20, \"\", 1, 0\n" +
                "arr4_var2 = scalar, U16, 22, \"\", 1, 0\n" +
                "; total TS size = 24\n",
                    parseToOutputChannels(input));
    }

    @Test
    public void bits() throws IOException {
        String input = "struct_no_prefix myStruct\n" +
                "bit first\n" +
                "bit second\n" +
                "bit withOpt,\"a\",\"b\"\n" +
                "end_struct";

        Assert.assertEquals(
                "pageSize            = 4\n" +
                        "page = 1\n" +
                        "first = bits, U32, 0, [0:0], \"false\", \"true\"\n" +
                        "second = bits, U32, 0, [1:1], \"false\", \"true\"\n" +
                        "withOpt = bits, U32, 0, [2:2], \"b\", \"a\"\n" +
                        "; total TS size = 4\n" +
                        "[SettingContextHelp]\n", parseToTs(input));

        Assert.assertEquals(
                "first = bits, U32, 0, [0:0]\n" +
                        "second = bits, U32, 0, [1:1]\n" +
                        "withOpt = bits, U32, 0, [2:2]\n" +
                        "; total TS size = 4\n"
                , parseToOutputChannels(input));
    }

    @Test
    public void denseEnum() throws IOException {
        String input = "#define my_enum \"one\", \"two\", \"three\"\n" +
                "custom my_e 1 bits, U08, @OFFSET@, [0:1], @@my_enum@@\n" +
                "struct_no_prefix myStruct\n" +
                "my_e myField;\n" +
                "end_struct";

        Assert.assertEquals(
                "#define ENUM_my_e = \"one\", \"two\", \"three\"\n" +
                        "\n" +
                        "pageSize            = 4\n" +
                        "page = 1\n" +
                        "myField = bits, U08, 0, [0:1], $ENUM_my_e\n" +
                        "; unused 3 bytes at offset 1\n" +
                        "; total TS size = 4\n" +
                        "[SettingContextHelp]\n", parseToTs(input));
    }

    @Test
    public void enumNameContainingComma() throws IOException {
        // Plenty of pin names have a comma in them, so the split has to respect quoting
        String input = "#define my_enum \"NONE\",\"INVALID\",\"Digital 3, or maybe 4\"\n" +
                "custom my_e 2 bits, U16, @OFFSET@, [0:7], @@my_enum@@\n" +
                "struct_no_prefix myStruct\n" +
                "my_e myField;\n" +
                "end_struct";

        Assert.assertEquals(
                "#define ENUM_my_e = \"NONE\", \"INVALID\", \"Digital 3, or maybe 4\"\n" +
                        "\n" +
                        "pageSize            = 4\n" +
                        "page = 1\n" +
                        "myField = bits, U16, 0, [0:7], $ENUM_my_e\n" +
                        "; unused 2 bytes at offset 2\n" +
                        "; total TS size = 4\n" +
                        "[SettingContextHelp]\n", parseToTs(input));
    }

    @Test
    public void enumSharedByMultipleFields() throws IOException {
        // The whole point of hoisting enums to a #define: the list is written once no matter how
        // many fields use it.
        String input = "#define my_enum \"one\", \"two\"\n" +
                "custom my_e 1 bits, U08, @OFFSET@, [0:0], @@my_enum@@\n" +
                "custom other_e 1 bits, U08, @OFFSET@, [0:0], \"yes\", \"no\"\n" +
                "struct_no_prefix myStruct\n" +
                "my_e first;\n" +
                "my_e second;\n" +
                "other_e third;\n" +
                "end_struct";

        Assert.assertEquals(
                "#define ENUM_my_e = \"one\", \"two\"\n" +
                        "#define ENUM_other_e = \"yes\", \"no\"\n" +
                        "\n" +
                        "pageSize            = 4\n" +
                        "page = 1\n" +
                        "first = bits, U08, 0, [0:0], $ENUM_my_e\n" +
                        "second = bits, U08, 1, [0:0], $ENUM_my_e\n" +
                        "third = bits, U08, 2, [0:0], $ENUM_other_e\n" +
                        "; unused 1 bytes at offset 3\n" +
                        "; total TS size = 4\n" +
                        "[SettingContextHelp]\n", parseToTs(input));
    }

    @Test
    public void bigOutputChannels() throws IOException {
        String input = 
                "#define GAUGE_NAME_FUEL_WALL_CORRECTION \"wall\"\n" +
                "struct_no_prefix total\n" +
                "float afr_type;PID dTime;\"ms\",      1,      0,       0, 3000,      0\n" +
                "uint8_t afr_typet;@@GAUGE_NAME_FUEL_WALL_CORRECTION@@;\"ms\",      1,      0,       0, 3000,      0\n" +
                "bit isForcedInduction;isForcedInduction\\nDoes the vehicle have a turbo or supercharger?\n" +
                "bit enableFan1WithAc;+Turn on this fan when AC is on.\n" +
                "angle_t m_requested_pump;Computed requested pump \n" +
                "float tCharge;speed density\n" +
                "end_struct\n";

        assertEquals("afr_type = scalar, F32, 0, \"ms\", 1, 0\n" +
                "afr_typet = scalar, U08, 4, \"ms\", 1, 0\n" +
                "isForcedInduction = bits, U32, 8, [0:0]\n" +
                "enableFan1WithAc = bits, U32, 8, [1:1]\n" +
                "m_requested_pump = scalar, F32, 12, \"\", 1, 0\n" +
                "tCharge = scalar, F32, 16, \"\", 1, 0\n" +
                "; total TS size = 20\n", parseToOutputChannels(input));
    }
}
