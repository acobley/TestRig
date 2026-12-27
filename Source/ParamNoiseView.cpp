#include "Views.h"
#include "ReportText.h"

using namespace juce;

//==============================================================================
/** Parameter noise: the parameters, worst first, on the left; for the one
    picked, its click score through the whole render (the steps shaded, the
    yardstick and the WARN and FAIL lines drawn), and the half second of output
    round its worst moment, to look at and to listen to. */
ParamNoiseView::ParamNoiseView()
{
    list.setRowHeight (26);
    list.setColour (ListBox::backgroundColourId, Theme::page);
    list.setColour (ListBox::outlineColourId, Theme::outline);
    list.setOutlineThickness (1);
    addAndMakeVisible (list);

    listenButton.setTooltip ("Play the half second round the worst moment in your default audio player (a WAV in the temporary folder)");
    listenButton.onClick = [this] { listen(); };
    saveButton.setTooltip ("Save the half second round the worst moment as a WAV file");
    saveButton.onClick = [this] { saveClip(); };
    for (auto* b : { &listenButton, &saveButton })
        addChildComponent (b);
}

void ParamNoiseView::setReport (std::shared_ptr<const TestReport> r)
{
    report = std::move (r);
    textSel.clear();
    list.updateContent();
    const bool ran = report != nullptr && report->paramNoise.verdict != Verdict::notRun && ! report->paramNoise.cases.empty();
    list.setVisible (ran);
    listenButton.setVisible (ran);
    saveButton.setVisible (ran);
    if (ran) list.selectRow (0);
    resized();
    repaint();
}

const ParamNoiseCase* ParamNoiseView::selected() const
{
    if (report == nullptr) return nullptr;
    const auto& cases = report->paramNoise.cases;
    const int row = list.getSelectedRow();
    return isPositiveAndBelow (row, (int) cases.size()) ? &cases[(size_t) row] : nullptr;
}

int ParamNoiseView::getNumRows()
{
    return report != nullptr ? (int) report->paramNoise.cases.size() : 0;
}

void ParamNoiseView::paintListBoxItem (int row, Graphics& g, int width, int height, bool isSelected)
{
    if (report == nullptr || ! isPositiveAndBelow (row, (int) report->paramNoise.cases.size())) return;
    const auto& c = report->paramNoise.cases[(size_t) row];

    g.fillAll (isSelected ? Theme::raised : (row % 2 ? Theme::surface : Theme::page));
    auto r = Rectangle<float> (0, 0, (float) width, (float) height).reduced (8, 3);
    Theme::drawBadge (g, r.removeFromLeft (62).reduced (0, 1), c.verdict, 11.5f);
    r.removeFromLeft (8);

    g.setColour (Theme::inkDim);
    g.setFont (Theme::mono (12.5f));
    const auto figure = c.nonFinite ? String ("NaN") : c.excessDb > -99.0f ? (c.excessDb >= 0 ? "+" : "") + String (c.excessDb, 1) : String ("-");
    SelectableText::drawText (g, figure, r.removeFromRight (52), Justification::centredRight);
    g.setColour (Theme::ink);
    g.setFont (Theme::font (13.5f, isSelected));
    SelectableText::drawText (g, c.name + (c.stepped ? "  (" + String (c.numSteps) + "-way)" : String()), r.withTrimmedRight (6), Justification::centredLeft, true);
}

void ParamNoiseView::resized()
{
    auto r = getLocalBounds().toFloat().reduced (16, 10);
    headerArea = r.removeFromTop (78);
    r.removeFromTop (6);
    const auto left = r.removeFromLeft (jmin (340.0f, r.getWidth() * 0.32f));
    list.setBounds (left.withTrimmedTop (22).toNearestInt());
    listHeading = left.withHeight (20);
    r.removeFromLeft (16);

    traceArea = r.removeFromTop (r.getHeight() * 0.55f);
    r.removeFromTop (8);
    auto bar = r.removeFromTop (26);
    clipHeading = bar;
    saveButton.setBounds (bar.removeFromRight (110).toNearestInt());
    bar.removeFromRight (8);
    listenButton.setBounds (bar.removeFromRight (90).toNearestInt());
    clipArea = r;
}

Theme::PlotArea ParamNoiseView::tracePlot (const ParamNoiseCase& c) const
{
    Theme::PlotArea p;
    p.r = Theme::plotInset (traceArea.withTrimmedTop (24));
    const double sr = jmax (1.0, report->paramNoise.sampleRate);
    p.x0 = 0;
    p.x1 = jmax (0.1, (double) c.traceDb.size() * ParamNoiseCase::traceHop / sr);
    p.y0 = -10;
    float top = jmax (30.0f, c.baselineDb + report->paramNoise.failDb + 6.0f);
    for (float v : c.traceDb) top = jmax (top, v + 4.0f);
    p.y1 = std::ceil (top / 10.0f) * 10.0f;
    return p;
}

Theme::PlotArea ParamNoiseView::clipPlot (const ParamNoiseCase& c) const
{
    Theme::PlotArea p;
    p.r = Theme::plotInset (clipArea);
    const double sr = jmax (1.0, report->paramNoise.sampleRate);
    const double len = c.clip.empty() ? 0.5 : (double) c.clip[0].size() / sr;
    p.x0 = c.clipStart;
    p.x1 = c.clipStart + jmax (0.001, len);
    float peak = 1.0e-4f;
    for (auto& ch : c.clip) for (float v : ch) peak = jmax (peak, std::abs (v));
    p.y0 = -peak * 1.1;
    p.y1 = peak * 1.1;
    return p;
}

void ParamNoiseView::paint (Graphics& g)
{
    SelectableText::Scope textScope (textSel, g);
    if (report == nullptr) { paintEmpty (g, "No results yet."); return; }
    const auto& pn = report->paramNoise;
    if (pn.verdict == Verdict::notRun)
    {
        paintEmpty (g, "The parameter noise test wasn't run. It isn't part of Run Tests: press Parameter Noise on the left "
                       "(after Edit Patch, if you like) to hold three notes while each parameter is swept and jumped in turn, "
                       "and find the ones that click or zipper. Type part of a name in the box beside it to move only some.");
        return;
    }

    g.fillAll (Theme::page);
    textAreas.clear();

    // ---- what was played, the verdict, how to read it
    {
        auto r = headerArea;
        auto top = r.removeFromTop (24);
        Theme::drawBadge (g, top.removeFromLeft (70).reduced (0, 2), pn.verdict);
        top.removeFromLeft (10);
        g.setColour (Theme::ink);
        g.setFont (Theme::font (14.0f, true));
        noteText (top, pn.summary);
        SelectableText::drawFittedText (g, pn.summary, top.toNearestInt(), Justification::centredLeft, 1, 0.7f);

        StringArray notes;
        for (int n : pn.notes) notes.add (MidiMessage::getMidiNoteName (n, true, true, 4));
        const String played = String (report->isEffect ? "Tones at " : "Holding ") + notes.joinIntoString (", ") + " at " + String (pn.sampleRate / 1000.0, 1)
                            + " kHz in blocks of " + String (pn.blockSize) + ", " + String (pn.secondsPerParameter, 1) + " s per parameter: settle at 0, "
                            "slow sweep 0 -> 1, fast sweeps 1 -> 0 -> 1, jumps (on and inside host blocks), back to its setting."
                            + (pn.filter.isNotEmpty() ? "  Only names containing: " + pn.filter : String());
        const String how = "Click score: each moment's sharpest step against what the notes held with nothing moving do at the same moment. "
                           "Judged against the loudest the parameter's own settled holds reach (the yardstick): WARN from +"
                           + String (pn.warnDb, 0) + " dB, FAIL from +" + String (pn.failDb, 0) + " dB; a switch or a few-way choice is WARN at worst.";
        g.setColour (Theme::inkDim);
        g.setFont (Theme::font (12.5f));
        auto l1 = r.removeFromTop (24), l2 = r.removeFromTop (26);
        noteText (l1, played);
        noteText (l2, how);
        SelectableText::drawFittedText (g, played, l1.toNearestInt(), Justification::centredLeft, 1, 0.7f);
        SelectableText::drawFittedText (g, how, l2.toNearestInt(), Justification::centredLeft, 2, 0.7f);
    }

    g.setColour (Theme::ink);
    g.setFont (Theme::font (14.0f, true));
    SelectableText::drawText (g, "Parameters, worst first", listHeading, Justification::centredLeft);

    if (pn.cases.empty()) return;
    const auto* c = selected();
    if (c == nullptr) return;

    // ---- the click score through the render
    {
        const auto p = tracePlot (*c);
        g.setColour (Theme::ink);
        g.setFont (Theme::font (14.0f, true));
        const String title = c->name + ": click score";
        SelectableText::drawText (g, title, traceArea.withHeight (20), Justification::centredLeft);
        g.setColour (Theme::inkDim);
        g.setFont (Theme::font (12.5f));
        SelectableText::drawText (g, c->detail, traceArea.withHeight (20).withTrimmedLeft (GlyphArrangement::getStringWidth (Theme::font (14.0f, true), title) + 14.0f),
                                  Justification::centredLeft, true);

        // the steps that move the parameter, shaded behind the grid
        for (auto& s : c->steps)
            if (s.moves)
            {
                const float x0 = p.xPx (s.start), x1 = jmax (x0 + 2.0f, p.xPx (s.end));
                const auto colour = s.excessDb >= pn.failDb ? Theme::critical : s.excessDb >= pn.warnDb ? Theme::warning : Theme::series[0];
                g.setColour (colour.withAlpha (0.12f));
                g.fillRect (Rectangle<float> (x0, p.r.getY(), jmin (x1, p.r.getRight()) - x0, p.r.getHeight()));
            }

        std::vector<double> yt;
        for (double v = p.y0; v <= p.y1 + 0.01; v += 10.0) yt.push_back (v);
        p.drawGrid (g, Theme::niceTicks (p.x0, p.x1, 10), yt, [] (double s) { return String (s, 1); },
                    [] (double v) { return String (roundToInt (v)); }, "Time (s)", "Score (dB)");

        Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (p.r.toNearestInt());

        // the yardstick and the WARN and FAIL lines
        const auto hline = [&] (float db, Colour colour, const String& label)
        {
            const float y = p.yPx (db);
            g.setColour (colour.withAlpha (0.8f));
            for (float x = p.r.getX(); x < p.r.getRight(); x += 8.0f)
                g.drawLine (x, y, jmin (p.r.getRight(), x + 4.0f), y, 1.0f);
            g.setFont (Theme::font (11.5f));
            SelectableText::drawText (g, label, Rectangle<float> (p.r.getRight() - 220.0f, y - 15.0f, 216.0f, 14.0f), Justification::centredRight);
        };
        hline (c->baselineDb, Theme::inkDim, "yardstick (settled holds) " + String (c->baselineDb, 1) + " dB");
        hline (c->baselineDb + pn.warnDb, Theme::warning, "WARN");
        hline (c->baselineDb + pn.failDb, Theme::critical, "FAIL");

        Path line;
        const double sr = jmax (1.0, pn.sampleRate);
        bool started = false;
        for (size_t i = 0; i < c->traceDb.size(); ++i)
        {
            const Point<float> pt (p.xPx ((double) i * ParamNoiseCase::traceHop / sr), p.yPx (jlimit (p.y0, p.y1, (double) c->traceDb[i])));
            if (! started) { line.startNewSubPath (pt); started = true; }
            else line.lineTo (pt);
        }
        g.setColour (Theme::series[0]);
        g.strokePath (line, PathStrokeType (1.2f));

        if (c->verdict == Verdict::fail || c->verdict == Verdict::warn)
        {
            g.setColour (Theme::verdictColour (c->verdict));
            g.drawVerticalLine (roundToInt (p.xPx (c->worstSeconds)), p.r.getY(), p.r.getBottom());
        }

        if (p.r.contains (mouse))
        {
            const double t = p.xAt (mouse.x);
            g.setColour (Theme::ink.withAlpha (0.3f));
            g.drawVerticalLine (roundToInt (mouse.x), p.r.getY(), p.r.getBottom());
            StringArray lines;
            for (auto& s : c->steps)
                if (t >= s.start && t < s.end)
                    lines.add (s.label + (s.moves ? "  (" + String (s.excessDb, 1) + " dB re the yardstick)" : String()));
            const auto i = (size_t) jlimit (0, (int) c->traceDb.size() - 1, (int) (t * sr / ParamNoiseCase::traceHop));
            if (! c->traceDb.empty()) lines.add (String (t, 3) + " s:  score " + String (jmax (-99.0f, c->traceDb[i]), 1) + " dB");
            Theme::drawTooltip (g, mouse, lines, getLocalBounds().toFloat());
        }
    }

    // ---- the output round the worst moment
    {
        g.setColour (Theme::ink);
        g.setFont (Theme::font (14.0f, true));
        SelectableText::drawText (g, "Output round " + String (c->worstSeconds, 2) + " s" + (c->worstStep.isNotEmpty() ? " (" + c->worstStep + ")" : String()),
                                  clipHeading.withTrimmedRight (220), Justification::centredLeft, true);
        if (c->clip.empty()) return;

        const auto p = clipPlot (*c);
        p.drawGrid (g, Theme::niceTicks (p.x0, p.x1, 8), Theme::niceTicks (p.y0, p.y1, 4), [] (double s) { return String (s, 2); },
                    [] (double v) { return String (v, std::abs (v) < 0.01 ? 4 : 2); }, "Time (s)", "Output");

        Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (p.r.toNearestInt());
        // right first, left over it; one line if they're the same
        const bool same = c->clip.size() < 2 || c->clip[0] == c->clip[1];
        for (size_t ch = same ? 0 : c->clip.size() - 1; ch < c->clip.size(); --ch)
        {
            const auto& x = c->clip[ch];
            const int width = (int) p.r.getWidth();
            g.setColour (Theme::series[ch == 0 ? 0 : 1].withAlpha (ch == 0 ? 0.9f : 0.75f));
            for (int px = 0; px < width; ++px)
            {
                const auto a = (size_t) jlimit (0, (int) x.size(), (int) ((double) px / width * (double) x.size()));
                const auto b = (size_t) jlimit ((int) a + 1, (int) x.size(), (int) ((double) (px + 1) / width * (double) x.size()));
                if (a >= x.size()) break;
                float lo = x[a], hi = x[a];
                for (size_t k = a; k < b; ++k) { lo = jmin (lo, x[k]); hi = jmax (hi, x[k]); }
                g.drawVerticalLine (roundToInt (p.r.getX()) + px, p.yPx (hi), jmax (p.yPx (hi) + 1.0f, p.yPx (lo)));
            }
        }
        g.setColour (Theme::verdictColour (c->verdict == Verdict::pass ? Verdict::info : c->verdict).withAlpha (0.9f));
        g.drawVerticalLine (roundToInt (p.xPx (c->worstSeconds)), p.r.getY(), p.r.getBottom());
        if (! same)
            Theme::drawLegend (g, p.r.reduced (8).withHeight (16), { { Theme::series[0], "Left" }, { Theme::series[1], "Right" } });
    }
}

void ParamNoiseView::mouseMove (const MouseEvent& e) { mouse = e.getEventRelativeTo (this).position; repaint(); }
void ParamNoiseView::mouseExit (const MouseEvent&)   { mouse = { -1, -1 }; repaint(); }

String ParamNoiseView::copyText() const
{
    return report != nullptr ? ReportText::paramNoiseText (*report) : String();
}

void ParamNoiseView::listen()
{
    const auto* c = selected();
    if (c == nullptr || report == nullptr) return;
    auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("TestRig clips");
    dir.createDirectory();
    const auto file = dir.getChildFile (File::createLegalFileName (report->plugin.name + " - " + c->name) + ".wav");
    if (ReportText::writeClip (*c, report->paramNoise.sampleRate, file))
        file.startAsProcess();
}

void ParamNoiseView::saveClip()
{
    const auto* c = selected();
    if (c == nullptr || report == nullptr) return;
    const auto name = File::createLegalFileName (report->plugin.name + " - " + report->testName() + " - " + c->name) + ".wav";
    chooser = std::make_unique<FileChooser> ("Save the clip", File::getSpecialLocation (File::userDocumentsDirectory).getChildFile (name), "*.wav");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                          [index = list.getSelectedRow(), r = report] (const FileChooser& fc)
    {
        auto file = fc.getResult();
        if (file == File() || r == nullptr || ! isPositiveAndBelow (index, (int) r->paramNoise.cases.size())) return;
        if (! file.hasFileExtension ("wav")) file = file.withFileExtension ("wav");
        ReportText::writeClip (r->paramNoise.cases[(size_t) index], r->paramNoise.sampleRate, file);
    });
}
