#include "Views.h"
#include "ReportText.h"
#include "FreqResponse.h"

using namespace juce;

namespace
{
    Verdict lineVerdict (const String& line)
    {
        if (line.startsWith ("[fail]")) return Verdict::fail;
        if (line.startsWith ("[warn]")) return Verdict::warn;
        if (line.startsWith ("[pass]")) return Verdict::pass;
        return Verdict::notRun;
    }

    String hzLabel (double hz)
    {
        if (hz >= 1000.0) return String (hz / 1000.0, std::fmod (hz, 1000.0) > 1.0 ? 1 : 0) + "k";
        return String (roundToInt (hz));
    }

    std::vector<double> hzTicks (double hi)
    {
        std::vector<double> t;
        for (double v : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0, 40000.0 })
            if (v <= hi) t.push_back (v);
        return t;
    }

    void sectionTitle (Graphics& g, Rectangle<float> r, const String& title, const String& sub)
    {
        g.setColour (Theme::ink);
        g.setFont (Theme::font (14.0f, true));
        const float w = GlyphArrangement::getStringWidth (g.getCurrentFont(), title);
        SelectableText::drawText (g, title, r, Justification::centredLeft);
        g.setColour (Theme::inkDim);
        g.setFont (Theme::font (12.5f));
        SelectableText::drawText (g, sub, r.withTrimmedLeft (w + 12), Justification::centredLeft);
    }

    // smoothing choices: combo id -> half-width in 1/48-octave points
    constexpr int smoothWidths[] { 0, 2, 4, 8 };
}

ResponseView::ResponseView()
{
    for (auto* l : { &channelLabel, &smoothLabel })
    {
        l->setColour (Label::textColourId, Theme::inkDim);
        addAndMakeVisible (l);
    }
    channelLabel.setText ("Channel", dontSendNotification);
    smoothLabel.setText ("Smoothing", dontSendNotification);

    channelBox.addItem ("Left", 1);
    channelBox.addItem ("Right", 2);
    channelBox.setSelectedId (1, dontSendNotification);

    smoothBox.addItem ("None", 1);
    smoothBox.addItem ("1/12 octave", 2);
    smoothBox.addItem ("1/6 octave", 3);
    smoothBox.addItem ("1/3 octave", 4);
    smoothBox.setSelectedId (1, dontSendNotification);

    for (auto* c : { &channelBox, &smoothBox })
    {
        c->onChange = [this] { rebuild(); repaint(); };
        addAndMakeVisible (c);
    }
    unwrap.setTooltip ("Follow the phase past +-180 degrees instead of folding it back");
    unwrap.onClick = [this] { rebuild(); repaint(); };
    addAndMakeVisible (unwrap);
}

bool ResponseView::hasData() const
{
    return report != nullptr && report->isEffect && report->response.verdict != Verdict::notRun && ! curves.empty();
}

void ResponseView::setReport (std::shared_ptr<const TestReport> r)
{
    report = std::move (r);
    textSel.clear();
    rebuild();

    bool stereo = false;
    if (report != nullptr)
        for (auto& rr : report->response.rates) stereo = stereo || rr.h.size() > 1;
    channelBox.setEnabled (stereo);
    if (! stereo) channelBox.setSelectedId (1, dontSendNotification);

    for (Component* c : { (Component*) &channelLabel, (Component*) &smoothLabel, (Component*) &channelBox, (Component*) &smoothBox, (Component*) &unwrap })
        c->setVisible (hasData());

    resized();
    repaint();
}

void ResponseView::rebuild()
{
    curves.clear();
    if (report == nullptr || ! report->isEffect)
        return;

    const int ch = channelBox.getSelectedId() == 2 ? 1 : 0;
    const int width = smoothWidths[jlimit (0, 3, smoothBox.getSelectedId() - 1)];

    // colours follow the sample rate's place in the settings, as in the aliasing chart
    for (auto& rr : report->response.rates)
    {
        if (rr.h.empty()) continue;
        size_t index = 0;
        for (size_t i = 0; i < report->settings.sampleRates.size(); ++i)
            if (std::abs (report->settings.sampleRates[i] - rr.sampleRate) < 0.5) index = i;

        Curve c { &rr, Theme::series[index % 4], {}, {} };
        const auto h = FreqResponse::smooth (rr.h[(size_t) jmin (ch, (int) rr.h.size() - 1)], width);
        float offset = 0, last = 0;
        for (size_t i = 0; i < h.size(); ++i)
        {
            c.db.push_back (FreqResponse::db (h[i]));
            float d = FreqResponse::degrees (h[i]);
            if (unwrap.getToggleState())
            {
                if (i > 0)
                {
                    while (d + offset - last > 180.0f) offset -= 360.0f;
                    while (d + offset - last < -180.0f) offset += 360.0f;
                }
                d += offset;
                last = d;
            }
            c.deg.push_back (d);
        }
        curves.push_back (std::move (c));
    }
}

void ResponseView::resized()
{
    auto r = getLocalBounds().toFloat().reduced (16, 10);
    const int lines = report != nullptr ? report->response.findings.size() : 0;
    findingsArea = r.removeFromTop (50.0f + 20.0f * (float) lines);
    barArea = r.removeFromTop (30);
    r.removeFromTop (4);
    magArea = r.removeFromTop (r.getHeight() * 0.58f);
    phaseArea = r;

    auto bar = barArea.toNearestInt();
    channelLabel.setBounds (bar.removeFromLeft (60));
    channelBox.setBounds (bar.removeFromLeft (90).reduced (0, 3));
    bar.removeFromLeft (20);
    smoothLabel.setBounds (bar.removeFromLeft (76));
    smoothBox.setBounds (bar.removeFromLeft (120).reduced (0, 3));
    bar.removeFromLeft (20);
    unwrap.setBounds (bar.removeFromLeft (140));
}

double ResponseView::topHz() const
{
    double hi = 20000;
    for (auto& c : curves) if (! c.rate->hz.empty()) hi = jmax (hi, (double) c.rate->hz.back());
    return hi;
}

Theme::PlotArea ResponseView::magPlot() const
{
    Theme::PlotArea p;
    p.r = Theme::plotInset (magArea.withTrimmedTop (24));
    p.logX = true;
    p.x0 = FreqResponse::lowestHz();
    p.x1 = topHz();

    float lo = 0, hi = 0;
    bool first = true;
    for (auto& c : curves)
        for (float d : c.db)
        {
            if (d < -150) continue;
            lo = first ? d : jmin (lo, d);
            hi = first ? d : jmax (hi, d);
            first = false;
        }

    double top = std::ceil ((hi + 3.0) / 6.0) * 6.0, bottom = std::floor ((lo - 3.0) / 6.0) * 6.0;
    if (top - bottom < 24.0)
    {
        const double mid = std::round ((top + bottom) / 12.0) * 6.0;
        top = mid + 12.0; bottom = mid - 12.0;
    }
    bottom = jmax (bottom, top - 96.0);
    p.y0 = bottom; p.y1 = top;
    return p;
}

Theme::PlotArea ResponseView::phasePlot() const
{
    Theme::PlotArea p;
    p.r = Theme::plotInset (phaseArea.withTrimmedTop (24));
    p.logX = true;
    p.x0 = FreqResponse::lowestHz();
    p.x1 = topHz();
    p.y0 = -180; p.y1 = 180;

    if (unwrap.getToggleState() && ! curves.empty())
    {
        float lo = 0, hi = 0;
        for (auto& c : curves) for (float d : c.deg) { lo = jmin (lo, d); hi = jmax (hi, d); }
        p.y0 = jmin (-180.0, std::floor (lo / 90.0) * 90.0);
        p.y1 = jmax (180.0, std::ceil (hi / 90.0) * 90.0);
    }
    return p;
}

void ResponseView::paint (Graphics& g)
{
    SelectableText::Scope textScope (textSel, g);
    if (report == nullptr)                             { paintEmpty (g, "No results yet."); return; }
    if (! report->isEffect)                            { paintEmpty (g, "Frequency response is measured for effects only: an instrument makes its own signal, so there's no input to compare the output with."); return; }
    if (report->response.verdict == Verdict::notRun)   { paintEmpty (g, "The frequency response test wasn't run."); return; }

    g.fillAll (Theme::page);
    auto& res = report->response;
    textAreas.clear();

    // ---- findings
    {
        auto r = findingsArea;
        // two lines: what went in, then how to read the graphs
        g.setColour (Theme::ink);
        g.setFont (Theme::font (14.0f, true));
        const String sweep = "A " + String (report->settings.sweepSeconds, 1) + " s log sine sweep, 10 Hz to just under Nyquist, at "
                           + String (roundToInt (report->settings.fxInputDb)) + " dBFS peak.";
        noteText (r.withHeight (22), sweep);
        SelectableText::drawFittedText (g, sweep, r.removeFromTop (22).toNearestInt(), Justification::centredLeft, 1, 0.8f);
        g.setColour (Theme::inkDim);
        g.setFont (Theme::font (13.0f));
        noteText (r.withHeight (22), "0 dB and 0 degrees mean straight through. The reported latency is taken out, as a host's delay compensation would.");
        SelectableText::drawFittedText (g, "0 dB and 0 degrees mean straight through. The reported latency is taken out, as a host's delay compensation would.",
                          r.removeFromTop (22).toNearestInt(), Justification::centredLeft, 1, 0.8f);
        r.removeFromTop (4);

        for (auto& line : res.findings)
        {
            auto row = r.removeFromTop (20);
            const auto v = lineVerdict (line);
            noteText (row, v == Verdict::notRun ? line : line.fromFirstOccurrenceOf ("] ", false, false));
            auto icon = row.removeFromLeft (20).reduced (2, 2);
            g.setColour (v == Verdict::notRun ? Theme::raised : Theme::verdictColour (v));
            g.fillRoundedRectangle (icon, 3.0f);
            g.setColour (v == Verdict::notRun ? Theme::inkDim : Theme::inkOn (Theme::verdictColour (v)));
            g.setFont (Theme::font (12.0f, true));
            g.drawText (v == Verdict::notRun ? "i" : Theme::verdictIcon (v), icon, Justification::centred);

            g.setColour (v == Verdict::notRun ? Theme::inkDim : Theme::ink);
            g.setFont (Theme::font (13.0f));
            SelectableText::drawFittedText (g, v == Verdict::notRun ? line : line.fromFirstOccurrenceOf ("] ", false, false),
                              row.withTrimmedLeft (8).toNearestInt(), Justification::centredLeft, 1, 0.7f);
        }
    }

    if (curves.empty())
        return;

    std::vector<std::pair<Colour, String>> legend;
    for (auto& c : curves) legend.push_back ({ c.colour, String (c.rate->sampleRate / 1000.0, 1) + " kHz" });

    const auto drawCurves = [&] (const Theme::PlotArea& p, bool phase)
    {
        Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (p.r.expanded (1).toNearestInt());
        for (auto& c : curves)
        {
            const auto& v = phase ? c.deg : c.db;
            Path path;
            bool started = false;
            for (size_t i = 0; i < v.size(); ++i)
            {
                const Point<float> pt (p.xPx (c.rate->hz[i]), p.yPx (v[i]));
                // a wrapped phase jumps from -180 to +180: don't draw the jump
                const bool jump = phase && i > 0 && std::abs (v[i] - v[i - 1]) > 180.0f;
                if (! started || jump) { path.startNewSubPath (pt); started = true; }
                else path.lineTo (pt);
            }
            g.setColour (c.colour);
            g.strokePath (path, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }
    };

    // ---- magnitude
    const auto mp = magPlot();
    {
        sectionTitle (g, magArea.withHeight (20), "Gain", "output level relative to input, dB");
        std::vector<double> yt;
        const double step = (mp.y1 - mp.y0) > 48 ? 12.0 : 6.0;
        for (double v = mp.y0; v <= mp.y1 + 0.01; v += step) yt.push_back (v);
        mp.drawGrid (g, hzTicks (mp.x1), yt, [] (double hz) { return hzLabel (hz); },
                     [] (double v) { return (v > 0 ? "+" : "") + String (roundToInt (v)); }, "", "dB");
        if (mp.y0 < 0 && mp.y1 > 0)
        {
            g.setColour (Theme::inkDim.withAlpha (0.6f));
            g.drawHorizontalLine (roundToInt (mp.yPx (0)), mp.r.getX(), mp.r.getRight());
        }
        drawCurves (mp, false);
        if (curves.size() > 1)
        {
            // as wide as its entries (drawLegend's spacing), right-aligned inside the plot
            g.setFont (Theme::font (12.0f));
            float w = -18.0f;
            for (auto& item : legend) w += 19.0f + GlyphArrangement::getStringWidth (g.getCurrentFont(), item.second) + 18.0f;
            Theme::drawLegend (g, Rectangle<float> (mp.r.getRight() - w - 10.0f, mp.r.getY() + 4, w, 14), legend);
        }
    }

    // ---- phase
    const auto pp = phasePlot();
    {
        sectionTitle (g, phaseArea.withHeight (20), "Phase", unwrap.getToggleState() ? "degrees, unwrapped" : "degrees, folded into +-180");
        std::vector<double> yt;
        const double step = (pp.y1 - pp.y0) > 1440 ? 720.0 : (pp.y1 - pp.y0) > 720 ? 180.0 : 90.0;
        for (double v = pp.y0; v <= pp.y1 + 0.01; v += step) yt.push_back (v);
        pp.drawGrid (g, hzTicks (pp.x1), yt, [] (double hz) { return hzLabel (hz); },
                     [] (double v) { return String (roundToInt (v)); }, "Frequency (Hz)", "deg");
        g.setColour (Theme::inkDim.withAlpha (0.6f));
        g.drawHorizontalLine (roundToInt (pp.yPx (0)), pp.r.getX(), pp.r.getRight());
        drawCurves (pp, true);
    }

    // ---- hover: crosshair through both plots, values for every rate
    if (mouse.x >= mp.r.getX() && mouse.x <= mp.r.getRight() && (mp.r.contains (mouse) || pp.r.contains (mouse)))
    {
        const double hz = mp.xAt (mouse.x);
        g.setColour (Theme::ink.withAlpha (0.3f));
        g.drawVerticalLine (roundToInt (mouse.x), mp.r.getY(), mp.r.getBottom());
        g.drawVerticalLine (roundToInt (mouse.x), pp.r.getY(), pp.r.getBottom());

        StringArray lines { Theme::formatHz (hz) };
        for (auto& c : curves)
        {
            if (hz > c.rate->hz.back() * 1.01) continue;
            const auto i = (size_t) FreqResponse::indexOf (c.rate->hz, hz);
            g.setColour (c.colour);
            for (auto [p, v] : { std::pair<const Theme::PlotArea*, float> { &mp, c.db[i] }, { &pp, c.deg[i] } })
            {
                const float y = p->yPx (v);
                if (y >= p->r.getY() && y <= p->r.getBottom())
                {
                    g.setColour (Theme::page);
                    g.fillEllipse (Rectangle<float> (12, 12).withCentre ({ p->xPx (c.rate->hz[i]), y }));
                    g.setColour (c.colour);
                    g.fillEllipse (Rectangle<float> (8, 8).withCentre ({ p->xPx (c.rate->hz[i]), y }));
                }
            }
            lines.add (String (c.rate->sampleRate / 1000.0, 1) + " kHz:  " + String (c.db[i], 2) + " dB,  " + String (c.deg[i], 1) + " deg");
        }
        Theme::drawTooltip (g, mouse, lines, getLocalBounds().toFloat());
    }
}

void ResponseView::mouseMove (const MouseEvent& e) { mouse = e.position; repaint(); }
void ResponseView::mouseExit (const MouseEvent&)   { mouse = { -1, -1 }; repaint(); }

String ResponseView::copyText() const
{
    return report != nullptr ? ReportText::responseText (*report) : String();
}
