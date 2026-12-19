package com.rusefi.ui.knock;

import javax.swing.*;
import java.awt.*;
import java.awt.event.MouseAdapter;
import java.awt.event.MouseEvent;
import java.awt.geom.Path2D;

/**
 * Two plots against the knock filter's center frequency: above, the level knock detection would see with and without
 * knock, and below, the difference between them.
 */
class BandFinderView extends JComponent {
    private static final Insets MARGIN = new Insets(34, 56, 40, 96);
    private static final int GAP = 44;
    private static final double TOP_SHARE = 0.55;

    private static final Color SURFACE = new Color(0x191919);
    private static final Color GRID = new Color(0x2e2e2e);
    private static final Color TEXT = new Color(0xefefef);
    private static final Color TEXT_SECONDARY = new Color(0x9c9c9c);
    private static final Color CLEAN = new Color(0x338ced);
    private static final Color KNOCK = new Color(0xe76624);

    private double[] clean;
    private double[] knock;
    private double filterHz;
    private Point mouse;

    BandFinderView() {
        setPreferredSize(new Dimension(800, 380));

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

    /**
     * @param clean    level at each of BandFinder's center frequencies without knock, or null
     * @param knock    the same with knock, or null
     * @param filterHz knock filter in use, or 0 if unknown
     */
    void setData(double[] clean, double[] knock, double filterHz) {
        this.clean = clean;
        this.knock = knock;
        this.filterHz = filterHz;
        repaint();
    }

    private double[] getDifference() {
        if (clean == null || knock == null)
            return null;
        double[] result = new double[clean.length];
        for (int i = 0; i < result.length; i++)
            result[i] = knock[i] - clean[i];
        return result;
    }

    @Override
    protected void paintComponent(Graphics graphics) {
        Graphics2D g = (Graphics2D) graphics.create();
        g.setRenderingHint(RenderingHints.KEY_TEXT_ANTIALIASING, RenderingHints.VALUE_TEXT_ANTIALIAS_ON);
        g.setRenderingHint(RenderingHints.KEY_ANTIALIASING, RenderingHints.VALUE_ANTIALIAS_ON);
        g.setColor(SURFACE);
        g.fillRect(0, 0, getWidth(), getHeight());

        int width = getWidth() - MARGIN.left - MARGIN.right;
        int height = getHeight() - MARGIN.top - MARGIN.bottom - GAP;
        if (width <= 0 || height <= 0) {
            g.dispose();
            return;
        }
        int topHeight = (int) (height * TOP_SHARE);
        Rectangle top = new Rectangle(MARGIN.left, MARGIN.top, width, topHeight);
        Rectangle bottom = new Rectangle(MARGIN.left, MARGIN.top + topHeight + GAP, width, height - topHeight);

        paintTitle(g, top, "Level knock detection would see (90th percentile), dBv");
        paintLegend(g, top);
        paintTitle(g, bottom, "Knocking minus clean, dB: pick the highest");

        if (clean == null && knock == null) {
            String text = "Capture a run without knock and one with knock";
            FontMetrics metrics = g.getFontMetrics();
            g.setColor(TEXT_SECONDARY);
            g.drawString(text, top.x + (top.width - metrics.stringWidth(text)) / 2, top.y + top.height / 2);
        } else {
            paintLevels(g, top);
        }

        double[] difference = getDifference();
        if (difference != null) {
            paintDifference(g, bottom, difference);
        } else if (clean != null || knock != null) {
            String text = clean == null ? "Needs a capture without knock too" : "Needs a capture with knock too";
            FontMetrics metrics = g.getFontMetrics();
            g.setColor(TEXT_SECONDARY);
            g.drawString(text, bottom.x + (bottom.width - metrics.stringWidth(text)) / 2, bottom.y + bottom.height / 2);
        }

        paintFrequencyAxis(g, bottom);
        paintFilter(g, top, bottom);
        paintHover(g, top, bottom, difference);
        g.dispose();
    }

    private static int getX(Rectangle plot, double hz) {
        return (int) Math.round(plot.x + (hz - BandFinder.MIN_HZ) / (BandFinder.MAX_HZ - BandFinder.MIN_HZ) * plot.width);
    }

    private static int getY(Rectangle plot, double value, double min, double max) {
        return (int) Math.round(plot.y + plot.height * (max - value) / (max - min));
    }

    private static void paintTitle(Graphics2D g, Rectangle plot, String text) {
        g.setColor(TEXT_SECONDARY);
        g.drawString(text, plot.x, plot.y - 10);
    }

    private static void paintLegend(Graphics2D g, Rectangle plot) {
        FontMetrics metrics = g.getFontMetrics();
        int x = plot.x + plot.width;
        String[] names = {"Knocking", "Clean"};
        Color[] colors = {KNOCK, CLEAN};
        for (int i = 0; i < names.length; i++) {
            x -= metrics.stringWidth(names[i]);
            g.setColor(TEXT_SECONDARY);
            g.drawString(names[i], x, plot.y - 10);
            x -= 20;
            g.setColor(colors[i]);
            g.fillRect(x, plot.y - 10 - metrics.getAscent() / 2 - 1, 14, 2);
            x -= 16;
        }
    }

    /**
     * @return min and max of the scale: a multiple of step either side of the data, with zero included if wanted
     */
    private static double[] getRange(double step, boolean withZero, double[]... series) {
        double min = Double.MAX_VALUE;
        double max = -Double.MAX_VALUE;
        for (double[] values : series) {
            if (values == null)
                continue;
            for (double value : values) {
                min = Math.min(min, value);
                max = Math.max(max, value);
            }
        }
        if (withZero) {
            min = Math.min(min, 0);
            max = Math.max(max, 0);
        }
        min = Math.floor(min / step) * step;
        max = Math.ceil(max / step) * step;
        if (max - min < 2 * step)
            max = min + 2 * step;
        return new double[]{min, max};
    }

    private static void paintGrid(Graphics2D g, Rectangle plot, double min, double max, double step, boolean signed) {
        FontMetrics metrics = g.getFontMetrics();
        for (double value = min; value <= max + 1e-9; value += step) {
            int y = getY(plot, value, min, max);
            g.setColor(GRID);
            g.drawLine(plot.x, y, plot.x + plot.width, y);
            String text = signed && value > 0 ? "+" + Math.round(value) : Long.toString(Math.round(value));
            g.setColor(TEXT_SECONDARY);
            g.drawString(text, plot.x - 8 - metrics.stringWidth(text), y + metrics.getAscent() / 2 - 1);
        }
    }

    private static double getStep(double span) {
        return span > 40 ? 10 : 5;
    }

    private void paintLevels(Graphics2D g, Rectangle plot) {
        double[] range = getRange(5, false, clean, knock);
        double step = getStep(range[1] - range[0]);
        range = getRange(step, false, clean, knock);
        paintGrid(g, plot, range[0], range[1], step, false);

        int cleanEnd = paintLine(g, plot, clean, range, CLEAN);
        int knockEnd = paintLine(g, plot, knock, range, KNOCK);

        // Name each line where it ends, moved apart if they'd overlap
        int lineHeight = g.getFontMetrics().getHeight();
        if (clean != null && knock != null && Math.abs(cleanEnd - knockEnd) < lineHeight) {
            int middle = (cleanEnd + knockEnd) / 2;
            boolean knockAbove = knockEnd <= cleanEnd;
            knockEnd = middle + (knockAbove ? -lineHeight / 2 : lineHeight / 2);
            cleanEnd = middle + (knockAbove ? lineHeight / 2 : -lineHeight / 2);
        }
        if (clean != null)
            paintEndLabel(g, plot, "Clean", cleanEnd);
        if (knock != null)
            paintEndLabel(g, plot, "Knocking", knockEnd);
    }

    /**
     * @return Y of the last point, or 0 if nothing was drawn
     */
    private static int paintLine(Graphics2D g, Rectangle plot, double[] values, double[] range, Color color) {
        if (values == null)
            return 0;
        Path2D path = new Path2D.Double();
        int y = 0;
        for (int i = 0; i < values.length; i++) {
            int x = getX(plot, BandFinder.getCenter(i));
            y = getY(plot, values[i], range[0], range[1]);
            if (i == 0)
                path.moveTo(x, y);
            else
                path.lineTo(x, y);
        }
        Stroke oldStroke = g.getStroke();
        g.setColor(color);
        g.setStroke(new BasicStroke(2, BasicStroke.CAP_ROUND, BasicStroke.JOIN_ROUND));
        g.draw(path);
        g.setStroke(oldStroke);
        return y;
    }

    private static void paintEndLabel(Graphics2D g, Rectangle plot, String text, int y) {
        g.setColor(TEXT);
        g.drawString(text, plot.x + plot.width + 8, y + g.getFontMetrics().getAscent() / 2 - 1);
    }

    private void paintDifference(Graphics2D g, Rectangle plot, double[] difference) {
        double[] range = getRange(5, true, difference);
        double step = getStep(range[1] - range[0]);
        range = getRange(step, true, difference);
        paintGrid(g, plot, range[0], range[1], step, true);

        // Zero: no better than chance
        int zero = getY(plot, 0, range[0], range[1]);
        g.setColor(TEXT_SECONDARY);
        g.drawLine(plot.x, zero, plot.x + plot.width, zero);

        paintLine(g, plot, difference, range, TEXT);

        int best = BandFinder.getBestIndex(clean, knock);
        int x = getX(plot, BandFinder.getCenter(best));
        int y = getY(plot, difference[best], range[0], range[1]);
        g.setColor(SURFACE);
        g.fillOval(x - 6, y - 6, 12, 12);
        g.setColor(TEXT);
        g.fillOval(x - 4, y - 4, 8, 8);

        String text = String.format("Best %.1f kHz: %+.1f dB", BandFinder.getCenter(best) / 1000, difference[best]);
        int width = g.getFontMetrics().stringWidth(text);
        int labelX = Math.max(plot.x + 6, Math.min(x - width / 2, plot.x + plot.width - width - 6));
        int labelY = y - 12 < plot.y + 14 ? y + 24 : y - 12;
        paintLabel(g, text, labelX, labelY);
    }

    private static void paintFrequencyAxis(Graphics2D g, Rectangle plot) {
        FontMetrics metrics = g.getFontMetrics();
        int bottom = plot.y + plot.height;
        g.setColor(TEXT_SECONDARY);
        for (int khz = (int) (BandFinder.MIN_HZ / 1000); khz <= BandFinder.MAX_HZ / 1000; khz += 2) {
            int x = getX(plot, khz * 1000);
            String text = khz * 1000 == BandFinder.MAX_HZ ? khz + " kHz" : Integer.toString(khz);
            g.drawLine(x, bottom, x, bottom + 3);
            int textX = x - metrics.stringWidth(Integer.toString(khz)) / 2;
            g.drawString(text, textX, bottom + 5 + metrics.getAscent());
        }
        String title = "Knock filter center frequency";
        g.drawString(title, plot.x + (plot.width - metrics.stringWidth(title)) / 2, bottom + 8 + 2 * metrics.getAscent());
    }

    private void paintFilter(Graphics2D g, Rectangle top, Rectangle bottom) {
        if (filterHz < BandFinder.MIN_HZ || filterHz > BandFinder.MAX_HZ || (clean == null && knock == null))
            return;

        int x = getX(top, filterHz);
        Stroke oldStroke = g.getStroke();
        g.setColor(TEXT_SECONDARY);
        g.setStroke(new BasicStroke(1, BasicStroke.CAP_BUTT, BasicStroke.JOIN_MITER, 10, new float[]{6, 6}, 0));
        g.drawLine(x, top.y, x, top.y + top.height);
        g.drawLine(x, bottom.y, x, bottom.y + bottom.height);
        g.setStroke(oldStroke);

        String text = String.format("In use %.1f kHz", filterHz / 1000);
        int width = g.getFontMetrics().stringWidth(text);
        paintLabel(g, text, Math.min(x + 6, top.x + top.width - width - 6), top.y + 16);
    }

    private void paintHover(Graphics2D g, Rectangle top, Rectangle bottom, double[] difference) {
        if (mouse == null || (clean == null && knock == null))
            return;
        if (mouse.x < top.x || mouse.x > top.x + top.width || mouse.y < top.y || mouse.y > bottom.y + bottom.height)
            return;

        double hz = BandFinder.MIN_HZ + (double) (mouse.x - top.x) / top.width * (BandFinder.MAX_HZ - BandFinder.MIN_HZ);
        int index = (int) Math.round((hz - BandFinder.MIN_HZ) / BandFinder.STEP_HZ);
        index = Math.max(0, Math.min(BandFinder.getCenterCount() - 1, index));
        double center = BandFinder.getCenter(index);

        int x = getX(top, center);
        g.setColor(new Color(0x80efefef, true));
        g.drawLine(x, top.y, x, top.y + top.height);
        g.drawLine(x, bottom.y, x, bottom.y + bottom.height);

        StringBuilder text = new StringBuilder(String.format("%.1f kHz", center / 1000));
        if (clean != null)
            text.append(String.format("   clean %.1f dBv", clean[index]));
        if (knock != null)
            text.append(String.format("   knocking %.1f dBv", knock[index]));
        if (difference != null)
            text.append(String.format("   difference %+.1f dB", difference[index]));

        int width = g.getFontMetrics().stringWidth(text.toString());
        int labelX = Math.max(top.x + 6, Math.min(mouse.x + 12, top.x + top.width - width - 6));
        int labelY = mouse.y - 12 < top.y + 20 ? mouse.y + 24 : mouse.y - 12;
        paintLabel(g, text.toString(), labelX, labelY);
    }

    /**
     * Text with a background, so it can be read on top of the lines
     */
    private static void paintLabel(Graphics2D g, String text, int x, int y) {
        FontMetrics metrics = g.getFontMetrics();
        g.setColor(new Color(0xd0191919, true));
        g.fillRect(x - 4, y - metrics.getAscent() - 2, metrics.stringWidth(text) + 8, metrics.getHeight() + 4);
        g.setColor(TEXT);
        g.drawString(text, x, y);
    }
}
