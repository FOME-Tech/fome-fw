package com.rusefi.ui.knock;

import javax.swing.*;
import java.awt.*;
import java.awt.event.MouseAdapter;
import java.awt.event.MouseEvent;
import java.awt.image.BufferedImage;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * Draws the most recent spectra against time: newest on the right, frequency going up, brighter is louder. Each column
 * covers a fixed time, and shows the loudest of the spectra that arrived in it, so that knock isn't averaged away.
 * <p>
 * Columns are numbered by absolute time (time / COLUMN_MS), so they keep their content as they move. The picture moves
 * a pixel at a time as the time given to setNow() passes, and each finished column is only worked out and colored once.
 */
class SpectrogramView extends JComponent {
    private static final int MAX_AGE_MS = 60_000;
    private static final int MAX_HISTORY = 30_000;
    private static final int COLUMN_WIDTH = 3;
    static final int COLUMN_MS = 50;
    private static final int TIME_LABEL_MS = 2000;
    /**
     * Spectra arriving slower than one a column are drawn until the next arrives, so a steady stream doesn't come out
     * striped. Gaps longer than this are left empty, as nothing was coming in.
     */
    static final int HOLD_MS = 1000;
    private static final int MAX_KHZ = 25;

    private static final Insets MARGIN = new Insets(40, 56, 40, 88);
    private static final int SCALE_WIDTH = 14;

    private static final Color SURFACE = new Color(0x191919);
    private static final Color TEXT = new Color(0xefefef);
    private static final Color TEXT_SECONDARY = new Color(0x9c9c9c);
    private static final Color KNOCK = new Color(0xe76624);

    /**
     * One hue from the background to light, so that quiet recedes
     */
    private static final int[] RAMP = {
            0x191919, 0x14294a, 0x0e3d7e, 0x1757ac, 0x257de0, 0x519ced, 0x84b9f3, 0xb6d5f8, 0xe6f2ff
    };

    private static class Entry {
        final KnockSpectrum spectrum;
        final long timeMs;

        Entry(KnockSpectrum spectrum, long timeMs) {
            this.spectrum = spectrum;
            this.timeMs = timeMs;
        }
    }

    /**
     * The spectra that arrived during one column's time, combined
     */
    static class Column {
        final KnockSpectrum latest;
        final double[] levels;
        boolean isKnock;
        /**
         * Number of spectra that arrived in this column, zero if it repeats an earlier column
         */
        int count;

        /**
         * @param spectrum the latest in the column
         */
        Column(KnockSpectrum spectrum) {
            latest = spectrum;
            levels = new double[spectrum.getBinCount()];
            Arrays.fill(levels, -Double.MAX_VALUE);
        }

        private Column(Column held) {
            latest = held.latest;
            levels = held.levels;
        }

        Column held() {
            return new Column(this);
        }

        boolean isHeld() {
            return count == 0;
        }

        void add(KnockSpectrum spectrum) {
            // Only from the same ECU settings, which is all of them unless it changed in this 50ms
            if (spectrum.binWidthHz != latest.binWidthHz || spectrum.getBinCount() != levels.length)
                return;
            for (int bin = 0; bin < levels.length; bin++)
                levels[bin] = Math.max(levels[bin], spectrum.getLevelDb(bin));
            isKnock |= spectrum.isKnock;
            count++;
        }

        /**
         * @return level of the bin closest to this frequency, or NaN if it's outside the spectrum
         */
        double getLevelAt(double hz) {
            int bin = latest.getBinAt(hz);
            return bin < 0 ? Double.NaN : levels[bin];
        }
    }

    private final List<Entry> history = new ArrayList<>();
    /**
     * Combined spectra of finished columns by absolute index, null where nothing arrived
     */
    private final Map<Long, Column> dataColumns = new HashMap<>();
    /**
     * Color of each pixel of finished columns by absolute index, null where there's nothing to draw
     */
    private final Map<Long, int[]> pixels = new HashMap<>();
    private int pixelsHeight;
    private BufferedImage image;

    private int minDb;
    private int maxDb;
    private Point mouse;
    /**
     * Time at the right hand edge
     */
    private long nowMs;
    private boolean isChanged;

    SpectrogramView(int minDb, int maxDb) {
        setRange(minDb, maxDb);
        setPreferredSize(new Dimension(800, 450));

        MouseAdapter listener = new MouseAdapter() {
            @Override
            public void mouseMoved(MouseEvent e) {
                mouse = e.getPoint();
                repaint();
            }

            @Override
            public void mouseExited(MouseEvent e) {
                mouse = null;
                repaint();
            }
        };
        addMouseListener(listener);
        addMouseMotionListener(listener);
    }

    void setRange(int minDb, int maxDb) {
        this.minDb = minDb;
        this.maxDb = maxDb;
        pixels.clear();
        repaint();
    }

    /**
     * Doesn't draw it: that happens on the next setNow(), so drawing keeps a steady pace however the spectra arrive
     */
    void add(KnockSpectrum spectrum, long timeMs) {
        history.add(new Entry(spectrum, timeMs));

        int old = 0;
        while (old < history.size() && (history.size() - old > MAX_HISTORY || timeMs - history.get(old).timeMs > MAX_AGE_MS))
            old++;
        if (old > 0)
            history.subList(0, old).clear();

        // In case it's late for a column that was already finished
        long index = Math.floorDiv(timeMs, COLUMN_MS);
        dataColumns.remove(index);
        for (long i = index; i <= index + HOLD_MS / COLUMN_MS; i++)
            pixels.remove(i);

        isChanged = true;
    }

    /**
     * Moves the right hand edge to this time, and draws whatever changed
     */
    void setNow(long nowMs) {
        boolean isMoved = getScrollPixels(nowMs) != getScrollPixels(this.nowMs);
        this.nowMs = nowMs;
        if (isMoved || isChanged) {
            isChanged = false;
            repaint();
        }
    }

    /**
     * @return how far the picture has moved left by this time
     */
    private static long getScrollPixels(long timeMs) {
        return Math.floorDiv(timeMs * COLUMN_WIDTH, COLUMN_MS);
    }

    /**
     * A column whose time is over, with a margin for spectra still on their way, won't change
     */
    private boolean isFinished(long index) {
        return (index + 2) * COLUMN_MS <= nowMs;
    }

    /**
     * @return index in the history of the first spectrum at or after this time
     */
    private int findFirst(long timeMs) {
        int low = 0;
        int high = history.size();
        while (low < high) {
            int middle = (low + high) >>> 1;
            if (history.get(middle).timeMs < timeMs)
                low = middle + 1;
            else
                high = middle;
        }
        return low;
    }

    /**
     * @return the spectra that arrived in this column combined, or null if none did
     */
    private Column getDataColumn(long index) {
        if (dataColumns.containsKey(index))
            return dataColumns.get(index);

        Column column = null;
        int first = findFirst(index * COLUMN_MS);
        // Newest first, so the column describes the latest in it
        for (int i = findFirst((index + 1) * COLUMN_MS) - 1; i >= first; i--) {
            KnockSpectrum spectrum = history.get(i).spectrum;
            if (column == null)
                column = new Column(spectrum);
            column.add(spectrum);
        }

        if (isFinished(index))
            dataColumns.put(index, column);
        return column;
    }

    /**
     * @return what to draw in this column: what arrived in it, or else what arrived shortly before, or null
     */
    Column getColumn(long index) {
        Column column = getDataColumn(index);
        if (column != null)
            return column;

        for (long before = index - 1; before >= index - HOLD_MS / COLUMN_MS; before--) {
            column = getDataColumn(before);
            if (column != null)
                return column.held();
        }
        return null;
    }

    /**
     * @param count how many columns, the one at the right hand edge last
     * @return one per column, null where there's nothing to draw
     */
    Column[] getColumns(int count) {
        long newest = Math.floorDiv(nowMs, COLUMN_MS);
        Column[] columns = new Column[count];
        for (int i = 0; i < count; i++)
            columns[i] = getColumn(newest - (count - 1 - i));
        return columns;
    }

    void clear() {
        history.clear();
        dataColumns.clear();
        pixels.clear();
        repaint();
    }

    private int getColor(double db) {
        double position = (db - minDb) / (maxDb - minDb) * (RAMP.length - 1);
        if (position <= 0)
            return RAMP[0];
        if (position >= RAMP.length - 1)
            return RAMP[RAMP.length - 1];

        int index = (int) position;
        double fraction = position - index;
        int result = 0;
        for (int shift = 0; shift <= 16; shift += 8) {
            int low = (RAMP[index] >> shift) & 0xff;
            int high = (RAMP[index + 1] >> shift) & 0xff;
            result |= (int) Math.round(low + fraction * (high - low)) << shift;
        }
        return result;
    }

    @Override
    protected void paintComponent(Graphics graphics) {
        Graphics2D g = (Graphics2D) graphics.create();
        g.setRenderingHint(RenderingHints.KEY_TEXT_ANTIALIASING, RenderingHints.VALUE_TEXT_ANTIALIAS_ON);
        g.setRenderingHint(RenderingHints.KEY_ANTIALIASING, RenderingHints.VALUE_ANTIALIAS_ON);
        g.setColor(SURFACE);
        g.fillRect(0, 0, getWidth(), getHeight());

        Rectangle plot = new Rectangle(MARGIN.left, MARGIN.top,
                getWidth() - MARGIN.left - MARGIN.right, getHeight() - MARGIN.top - MARGIN.bottom);

        if (plot.width > 0 && plot.height > 0) {
            paintSpectra(g, plot);
            paintFrequencyAxis(g, plot);
            paintTimeAxis(g, plot);
            paintScale(g, plot);
            paintFilter(g, plot);
            paintHover(g, plot);
        }
        g.dispose();
    }

    private static int getY(Rectangle plot, double hz) {
        return (int) Math.round(plot.y + plot.height * (1 - hz / (MAX_KHZ * 1000)));
    }

    private static double getHz(Rectangle plot, int y) {
        return (plot.y + plot.height - y - 0.5) * MAX_KHZ * 1000 / plot.height;
    }

    private static int getColumnCount(Rectangle plot) {
        return plot.width / COLUMN_WIDTH;
    }

    /**
     * @return X of the left edge of the column with this absolute index
     */
    private int getColumnX(Rectangle plot, long index) {
        return (int) (plot.x + plot.width - getScrollPixels(nowMs) + index * COLUMN_WIDTH);
    }

    /**
     * @return absolute index of the column at this X
     */
    private long getColumnIndex(Rectangle plot, int x) {
        return Math.floorDiv(x - plot.x - plot.width + getScrollPixels(nowMs), COLUMN_WIDTH);
    }

    private int[] getPixels(Rectangle plot, long index) {
        if (pixels.containsKey(index))
            return pixels.get(index);

        Column column = getColumn(index);
        int[] result = null;
        if (column != null) {
            result = new int[plot.height];
            for (int y = 0; y < plot.height; y++) {
                double level = column.getLevelAt(getHz(plot, plot.y + y));
                result[y] = Double.isNaN(level) ? RAMP[0] : getColor(level);
            }
        }

        if (isFinished(index))
            pixels.put(index, result);
        return result;
    }

    private void paintSpectra(Graphics2D g, Rectangle plot) {
        g.setColor(KNOCK);
        g.fillPolygon(new int[]{plot.x, plot.x + 8, plot.x + 4}, new int[]{7, 7, 14}, 3);
        g.setColor(TEXT_SECONDARY);
        g.drawString("Knock detected", plot.x + 13, 15);

        if (history.isEmpty())
            return;

        if (pixelsHeight != plot.height) {
            pixels.clear();
            pixelsHeight = plot.height;
        }

        // One more than fits, for the part columns at each end
        int count = getColumnCount(plot) + 2;
        long newest = Math.floorDiv(nowMs, COLUMN_MS);
        long oldest = newest - count + 1;

        // Forget what's gone off the left, but keep what columns held from before still need
        pixels.keySet().removeIf(index -> index < oldest);
        dataColumns.keySet().removeIf(index -> index < oldest - HOLD_MS / COLUMN_MS);

        // One pixel wide per column here, and stretched when drawn
        if (image == null || image.getWidth() != count || image.getHeight() != plot.height)
            image = new BufferedImage(count, plot.height, BufferedImage.TYPE_INT_RGB);
        int[] empty = new int[plot.height];
        Arrays.fill(empty, RAMP[0]);
        for (int i = 0; i < count; i++) {
            int[] colors = getPixels(plot, oldest + i);
            image.getRaster().setDataElements(i, 0, 1, plot.height, colors == null ? empty : colors);
        }

        Shape oldClip = g.getClip();
        g.clipRect(plot.x, 0, plot.width, getHeight());
        g.drawImage(image, getColumnX(plot, oldest), plot.y, count * COLUMN_WIDTH, plot.height, null);

        // Mark the ones that knock detection triggered on, above the plot. Only where they arrived, not where held.
        g.setColor(KNOCK);
        for (long index = oldest; index <= newest; index++) {
            Column column = getDataColumn(index);
            if (column != null && column.isKnock) {
                int x = getColumnX(plot, index) + COLUMN_WIDTH / 2;
                g.fillPolygon(new int[]{x - 4, x + 4, x}, new int[]{plot.y - 9, plot.y - 9, plot.y - 2}, 3);
            }
        }
        g.setClip(oldClip);
    }

    private void paintFrequencyAxis(Graphics2D g, Rectangle plot) {
        FontMetrics metrics = g.getFontMetrics();
        g.setColor(TEXT_SECONDARY);
        for (int khz = 0; khz <= MAX_KHZ; khz += 5) {
            int y = getY(plot, khz * 1000);
            String text = khz == MAX_KHZ ? khz + " kHz" : Integer.toString(khz);
            g.drawLine(plot.x - 4, y, plot.x - 1, y);
            g.drawString(text, plot.x - 8 - metrics.stringWidth(text), y + metrics.getAscent() / 2 - 1);
        }
    }

    private void paintTimeAxis(Graphics2D g, Rectangle plot) {
        FontMetrics metrics = g.getFontMetrics();
        int bottom = plot.y + plot.height;
        g.setColor(TEXT_SECONDARY);

        if (history.isEmpty()) {
            String text = "No data";
            g.drawString(text, plot.x + (plot.width - metrics.stringWidth(text)) / 2, plot.y + plot.height / 2);
            return;
        }

        int columnsPerLabel = TIME_LABEL_MS / COLUMN_MS;
        for (int age = 0; age < getColumnCount(plot); age += columnsPerLabel) {
            int x = plot.x + plot.width - age * COLUMN_WIDTH - COLUMN_WIDTH / 2 - 1;
            String text = age == 0 ? "now" : String.format("-%d s", age * COLUMN_MS / 1000);
            g.drawLine(x, bottom, x, bottom + 3);
            g.drawString(text, x - metrics.stringWidth(text) / 2, bottom + 5 + metrics.getAscent());
        }
    }

    private void paintScale(Graphics2D g, Rectangle plot) {
        FontMetrics metrics = g.getFontMetrics();
        int x = plot.x + plot.width + 24;
        for (int y = 0; y < plot.height; y++) {
            g.setColor(new Color(getColor(maxDb - (double) y * (maxDb - minDb) / plot.height)));
            g.fillRect(x, plot.y + y, SCALE_WIDTH, 1);
        }

        g.setColor(TEXT_SECONDARY);
        int steps = 4;
        for (int i = 0; i <= steps; i++) {
            String text = Long.toString(Math.round(maxDb - (double) i * (maxDb - minDb) / steps));
            g.drawString(text, x + SCALE_WIDTH + 6, plot.y + plot.height * i / steps + metrics.getAscent() / 2 - 1);
        }
        g.drawString("dBv", x, plot.y - 8);
    }

    private void paintFilter(Graphics2D g, Rectangle plot) {
        if (history.isEmpty())
            return;

        double hz = history.get(history.size() - 1).spectrum.filterHz;
        if (hz <= 0 || hz > MAX_KHZ * 1000)
            return;

        int y = getY(plot, hz);
        Stroke oldStroke = g.getStroke();
        g.setColor(TEXT);
        g.setStroke(new BasicStroke(1, BasicStroke.CAP_BUTT, BasicStroke.JOIN_MITER, 10, new float[]{6, 6}, 0));
        g.drawLine(plot.x, y, plot.x + plot.width, y);
        g.setStroke(oldStroke);

        paintLabel(g, String.format("Knock filter %.1f kHz", hz / 1000), plot.x + 6, y - 6);
    }

    private void paintHover(Graphics2D g, Rectangle plot) {
        if (mouse == null || !plot.contains(mouse))
            return;

        long index = getColumnIndex(plot, mouse.x);
        if (index > Math.floorDiv(nowMs, COLUMN_MS))
            return;

        Column column = getColumn(index);
        double hz = getHz(plot, mouse.y);
        double level = column == null ? Double.NaN : column.getLevelAt(hz);
        if (Double.isNaN(level))
            return;
        KnockSpectrum spectrum = column.latest;

        g.setColor(new Color(0x80efefef, true));
        g.drawLine(mouse.x, plot.y, mouse.x, plot.y + plot.height);
        g.drawLine(plot.x, mouse.y, plot.x + plot.width, mouse.y);

        String levelText;
        if (column.isHeld())
            levelText = String.format("%.1f dBv, held from before", level);
        else if (column.count > 1)
            levelText = String.format("%.1f dBv, loudest of %d", level, column.count);
        else
            levelText = String.format("%.1f dBv   cylinder %d", level, spectrum.cylinder + 1);
        String text = String.format("%.1f kHz   %s   %d RPM", hz / 1000, levelText, spectrum.rpm);
        int width = g.getFontMetrics().stringWidth(text);
        int x = Math.min(mouse.x + 12, plot.x + plot.width - width - 6);
        int y = mouse.y - 12 < plot.y + 20 ? mouse.y + 24 : mouse.y - 12;
        paintLabel(g, text, Math.max(x, plot.x + 6), y);
    }

    /**
     * Text with a background, so it can be read on top of the spectra
     */
    private static void paintLabel(Graphics2D g, String text, int x, int y) {
        FontMetrics metrics = g.getFontMetrics();
        g.setColor(new Color(0xd0191919, true));
        g.fillRect(x - 4, y - metrics.getAscent() - 2, metrics.stringWidth(text) + 8, metrics.getHeight() + 4);
        g.setColor(TEXT);
        g.drawString(text, x, y);
    }
}
