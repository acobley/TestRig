#include "Views.h"
#include "ReportText.h"
#include "DistortionAnalysis.h"

using namespace juce;

namespace
{
    String hzLabel (double hz)
    {
        if (hz >= 1000.0) return String (hz / 1000.0, std::fmod (hz, 1000.0) > 1.0 ? 1 : 0) + "k";
        return String (roundToInt (hz));
    }

    std::vector<double> hzTicks (double hi)
    {
        std::vector<double> t;
        for (double v : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
            if (v <= hi * 1.001) t.push_back (v);
        return t;
    }

    constexpr double topDb = 12.0, bottomDb = -160.0;
}

DistortionView::DistortionView()
{
    rateLabel.setText ("Sample rate", dontSendNotification);
    rateLabel.setColour (Label::textColourId, Theme::inkDim);
    addChildComponent (rateLabel);
    rateBox.onChange = [this] { resized(); repaint(); };
    addChildComponent (rateBox);
}

void DistortionView::setReport (std::shared_ptr<const TestReport> r)
{
    report = std::move (r);
    textSel.clear();
    rateBox.clear (dontSendNotification);
    if (report != nullptr)
        for (size_t i = 0; i < report->distortion.rates.size(); ++i)
            rateBox.addItem (String (report->distortion.rates[i].sampleRate / 1000.0, 1) + " kHz", (int) i + 1);
    rateBox.setSelectedItemIndex (0, dontSendNotification);

    const bool show = report != nullptr && report->distortion.verdict != Verdict::notRun && report->distortion.rates.size() > 1;
    rateBox.setVisible (show);
    rateLabel.setVisible (show);
    resized();
    repaint();
}

const DistortionRate* DistortionView::rate() const
{
    if (report == nullptr || report->distortion.rates.empty()) return nullptr;
    const int i = jlimit (0, (int) report->distortion.rates.size() - 1, rateBox.getSelectedItemIndex());
    return &report->distortion.rates[(size_t) i];
}

/** The findings come as a block per rate (a header, then indented lines),
    in the order of the rates, then notes: only the selected rate's block. */
StringArray DistortionView::shownFindings() const
{
    StringArray out;
    if (report == nullptr) return out;
    const int selected = jmax (0, rateBox.getSelectedItemIndex());
    int block = -1;
    bool inBlocks = true;
    for (auto& line : report->distortion.findings)
    {
        const bool indented = line.startsWith ("    ");
        if (! indented && inBlocks && block + 1 < (int) report->distortion.rates.size()) ++block;
        else if (! indented) { inBlocks = false; block = -1; }
        if (! inBlocks || block == selected) out.add (line);
    }
    return out;
}

void DistortionView::resized()
{
    auto r = getLocalBounds().toFloat().reduced (16, 10);
    const int lines = shownFindings().size();
    findingsArea = r.removeFromTop (50.0f + 20.0f * (float) lines);
    barArea = r.removeFromTop (rateBox.isVisible() ? 30.0f : 0.0f);
    r.removeFromTop (4);
    plotArea = r;

    auto bar = barArea.toNearestInt();
    rateLabel.setBounds (bar.removeFromLeft (84));
    rateBox.setBounds (bar.removeFromLeft (100).reduced (0, 3));
}

Theme::PlotArea DistortionView::plot() const
{
    Theme::PlotArea p;
    p.r = Theme::plotInset (plotArea.withTrimmedTop (24));
    p.logX = true;
    p.x0 = 20.0;
    p.x1 = 20000.0;
    if (auto* d = rate()) p.x1 = jmin (20000.0, d->sampleRate / 2);
    p.y0 = bottomDb;
    p.y1 = topDb;
    return p;
}

void DistortionView::paint (Graphics& g)
{
    SelectableText::Scope textScope (textSel, g);
    if (report == nullptr)                               { paintEmpty (g, "No results yet."); return; }
    if (report->distortion.verdict == Verdict::notRun)   { paintEmpty (g, "The distortion test wasn't run."); return; }

    g.fillAll (Theme::page);
    const auto* d = rate();
    textAreas.clear();

    // ---- what went in, how to read it, then the findings
    {
        auto r = findingsArea;
        g.setColour (Theme::ink);
        g.setFont (Theme::font (14.0f, true));
        const String in = report->isEffect
            ? "One steady sine near " + String (roundToInt (report->settings.distortionHz)) + " Hz at " + String (report->settings.distortionDb, 1)
                + " dBFS peak, on an odd FFT bin (as The Lab does), left channel."
            : "One held note near " + String (roundToInt (report->settings.distortionHz)) + " Hz, left channel: for an instrument this is the oscillator's own "
                "harmonic content, information rather than pass/fail.";
        noteText (r.withHeight (22), in);
        SelectableText::drawFittedText (g, in, r.removeFromTop (22).toNearestInt(), Justification::centredLeft, 1, 0.75f);
        g.setColour (Theme::inkDim);
        g.setFont (Theme::font (13.0f));
        noteText (r.withHeight (22), "dB re fundamental (0 dB). THD counts every harmonic below Nyquist, as The Lab's; a saturator is meant to add them, so this is information, not a verdict.");
        SelectableText::drawFittedText (g, "dB re fundamental (0 dB). THD counts every harmonic below Nyquist, as The Lab's; a saturator is meant to add them, so this is information, not a verdict.",
                          r.removeFromTop (22).toNearestInt(), Justification::centredLeft, 1, 0.7f);
        r.removeFromTop (4);

        for (auto& line : shownFindings())
        {
            auto row = r.removeFromTop (20);
            const bool sub = line.startsWith ("    ");
            noteText (row, line.trim());
            g.setColour (sub ? Theme::inkDim : Theme::ink);
            g.setFont (sub ? Theme::mono (12.5f) : Theme::font (13.0f));
            SelectableText::drawFittedText (g, line.trim(), row.withTrimmedLeft (sub ? 20.0f : 0.0f).toNearestInt(), Justification::centredLeft, 1, 0.65f);
        }
    }

    const auto p = plot();
    g.setColour (Theme::ink);
    g.setFont (Theme::font (14.0f, true));
    const String title = "Distortion";
    SelectableText::drawText (g, title, plotArea.withHeight (20), Justification::centredLeft);
    if (d != nullptr && ! d->silent)
    {
        g.setColour (Theme::inkDim);
        g.setFont (Theme::font (12.5f));
        SelectableText::drawText (g, "THD " + DistortionAnalysis::percentText (d->thdPercent) + "   THD dB " + String (d->thdDb, 1) + " dB   THD+N "
                        + String (d->thdnDb, 1) + " dB   FFT " + String (d->fftSize) + ", " + String (d->binHz(), 2) + " Hz bins",
                    plotArea.withHeight (20).withTrimmedLeft (GlyphArrangement::getStringWidth (Theme::font (14.0f, true), title) + 14.0f),
                    Justification::centredLeft);
    }

    std::vector<double> yt;
    for (double v = 0; v >= bottomDb - 0.01; v -= 20.0) yt.push_back (v);
    p.drawGrid (g, hzTicks (p.x1), yt, [] (double hz) { return hzLabel (hz); },
                [] (double v) { return String (roundToInt (v)); }, "Frequency (Hz)", "dB re fund.");

    if (d == nullptr || d->silent)
    {
        g.setColour (Theme::inkDim);
        g.setFont (Theme::font (14.0f));
        SelectableText::drawText (g, "Silent: nothing came out to measure.", p.r, Justification::centred);
        return;
    }

    // ---- the spectrum: the strongest bin under each pixel column
    const double bin = d->binHz();
    const int width = (int) std::ceil (p.r.getWidth()) + 1;
    std::vector<float> column ((size_t) width, -1000.0f);
    const int kLo = jmax (1, (int) std::floor (p.x0 / bin)), kHi = jmin ((int) d->spectrumDb.size() - 1, (int) std::ceil (p.x1 / bin));
    for (int k = kLo; k <= kHi; ++k)
    {
        const int x = (int) std::floor (p.xPx (k * bin) - p.r.getX());
        if (x >= 0 && x < width) column[(size_t) x] = jmax (column[(size_t) x], d->spectrumDb[(size_t) k]);
    }

    Path line;
    bool started = false;
    for (int x = 0; x < width; ++x)
    {
        if (column[(size_t) x] < -999.0f) continue;
        const Point<float> pt (p.r.getX() + (float) x + 0.5f, p.yPx (jlimit (bottomDb, topDb, (double) column[(size_t) x])));
        if (! started) { line.startNewSubPath (pt); started = true; }
        else line.lineTo (pt);
    }

    {
        Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (p.r.toNearestInt());
        Path fill (line);
        if (started)
        {
            fill.lineTo (line.getCurrentPosition().withY (p.r.getBottom()));
            fill.lineTo ({ line.getBounds().getX(), p.r.getBottom() });
            fill.closeSubPath();
            g.setColour (Theme::series[0].withAlpha (0.14f));
            g.fillPath (fill);
        }
        g.setColour (Theme::series[0]);
        g.strokePath (line, PathStrokeType (1.3f));

        // the median noise floor
        g.setColour (Theme::inkDim.withAlpha (0.5f));
        const float fy = p.yPx (d->noiseFloorDbc);
        for (float x = p.r.getX(); x < p.r.getRight(); x += 8.0f)
            g.drawLine (x, fy, jmin (p.r.getRight(), x + 4.0f), fy, 1.0f);
        g.setFont (Theme::font (11.5f));
        SelectableText::drawText (g, "median floor " + String (d->noiseFloorDbc, 1) + " dB", Rectangle<float> (p.r.getRight() - 170.0f, fy - 16.0f, 166.0f, 14.0f),
                    Justification::centredRight);

        // the fundamental and the harmonic markers, labelled as in The Lab
        const auto marker = [&] (double hz, float db, const String& label, bool hollow, Colour c)
        {
            const Point<float> at (p.xPx (hz), p.yPx (jlimit (bottomDb, topDb, (double) db)));
            g.setColour (Theme::page);
            g.fillEllipse (Rectangle<float> (11, 11).withCentre (at));
            g.setColour (c);
            if (hollow) g.drawEllipse (Rectangle<float> (8, 8).withCentre (at), 1.5f);
            else        g.fillEllipse (Rectangle<float> (8, 8).withCentre (at));
            g.setColour (Theme::ink);
            g.setFont (Theme::font (12.0f, true));
            SelectableText::drawText (g, label, Rectangle<float> (60, 14).withCentre (at.translated (0, -13)), Justification::centred);
        };

        marker (d->f0, 0.0f, "f0", false, Theme::series[0]);
        for (auto& h : d->harmonics)
            if (! h.aboveNyquist && h.hz <= p.x1)
                marker (h.hz, h.dbc, "H" + String (h.h), h.atFloor, h.atFloor ? Theme::inkDim : Theme::series[1]);
    }

    // ---- hover: the level under the mouse, or the harmonic it's on
    if (p.r.contains (mouse))
    {
        const double hz = p.xAt (mouse.x);
        g.setColour (Theme::ink.withAlpha (0.3f));
        g.drawVerticalLine (roundToInt (mouse.x), p.r.getY(), p.r.getBottom());

        StringArray lines;
        const DistortionHarmonic* near = nullptr;
        for (auto& h : d->harmonics)
            if (! h.aboveNyquist && std::abs (p.xPx (h.hz) - mouse.x) < 6.0f) near = &h;

        if (std::abs (p.xPx (d->f0) - mouse.x) < 6.0f)
            lines.add ("Fundamental " + String (d->f0, 2) + " Hz:  " + String (d->fundamentalDbfs, 1) + " dBFS out");
        else if (near != nullptr)
            lines.add ("H" + String (near->h) + "  " + Theme::formatHz (near->hz) + ":  " + (near->atFloor ? "below " : "") + String (near->dbc, 1) + " dB re fundamental");

        // the strongest bin within 3 px either side
        const int a = jmax (1, (int) std::floor (p.xAt (mouse.x - 3.0f) / bin)), b = jmin ((int) d->spectrumDb.size() - 1, (int) std::ceil (p.xAt (mouse.x + 3.0f) / bin));
        int best = a;
        for (int k = a; k <= b; ++k) if (d->spectrumDb[(size_t) k] > d->spectrumDb[(size_t) best]) best = k;
        lines.add (Theme::formatHz (hz) + "  (peak " + Theme::formatHz (best * bin) + ":  " + String (d->spectrumDb[(size_t) best], 1) + " dB)");
        Theme::drawTooltip (g, mouse, lines, getLocalBounds().toFloat());
    }
}

void DistortionView::mouseMove (const MouseEvent& e) { mouse = e.position; repaint(); }
void DistortionView::mouseExit (const MouseEvent&)   { mouse = { -1, -1 }; repaint(); }

String DistortionView::copyText() const
{
    return report != nullptr ? ReportText::distortionText (*report) : String();
}
