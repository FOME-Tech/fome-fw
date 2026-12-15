package com.rusefi.ui.knock;

import org.junit.Test;

import static org.junit.Assert.*;

public class SpectrogramViewTest {
    private static KnockSpectrum make(boolean isKnock, int bin, int level) {
        int[] bins = new int[128];
        bins[bin] = level;
        return new KnockSpectrum(KnockSpectrumTest.makePacket(0, isKnock, bins));
    }

    @Test
    public void columnsShowTheLoudestOfTheirTime() {
        SpectrogramView view = new SpectrogramView(-60, 0);
        int ms = SpectrogramView.COLUMN_MS;

        // Three in the oldest column, nothing in the next, one in the latest
        view.add(make(false, 10, 100), 0);
        view.add(make(true, 10, 140), 10);
        view.add(make(false, 20, 120), 20);
        view.add(make(false, 30, 80), 2 * ms + 20);
        view.setNow(2 * ms + 20);

        SpectrogramView.Column[] columns = view.getColumns(4);
        assertNull(columns[0]);

        SpectrogramView.Column oldest = columns[1];
        assertEquals(3, oldest.count);
        assertTrue(oldest.isKnock);
        assertEquals(-30, oldest.getLevelAt(10 * 244.140625), 0);
        assertEquals(-40, oldest.getLevelAt(20 * 244.140625), 0);

        // Nothing arrived, so it repeats the one before, without the knock marker
        SpectrogramView.Column held = columns[2];
        assertTrue(held.isHeld());
        assertFalse(held.isKnock);
        assertEquals(-30, held.getLevelAt(10 * 244.140625), 0);

        SpectrogramView.Column latest = columns[3];
        assertEquals(1, latest.count);
        assertFalse(latest.isKnock);
        assertEquals(-60, latest.getLevelAt(30 * 244.140625), 0);
        assertTrue(Double.isNaN(latest.getLevelAt(40000)));
    }

    @Test
    public void spectraStayInTheirColumn() {
        SpectrogramView view = new SpectrogramView(-60, 0);
        int ms = SpectrogramView.COLUMN_MS;
        view.add(make(false, 10, 100), ms - 10);
        view.add(make(false, 10, 100), ms + 10);
        view.setNow(ms + 10);

        // Either side of a boundary: separate, however close
        SpectrogramView.Column[] columns = view.getColumns(3);
        assertEquals(1, columns[1].count);
        assertEquals(1, columns[2].count);

        // A newer one moves them along together, without regrouping them
        view.add(make(false, 10, 100), 2 * ms + 35);
        view.setNow(2 * ms + 35);
        columns = view.getColumns(3);
        assertEquals(1, columns[0].count);
        assertEquals(1, columns[1].count);
        assertEquals(1, columns[2].count);
    }

    @Test
    public void notShownBeforeItsTime() {
        SpectrogramView view = new SpectrogramView(-60, 0);
        int ms = SpectrogramView.COLUMN_MS;
        view.add(make(false, 10, 100), 10);
        view.add(make(false, 10, 100), ms + 10);
        view.setNow(10);

        SpectrogramView.Column[] columns = view.getColumns(2);
        assertNull(columns[0]);
        assertEquals(1, columns[1].count);
    }

    @Test
    public void longGapsStayEmpty() {
        SpectrogramView view = new SpectrogramView(-60, 0);
        int ms = SpectrogramView.COLUMN_MS;
        int hold = SpectrogramView.HOLD_MS / ms;
        view.add(make(false, 10, 100), 0);
        view.add(make(false, 10, 100), (hold + 2L) * ms);
        view.setNow((hold + 2L) * ms);

        SpectrogramView.Column[] columns = view.getColumns(hold + 3);
        assertFalse(columns[0].isHeld());
        assertTrue(columns[hold].isHeld());
        assertNull(columns[hold + 1]);
        assertFalse(columns[hold + 2].isHeld());
    }

    @Test
    public void lateSpectrumStillShows() {
        SpectrogramView view = new SpectrogramView(-60, 0);
        int ms = SpectrogramView.COLUMN_MS;
        view.add(make(false, 10, 100), 10);
        view.setNow(10 * ms);
        // Worked out, and kept as finished
        assertEquals(1, view.getColumns(11)[0].count);

        view.add(make(false, 10, 140), 20);
        SpectrogramView.Column column = view.getColumns(11)[0];
        assertEquals(2, column.count);
        assertEquals(-30, column.getLevelAt(10 * 244.140625), 0);
    }

    @Test
    public void forgetsOldSpectra() {
        SpectrogramView view = new SpectrogramView(-60, 0);
        view.add(make(false, 10, 100), 0);
        view.add(make(false, 10, 100), 120_000);
        view.setNow(120_000);
        int count = 0;
        for (SpectrogramView.Column column : view.getColumns(100_000 / SpectrogramView.COLUMN_MS * 3)) {
            if (column != null)
                count += column.count;
        }
        assertEquals(1, count);
    }
}
