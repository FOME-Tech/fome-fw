package com.rusefi.ui.knock;

import org.junit.Test;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

public class KnockSpectrumTest {
    /**
     * Same layout as KnockSpectrumPacket in knock_spectrum.h, after the response code
     */
    static byte[] makePacket(int cylinder, boolean isKnock, int[] bins) {
        return makePacket(cylinder, isKnock, bins, 312);
    }

    static byte[] makePacket(int cylinder, boolean isKnock, int[] bins, int sampleCount) {
        ByteBuffer buffer = ByteBuffer.allocate(1 + 24 + bins.length).order(ByteOrder.LITTLE_ENDIAN);
        buffer.put((byte) 0);
        buffer.putFloat(244.140625f);
        buffer.putFloat(13256);
        buffer.putShort((short) 6000);
        buffer.putShort((short) sampleCount);
        buffer.put((byte) cylinder);
        buffer.put((byte) 1);
        buffer.put((byte) (isKnock ? 1 : 0));
        buffer.put((byte) bins.length);
        buffer.putInt(1234);
        buffer.putFloat(125000);
        for (int bin : bins)
            buffer.put((byte) bin);
        return buffer.array();
    }

    @Test
    public void parse() {
        int[] bins = new int[128];
        bins[27] = 160;
        bins[54] = 148;

        KnockSpectrum spectrum = new KnockSpectrum(makePacket(3, true, bins));

        assertEquals(244.140625f, spectrum.binWidthHz, 0);
        assertEquals(13256, spectrum.filterHz, 0);
        assertEquals(6000, spectrum.rpm);
        assertEquals(312, spectrum.sampleCount);
        assertEquals(3, spectrum.cylinder);
        assertEquals(1, spectrum.channel);
        assertTrue(spectrum.isKnock);
        assertEquals(128, spectrum.getBinCount());
        assertEquals(1234, spectrum.computeTimeUs);
        assertEquals(125000, spectrum.measuredSampleRateHz, 0);

        assertEquals(-100, spectrum.getLevelDb(0), 0);
        assertEquals(-20, spectrum.getLevelDb(27), 0);
        assertEquals(27, spectrum.getPeakBin());

        assertEquals(27, spectrum.getBinAt(6600));
        assertEquals(-1, spectrum.getBinAt(40000));
    }

    @Test(expected = IllegalArgumentException.class)
    public void wrongLength() {
        byte[] packet = makePacket(0, false, new int[128]);
        packet[1 + 15] = 100;
        new KnockSpectrum(packet);
    }
}
