package com.rusefi.ui.knock;

import com.rusefi.core.FileUtil;

import java.nio.ByteBuffer;

/**
 * One spectrum of the knock sensor signal, as sent by the ECU: see KnockSpectrumPacket in knock_spectrum.h
 */
public class KnockSpectrum {
    private static final int HEADER_SIZE = 24;

    /**
     * KnockSpectrum::FftSize in knock_spectrum.h
     */
    public static final int FFT_SIZE = 1024;

    public final float binWidthHz;
    /**
     * Center frequency of the filter that knock detection uses
     */
    public final float filterHz;
    public final int rpm;
    public final int sampleCount;
    /**
     * Zero based
     */
    public final int cylinder;
    public final int channel;
    public final boolean isKnock;
    /**
     * How long the ECU took to calculate this spectrum
     */
    public final long computeTimeUs;
    /**
     * Sample rate measured from how long the ADC took, to check the one that binWidthHz comes from
     */
    public final float measuredSampleRateHz;
    private final byte[] bins;

    /**
     * @param packet response from the ECU, starting with the response code
     */
    public KnockSpectrum(byte[] packet) {
        int size = packet.length - 1;
        if (size < HEADER_SIZE)
            throw new IllegalArgumentException("Knock spectrum too short: " + size);

        ByteBuffer buffer = FileUtil.littleEndianWrap(packet, 1, size);
        binWidthHz = buffer.getFloat();
        filterHz = buffer.getFloat();
        rpm = buffer.getShort() & 0xffff;
        sampleCount = buffer.getShort() & 0xffff;
        cylinder = buffer.get() & 0xff;
        channel = buffer.get() & 0xff;
        isKnock = buffer.get() != 0;
        int binCount = buffer.get() & 0xff;
        computeTimeUs = buffer.getInt() & 0xffffffffL;
        measuredSampleRateHz = buffer.getFloat();

        if (size != HEADER_SIZE + binCount)
            throw new IllegalArgumentException("Knock spectrum has " + binCount + " bins but is " + size + " bytes");

        bins = new byte[binCount];
        buffer.get(bins);
    }

    public int getBinCount() {
        return bins.length;
    }

    public double getLevelDb(int bin) {
        return (bins[bin] & 0xff) / 2.0 - 100;
    }

    /**
     * @return mean square voltage in this bin
     */
    public double getPower(int bin) {
        return Math.pow(10, getLevelDb(bin) / 10);
    }

    public double getSampleRate() {
        return binWidthHz * FFT_SIZE;
    }

    /**
     * The bins of a Hann window FFT overlap: the power of a broadband signal is spread over this many times more bins
     * than it would be with perfectly separate bins. More for a short window, as it's padded with zeroes.
     */
    public double getNoiseBandwidthBins() {
        return 1.5 * FFT_SIZE / Math.max(1, Math.min(sampleCount, FFT_SIZE));
    }

    /**
     * @return the bin closest to this frequency, or -1 if it's outside the spectrum
     */
    public int getBinAt(double hz) {
        long bin = Math.round(hz / binWidthHz);
        return bin >= 0 && bin < bins.length ? (int) bin : -1;
    }

    public int getPeakBin() {
        int peak = 0;
        for (int i = 1; i < bins.length; i++) {
            if ((bins[i] & 0xff) > (bins[peak] & 0xff))
                peak = i;
        }
        return peak;
    }
}
