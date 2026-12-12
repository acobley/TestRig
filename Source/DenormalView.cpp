#include "Views.h"
#include "ReportText.h"

using namespace juce;

namespace
{
    constexpr double zeroDb = -960.0;            // where an exact 0 is drawn
    constexpr double smallestNormalDb = -758.6;  // 20 log10 (1.18e-38)
    constexpr double smallestDenormDb = -897.0;  // 20 log10 (1.4e-45)

    double levelDb (float peak) { return peak > 0 ? 20.0 * std::log10 ((double) peak) : zeroDb; }

    Verdict lineVerdict (const String& line)
    {
        if (line.startsWith ("[fail]")) return Verdict::fail;
        if (line.startsWith ("[warn]")) return Verdict::warn;
        if (line.startsWith ("[pass]")) return Verdict::pass;
        return Verdict::notRun;
    }

    void dashedV (Graphics& g, float x, float top, float bottom)
    {
        Path p, d;
        p.startNewSubPath (x, top);
        p.lineTo (x, bottom);
        const float pattern[] { 4.0f, 4.0f };
        PathStrokeType (1.0f).createDashedStroke (d, p, pattern, 2);
        g.fillPath (d);
    }
}

void DenormalView::setReport (std::shared_ptr<const TestReport> r)
{
    report = std::move (r);
    textSel.clear();
    resized();
    repaint();
}

void DenormalView::resized()
{
    auto r = getLocalBounds().toFloat().reduced (16, 10);
    const int lines = report != nullptr ? report->denormals.findings.size() : 0;
    findingsArea = r.removeFromTop (30.0f + 20.0f * (float) lines);
    r.removeFromTop (6);
    timeArea = r.removeFromTop (r.getHeight() * 0.5f);
    levelArea = r;
}

Theme::PlotArea DenormalView::timePlot() const
{
    Theme::PlotArea p;
    p.r = Theme::plotInset (timeArea.withTrimmedTop (24));
    p.logY = true;
    if (report == nullptr) return p;

    auto& d = report->denormals;
    float lo = 1e9f, hi = 0;
    for (auto* run : { &d.plain, &d.flushed })
        for (float us : run->blockMicros) { lo = jmin (lo, us); hi = jmax (hi, us); }

    p.x0 = 0;
    p.x1 = jmax (1.0, (double) d.plain.blockMicros.size() * d.blockSize / jmax (1.0, d.sampleRate));
    p.y0 = std::pow (10.0, std::floor (std::log10 (jmax (0.05f, lo))));
    p.y1 = std::pow (10.0, std::ceil (std::log10 (jmax (p.y0 * 10, (double) hi * 1.2))));
    return p;
}

Theme::PlotArea DenormalView::levelPlot() const
{
    Theme::PlotArea p;
    p.r = Theme::plotInset (levelArea.withTrimmedTop (24));
    p.x0 = timePlot().x0;
    p.x1 = timePlot().x1;
    p.y0 = zeroDb - 20;
    p.y1 = 20;
    return p;
}

void DenormalView::paint (Graphics& g)
{
    SelectableText::Scope textScope (textSel, g);
    if (report == nullptr || report->denormals.verdict == Verdict::notRun)
    {
        paintEmpty (g, report == nullptr ? "No results yet." : "The denormal test wasn't run.");
        return;
    }

    g.fillAll (Theme::page);
    auto& d = report->denormals;
    textAreas.clear();

    // ---- findings
    {
        auto r = findingsArea;
        auto head = r.removeFromTop (26);
        g.setColour (Theme::ink);
        g.setFont (Theme::font (14.0f, true));
        const String headText = String (report->isEffect ? "Four sine tones fed in from 1-2 s" : "Chord held 1-2 s") + ", then " + String (roundToInt (report->settings.denormalTailSeconds)) + " s of silence at "
                              + String (d.sampleRate / 1000.0, 1) + " kHz, " + String (d.blockSize) + "-sample blocks. Run with the host's "
                                "flush-to-zero off (blue) and on (orange).";
        noteText (head, headText);
        SelectableText::drawText (g, headText, head, Justification::centredLeft);

        for (auto& line : d.findings)
        {
            auto row = r.removeFromTop (20);
            noteText (row, line.fromFirstOccurrenceOf ("] ", false, false));
            const auto v = lineVerdict (line);
            auto icon = row.removeFromLeft (20).reduced (2, 2);
            g.setColour (v == Verdict::notRun ? Theme::raised : Theme::verdictColour (v));
            g.fillRoundedRectangle (icon, 3.0f);
            g.setColour (v == Verdict::notRun ? Theme::inkDim : Theme::inkOn (Theme::verdictColour (v)));
            g.setFont (Theme::font (12.0f, true));
            g.drawText (v == Verdict::notRun ? "i" : Theme::verdictIcon (v), icon, Justification::centred);

            g.setColour (v == Verdict::notRun ? Theme::inkDim : Theme::ink);
            g.setFont (Theme::font (13.0f));
            SelectableText::drawFittedText (g, line.fromFirstOccurrenceOf ("] ", false, false), row.withTrimmedLeft (8).toNearestInt(),
                              Justification::centredLeft, 1, 0.7f);
        }
    }

    const auto runs = { std::pair<const DenormalRun*, Colour> { &d.plain, Theme::series[0] },
                        std::pair<const DenormalRun*, Colour> { &d.flushed, Theme::series[1] } };
    const double secondsPerBlock = d.blockSize / d.sampleRate;

    const auto markNotes = [&] (const Theme::PlotArea& p)
    {
        g.setColour (Theme::inkDim);
        g.setFont (Theme::font (11.0f));
        for (auto [t, label] : { std::pair<double, String> { d.noteOnSeconds, "note on" }, std::pair<double, String> { d.noteOffSeconds, "note off" } })
        {
            const float x = p.xPx (t);
            dashedV (g, x, p.r.getY(), p.r.getBottom());
            SelectableText::drawText (g, label, Rectangle<float> (x + 4, p.r.getY() + 2, 60, 12), Justification::centredLeft);
        }
    };

    const auto drawSeries = [&] (const Theme::PlotArea& p, std::function<double (const DenormalRun&, size_t)> value)
    {
        for (auto [run, colour] : runs)
        {
            Path path;
            for (size_t i = 0; i < run->blockMicros.size(); ++i)
            {
                const Point<float> pt (p.xPx ((double) i * secondsPerBlock),
                                       jlimit (p.r.getY(), p.r.getBottom(), p.yPx (value (*run, i))));
                if (i == 0) path.startNewSubPath (pt); else path.lineTo (pt);
            }
            g.setColour (colour);
            g.strokePath (path, PathStrokeType (1.4f));
        }
    };

    // ---- block time
    {
        g.setColour (Theme::ink);
        g.setFont (Theme::font (14.0f, true));
        SelectableText::drawText (g, "CPU time per block", timeArea.withHeight (20), Justification::centredLeft);
        g.setColour (Theme::inkDim);
        g.setFont (Theme::font (12.5f));
        SelectableText::drawText (g, "log scale. A blue line that climbs after the note-off and stays above the orange one is denormal arithmetic.",
                    timeArea.withHeight (20).withTrimmedLeft (140), Justification::centredLeft);

        const auto p = timePlot();
        std::vector<double> yt;
        for (double v = p.y0; v <= p.y1 * 1.001; v *= 10) yt.push_back (v);
        p.drawGrid (g, Theme::niceTicks (p.x0, p.x1, 10), yt, [] (double t) { return String (roundToInt (t)) + " s"; },
                    [] (double us) { return us >= 1000 ? String (roundToInt (us / 1000)) + " ms" : String (us, us < 1 ? 1 : 0) + " us"; },
                    "", "Block time");
        markNotes (p);
        drawSeries (p, [] (const DenormalRun& r, size_t i) { return (double) jmax (0.01f, r.blockMicros[i]); });
        Theme::drawLegend (g, Rectangle<float> (p.r.getRight() - 300, p.r.getY() + 4, 300, 14),
                           { { Theme::series[0], "Host FTZ off" }, { Theme::series[1], "Host FTZ on" } });
    }

    // ---- output level
    {
        g.setColour (Theme::ink);
        g.setFont (Theme::font (14.0f, true));
        SelectableText::drawText (g, "Output level per block", levelArea.withHeight (20), Justification::centredLeft);
        g.setColour (Theme::inkDim);
        g.setFont (Theme::font (12.5f));
        SelectableText::drawText (g, "peak, dBFS, all the way down to the smallest float. A healthy release drops to the bottom line (exact zero).",
                    levelArea.withHeight (20).withTrimmedLeft (170), Justification::centredLeft);

        const auto p = levelPlot();
        p.drawGrid (g, Theme::niceTicks (p.x0, p.x1, 10), { -900, -750, -600, -450, -300, -150, 0 },
                    [] (double t) { return String (roundToInt (t)) + " s"; }, [] (double v) { return String ((int) v); },
                    "Time", "dBFS");

        // the denormal range, and the exact-zero floor
        const float yTop = p.yPx (smallestNormalDb), yBottom = p.yPx (smallestDenormDb);
        g.setColour (Theme::critical.withAlpha (0.14f));
        g.fillRect (Rectangle<float> (p.r.getX(), yTop, p.r.getWidth(), yBottom - yTop));
        g.setColour (Theme::inkDim);
        g.setFont (Theme::font (11.0f));
        SelectableText::drawText (g, "denormal range", Rectangle<float> (p.r.getX() + 6, yTop + 2, 120, 12), Justification::centredLeft);
        SelectableText::drawText (g, "exact 0", Rectangle<float> (p.r.getX() - 56, p.yPx (zeroDb) - 7, 50, 14), Justification::centredRight);
        g.setColour (Theme::grid.brighter (0.2f));
        g.drawHorizontalLine (roundToInt (p.yPx (zeroDb)), p.r.getX(), p.r.getRight());

        markNotes (p);
        drawSeries (p, [] (const DenormalRun& r, size_t i) { return levelDb (r.blockPeak[i]); });
        Theme::drawLegend (g, Rectangle<float> (p.r.getRight() - 300, p.r.getY() + 4, 300, 14),
                           { { Theme::series[0], "Host FTZ off" }, { Theme::series[1], "Host FTZ on" } });
    }

    // ---- hover
    const auto tp = timePlot(), lp = levelPlot();
    if (mouse.x >= tp.r.getX() && mouse.x <= tp.r.getRight() && (tp.r.contains (mouse) || lp.r.contains (mouse)))
    {
        const double t = tp.xAt (mouse.x);
        const size_t i = (size_t) jmax (0.0, t / secondsPerBlock);
        g.setColour (Theme::ink.withAlpha (0.3f));
        g.drawVerticalLine (roundToInt (mouse.x), tp.r.getY(), tp.r.getBottom());
        g.drawVerticalLine (roundToInt (mouse.x), lp.r.getY(), lp.r.getBottom());

        StringArray lines { String (t, 2) + " s  (block " + String ((int) i) + ")" };
        for (auto [run, colour] : runs)
        {
            if (i >= run->blockMicros.size()) continue;
            const float pk = run->blockPeak[i];
            lines.add (String (run == &d.plain ? "FTZ off: " : "FTZ on:  ") + String (run->blockMicros[i], 1) + " us,  "
                       + (pk > 0 ? String (levelDb (pk), 1) + " dBFS" : String ("exact 0"))
                       + (run->blockSubnormals[i] > 0 ? ",  " + String (run->blockSubnormals[i]) + " denormals" : String()));
        }
        Theme::drawTooltip (g, mouse, lines, getLocalBounds().toFloat());
    }
}

void DenormalView::mouseMove (const MouseEvent& e) { mouse = e.position; repaint(); }
void DenormalView::mouseExit (const MouseEvent&)   { mouse = { -1, -1 }; repaint(); }

String DenormalView::copyText() const
{
    return report != nullptr ? ReportText::denormalText (*report) : String();
}
