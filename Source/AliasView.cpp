#include "Views.h"
#include "ReportText.h"

using namespace juce;

namespace
{
    constexpr float floorDb = -120.0f;   // bottom of the spectrogram's colour scale
    constexpr int imageRows = 480;

    String noteLabel (int n) { return MidiMessage::getMidiNoteName (n, true, true, 4); }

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
}

AliasView::AliasView()
{
    rateLabel.setText ("Sample rate", dontSendNotification);
    rateLabel.setColour (Label::textColourId, Theme::inkDim);
    addAndMakeVisible (rateLabel);
    addAndMakeVisible (rateBox);
    rateBox.addListener (this);

    // which note (an effect: which input tone) the spectrum below shows
    noteBoxLabel.setText ("Note", dontSendNotification);
    noteBoxLabel.setColour (Label::textColourId, Theme::inkDim);
    noteBoxLabel.setJustificationType (Justification::centredRight);
    addAndMakeVisible (noteBoxLabel);
    noteBox.setTooltip ("The note whose spectrum is shown below. Left/right arrow keys, or a click on the graphs, change it too.");
    addAndMakeVisible (noteBox);
    noteBox.addListener (this);

    prevButton.setTooltip ("Previous note (left arrow)");
    nextButton.setTooltip ("Next note (right arrow)");
    worstButton.setTooltip ("Back to the note with the worst aliasing at this rate");
    prevButton.onClick  = [this] { selectNote (selectedNote - 1); };
    nextButton.onClick  = [this] { selectNote (selectedNote + 1); };
    worstButton.onClick = [this] { selectNote (worstNoteIndex()); };
    for (auto* b : { &prevButton, &nextButton, &worstButton })
    {
        b->setWantsKeyboardFocus (false);   // arrow keys stay with the view
        addAndMakeVisible (b);
    }

    for (auto* b : { &logFreq, &markHarmonics })
    {
        addAndMakeVisible (b);
        b->onClick = [this] { rebuildImage(); repaint(); };
    }
    markHarmonics.setToggleState (false, dontSendNotification);
    setWantsKeyboardFocus (true);
}

int AliasView::worstNoteIndex() const
{
    int worst = -1;
    if (auto* rt = rate())
    {
        float worstDbc = -1000;
        for (size_t i = 0; i < rt->notes.size(); ++i)
            if (! rt->notes[i].silent && rt->notes[i].worstSpurDbc > worstDbc) { worstDbc = rt->notes[i].worstSpurDbc; worst = (int) i; }
    }
    return worst;
}

void AliasView::fillNoteBox()
{
    noteBox.clear (dontSendNotification);
    auto* rt = rate();
    if (rt == nullptr) return;

    const int worst = worstNoteIndex();
    for (size_t i = 0; i < rt->notes.size(); ++i)
    {
        const auto& n = rt->notes[i];
        String text = noteLabel (n.note) + "  (" + Theme::formatHz (n.expectedF0) + ")";
        text << (n.silent ? String ("  silent") : n.belowFloor() ? String ("  below floor") : "  " + String (n.worstSpurDbc, 1) + " dBc");
        if ((int) i == worst) text << "  worst";
        noteBox.addItem (text, (int) i + 1);
    }
}

void AliasView::selectNote (int index)
{
    auto* rt = rate();
    if (rt == nullptr || rt->notes.empty()) return;
    index = jlimit (0, (int) rt->notes.size() - 1, index);

    noteBox.setSelectedItemIndex (index, dontSendNotification);
    prevButton.setEnabled (index > 0);
    nextButton.setEnabled (index < (int) rt->notes.size() - 1);
    if (index != selectedNote)
    {
        selectedNote = index;
        repaint();
    }
}

bool AliasView::keyPressed (const KeyPress& k)
{
    if (rate() == nullptr) return false;
    if (k == KeyPress::leftKey)  { selectNote (selectedNote - 1); return true; }
    if (k == KeyPress::rightKey) { selectNote (selectedNote + 1); return true; }
    return false;
}

void AliasView::setReport (std::shared_ptr<const TestReport> r)
{
    report = std::move (r);
    textSel.clear();
    rateBox.clear (dontSendNotification);

    if (report != nullptr)
        for (size_t i = 0; i < report->aliasing.rates.size(); ++i)
            rateBox.addItem (String (report->aliasing.rates[i].sampleRate / 1000.0, 1) + " kHz", (int) i + 1);

    rateIndex = 0;
    rateBox.setSelectedItemIndex (0, dontSendNotification);

    // start on the worst note, which is the one worth looking at
    noteBoxLabel.setText (report != nullptr && report->isEffect ? "Tone" : "Note", dontSendNotification);
    fillNoteBox();
    selectedNote = -1;
    selectNote (jmax (0, worstNoteIndex()));

    const bool has = rate() != nullptr && ! rate()->notes.empty();
    for (Component* c : { (Component*) &rateBox, (Component*) &logFreq, (Component*) &markHarmonics, (Component*) &rateLabel,
                          (Component*) &noteBoxLabel, (Component*) &noteBox, (Component*) &prevButton, (Component*) &nextButton,
                          (Component*) &worstButton })
        c->setVisible (has);

    rebuildImage();
    repaint();
}

void AliasView::comboBoxChanged (ComboBox* box)
{
    if (box == &noteBox)
    {
        selectNote (noteBox.getSelectedItemIndex());
        return;
    }

    // a new rate: the same MIDI note if it was tested there, otherwise the worst
    int midi = -1;
    if (auto* rt = rate(); rt != nullptr && isPositiveAndBelow (selectedNote, (int) rt->notes.size()))
        midi = rt->notes[(size_t) selectedNote].note;

    rateIndex = jmax (0, rateBox.getSelectedItemIndex());
    fillNoteBox();

    int index = worstNoteIndex();
    if (auto* rt = rate())
        for (size_t i = 0; i < rt->notes.size(); ++i)
            if (rt->notes[i].note == midi) { index = (int) i; break; }

    selectedNote = -1;
    selectNote (jmax (0, index));
    rebuildImage();
    repaint();
}

const AliasRate* AliasView::rate() const
{
    if (report == nullptr || report->aliasing.rates.empty())
        return nullptr;
    return &report->aliasing.rates[(size_t) jlimit (0, (int) report->aliasing.rates.size() - 1, rateIndex)];
}

double AliasView::maxFreq() const
{
    auto* r = rate();
    return r != nullptr ? r->sampleRate / 2.0 : 22050.0;
}

//==============================================================================
void AliasView::resized()
{
    auto r = getLocalBounds().reduced (16, 10);
    // Sample rate [box]   Note [box] < > Worst   Log frequency  Mark harmonics
    auto bar = r.removeFromTop (28);
    rateLabel.setBounds (bar.removeFromLeft (82));
    rateBox.setBounds (bar.removeFromLeft (100).reduced (0, 2));
    noteBoxLabel.setBounds (bar.removeFromLeft (52));
    bar.removeFromLeft (6);
    noteBox.setBounds (bar.removeFromLeft (250).reduced (0, 2));
    bar.removeFromLeft (4);
    prevButton.setBounds (bar.removeFromLeft (28).reduced (0, 2));
    nextButton.setBounds (bar.removeFromLeft (28).reduced (0, 2));
    bar.removeFromLeft (4);
    worstButton.setBounds (bar.removeFromLeft (58).reduced (0, 2));
    bar.removeFromLeft (20);
    logFreq.setBounds (bar.removeFromLeft (125));
    markHarmonics.setBounds (bar.removeFromLeft (145));

    r.removeFromTop (6);
    auto rf = r.toFloat();
    const float h = rf.getHeight();
    specArea = rf.removeFromTop (h * 0.40f);
    chartArea = rf.removeFromTop (h * 0.26f);
    spectrumArea = rf;

    rebuildImage();
}

Theme::PlotArea AliasView::spectrogramPlot() const
{
    Theme::PlotArea p;
    p.r = Theme::plotInset (specArea.withTrimmedTop (22));
    if (auto* rt = rate(); rt != nullptr && ! rt->notes.empty())
    {
        const double step = rt->notes.size() > 1 ? (rt->notes[1].note - rt->notes[0].note) : 1.0;
        p.x0 = rt->notes.front().note - step / 2;
        p.x1 = rt->notes.back().note + step / 2;
    }
    p.logY = logFreq.getToggleState();
    p.y0 = p.logY ? 20.0 : 0.0;
    p.y1 = maxFreq();
    return p;
}

Theme::PlotArea AliasView::chartPlot() const
{
    auto p = spectrogramPlot();
    p.r = Theme::plotInset (chartArea.withTrimmedTop (22)).withX (p.r.getX()).withWidth (p.r.getWidth());
    p.logY = false;
    p.y0 = -140.0;
    p.y1 = 0.0;
    return p;
}

Theme::PlotArea AliasView::spectrumPlot() const
{
    Theme::PlotArea p;
    p.r = Theme::plotInset (spectrumArea.withTrimmedTop (24));
    p.logX = logFreq.getToggleState();
    p.x0 = p.logX ? 20.0 : 0.0;
    p.x1 = maxFreq();
    p.y0 = -160.0;
    p.y1 = 5.0;
    return p;
}

int AliasView::noteIndexAtX (float x) const
{
    auto* rt = rate();
    if (rt == nullptr || rt->notes.empty()) return -1;
    const auto p = spectrogramPlot();
    if (x < p.r.getX() || x > p.r.getRight()) return -1;
    const double note = p.xAt (x);
    int best = -1; double dist = 1e9;
    for (size_t i = 0; i < rt->notes.size(); ++i)
        if (std::abs (rt->notes[i].note - note) < dist) { dist = std::abs (rt->notes[i].note - note); best = (int) i; }
    return best;
}

//==============================================================================
void AliasView::rebuildImage()
{
    auto* rt = rate();
    if (rt == nullptr || rt->notes.empty())
    {
        spectrogram = {};
        return;
    }

    const int cols = (int) rt->notes.size();
    spectrogram = Image (Image::RGB, cols, imageRows, false);
    const auto p = spectrogramPlot();
    const double bin = rt->binHz();
    Image::BitmapData px (spectrogram, Image::BitmapData::writeOnly);

    for (int c = 0; c < cols; ++c)
    {
        const auto& db = rt->notes[(size_t) c].spectrumDb;
        const int numBins = (int) db.size();

        for (int row = 0; row < imageRows; ++row)
        {
            // the frequency span this pixel row covers (row 0 is the top)
            const auto freqAt = [&] (double t) { return p.logY ? p.y0 * std::pow (p.y1 / p.y0, t) : p.y0 + t * (p.y1 - p.y0); };
            const double fHi = freqAt (1.0 - (double) row / imageRows);
            const double fLo = freqAt (1.0 - (double) (row + 1) / imageRows);
            const int b0 = jlimit (0, jmax (0, numBins - 1), (int) std::floor (fLo / bin));
            const int b1 = jlimit (0, jmax (0, numBins - 1), (int) std::ceil (fHi / bin));

            float v = -200.0f;
            for (int b = b0; b <= b1 && numBins > 0; ++b)
                v = jmax (v, db[(size_t) b]);   // max, so a one-bin spur still shows

            px.setPixelColour (c, row, Theme::ramp ((v - floorDb) / -floorDb));
        }
    }
}

//==============================================================================
void AliasView::paint (Graphics& g)
{
    SelectableText::Scope textScope (textSel, g);
    if (report == nullptr || report->aliasing.verdict == Verdict::notRun)
    {
        paintEmpty (g, report == nullptr ? "No results yet." : "The aliasing test wasn't run.");
        return;
    }

    g.fillAll (Theme::page);
    paintSpectrogram (g);
    paintChart (g);
    paintSpectrum (g);

    // tooltips last, over everything
    if (auto* rt = rate(); rt != nullptr && mouse.x >= 0)
    {
        const auto sp = spectrogramPlot();
        const auto cp = chartPlot();
        const auto fp = spectrumPlot();
        const int i = noteIndexAtX (mouse.x);

        if (sp.r.contains (mouse) && i >= 0)
        {
            const auto& n = rt->notes[(size_t) i];
            const double f = sp.yAt (mouse.y);
            const int b = jlimit (0, (int) n.spectrumDb.size() - 1, (int) std::round (f / rt->binHz()));
            StringArray lines { noteLabel (n.note) + "  (f0 " + Theme::formatHz (n.silent ? n.expectedF0 : n.measuredF0) + ")",
                                Theme::formatHz (f) + ":  " + (n.spectrumDb.empty() ? String() : String (n.spectrumDb[(size_t) b], 1) + " dB") };
            if (! n.silent)
            {
                const double h = f / n.measuredF0;
                lines.add (std::abs (h - std::round (h)) * n.measuredF0 < 3 * rt->binHz() && std::round (h) >= 1
                               ? "harmonic " + String ((int) std::round (h)) : String ("between harmonics"));
            }
            Theme::drawTooltip (g, mouse, lines, getLocalBounds().toFloat());
        }
        else if (cp.r.contains (mouse) && i >= 0)
        {
            StringArray lines { noteLabel (rt->notes[(size_t) i].note) + ": worst non-harmonic spur" };
            for (auto& r : report->aliasing.rates)
                if ((size_t) i < r.notes.size())
                {
                    auto& n = r.notes[(size_t) i];
                    lines.add (String (r.sampleRate / 1000.0, 1) + " kHz:  "
                               + (n.silent ? String ("silent") : n.belowFloor() ? n.spurText() : String (n.worstSpurDbc, 1) + " dBc at " + Theme::formatHz (n.worstSpurHz)));
                }
            Theme::drawTooltip (g, mouse, lines, getLocalBounds().toFloat());
        }
        else if (fp.r.contains (mouse) && selectedNote >= 0 && (size_t) selectedNote < rt->notes.size())
        {
            const auto& n = rt->notes[(size_t) selectedNote];
            const double f = fp.xAt (mouse.x);
            const int b = jlimit (0, (int) n.spectrumDb.size() - 1, (int) std::round (f / rt->binHz()));
            Theme::drawTooltip (g, mouse, { Theme::formatHz (f), String (n.spectrumDb[(size_t) b], 1) + " dB re. strongest" },
                                getLocalBounds().toFloat());
        }
    }
}

void AliasView::paintSpectrogram (Graphics& g)
{
    auto* rt = rate();
    sectionTitle (g, specArea.withHeight (20), "Sweep spectrogram",
                  String (report != nullptr && report->isEffect ? "each column is the output for one input sine." : "each column is one note's spectrum.") + " Harmonics fan upwards as the notes rise; aliases fold back and run the other way.");

    const auto p = spectrogramPlot();
    if (rt == nullptr) return;

    const int first = rt->notes.front().note, last = rt->notes.back().note;
    std::vector<double> xt;
    for (int n = (first + 11) / 12 * 12; n <= last; n += 12) xt.push_back (n);
    const auto yt = p.logY ? std::vector<double> { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 40000 }
                           : Theme::niceTicks (0, p.y1, 6);

    p.drawGrid (g, xt, yt, [] (double n) { return noteLabel ((int) n); },
                [] (double f) { return f >= 1000 ? String (roundToInt (f / 1000.0)) + "k" : String ((int) f); },
                report->isEffect ? "Input tone (at this note's pitch)" : "Note", "Frequency (Hz)");

    {
        Graphics::ScopedSaveState s (g);
        g.setImageResamplingQuality (Graphics::lowResamplingQuality);
        g.drawImage (spectrogram, p.r, RectanglePlacement::stretchToFit);
    }

    if (markHarmonics.getToggleState())
    {
        g.setColour (Theme::ink.withAlpha (0.35f));
        for (int h = 1; h <= 12; ++h)
        {
            Path path;
            bool started = false;
            for (auto& n : rt->notes)
            {
                const double f = h * (n.silent ? n.expectedF0 : n.measuredF0);
                if (f > p.y1 || f < p.y0) { started = false; continue; }
                const Point<float> pt (p.xPx (n.note), p.yPx (f));
                if (! started) { path.startNewSubPath (pt); started = true; } else path.lineTo (pt);
            }
            g.strokePath (path, PathStrokeType (1.0f));
        }
    }

    if (selectedNote >= 0 && (size_t) selectedNote < rt->notes.size())
    {
        const float colW = p.r.getWidth() / (float) rt->notes.size();
        const float x = p.xPx (rt->notes[(size_t) selectedNote].note);
        g.setColour (Theme::ink);
        g.drawRect (Rectangle<float> (x - colW / 2, p.r.getY(), colW, p.r.getHeight()).expanded (1, 0), 1.0f);
    }

    // colour scale
    auto key = Rectangle<float> (p.r.getRight() - 150, specArea.getY() + 4, 110, 10);
    for (int i = 0; i < (int) key.getWidth(); ++i)
    {
        g.setColour (Theme::ramp ((float) i / key.getWidth()));
        g.fillRect (key.getX() + i, key.getY(), 1.0f, key.getHeight());
    }
    g.setColour (Theme::inkDim);
    g.setFont (Theme::font (11.0f));
    SelectableText::drawText (g, String ((int) floorDb) + " dB", key.translated (-key.getWidth() - 4, 0).withHeight (10), Justification::centredRight);
    SelectableText::drawText (g, "0", key.translated (key.getWidth() + 4, 0).withWidth (20), Justification::centredLeft);
}

void AliasView::paintChart (Graphics& g)
{
    auto* rt = rate();
    auto titleRow = chartArea.withHeight (20);
    sectionTitle (g, titleRow, report->isEffect ? "Worst alias spur per input tone" : "Worst alias spur per note",
                  "dB below the strongest harmonic; higher is worse");

    const auto p = chartPlot();
    if (rt == nullptr) return;

    std::vector<double> xt;
    const int first = rt->notes.front().note, last = rt->notes.back().note;
    for (int n = (first + 11) / 12 * 12; n <= last; n += 12) xt.push_back (n);

    p.drawGrid (g, xt, { -140, -120, -100, -80, -60, -40, -20, 0 }, [] (double n) { return noteLabel ((int) n); },
                [] (double v) { return String ((int) v); }, "", "dBc");

    // thresholds: status colour + word
    const auto& s = report->settings;
    for (auto [level, colour, word] : { std::tuple<float, Colour, String> { s.aliasWarnDbc, Theme::warning, "warn" },
                                        std::tuple<float, Colour, String> { s.aliasFailDbc, Theme::critical, "fail" } })
    {
        const float y = p.yPx (level);
        Path dash;
        dash.startNewSubPath (p.r.getX(), y);
        dash.lineTo (p.r.getRight(), y);
        Path dashed;
        const float pattern[] { 5.0f, 4.0f };
        PathStrokeType (1.0f).createDashedStroke (dashed, dash, pattern, 2);
        g.setColour (colour.withAlpha (0.8f));
        g.fillPath (dashed);
        g.setFont (Theme::font (11.0f));
        g.setColour (Theme::inkDim);
        SelectableText::drawText (g, word + " " + String ((int) level), Rectangle<float> (p.r.getRight() - 70, y - 14, 66, 12), Justification::centredRight);
    }

    // one line per sample rate, in the settings' order
    std::vector<std::pair<Colour, String>> legend;
    for (size_t ri = 0; ri < report->aliasing.rates.size(); ++ri)
    {
        auto& r = report->aliasing.rates[ri];
        const auto colour = Theme::series[ri % 4];
        legend.push_back ({ colour, String (r.sampleRate / 1000.0, 1) + " kHz" });

        Path path;
        bool started = false;
        for (auto& n : r.notes)
        {
            if (n.silent) { started = false; continue; }
            const Point<float> pt (p.xPx (n.note), p.yPx (jlimit (-140.0f, 0.0f, n.worstSpurDbc)));
            if (! started) { path.startNewSubPath (pt); started = true; } else path.lineTo (pt);
        }
        g.setColour (colour);
        g.strokePath (path, PathStrokeType ((int) ri == rateIndex ? 2.5f : 1.5f, PathStrokeType::curved, PathStrokeType::rounded));
    }

    {
        // as wide as its entries (drawLegend's spacing), right-aligned
        g.setFont (Theme::font (12.0f));
        float w = -18.0f;
        for (auto& item : legend) w += 19.0f + GlyphArrangement::getStringWidth (g.getCurrentFont(), item.second) + 18.0f;
        Theme::drawLegend (g, titleRow.withTrimmedLeft (titleRow.getWidth() - w - 6.0f), legend);
    }

    if (selectedNote >= 0 && (size_t) selectedNote < rt->notes.size())
    {
        g.setColour (Theme::ink.withAlpha (0.5f));
        g.drawVerticalLine (roundToInt (p.xPx (rt->notes[(size_t) selectedNote].note)), p.r.getY(), p.r.getBottom());
    }
    if (mouse.x >= 0 && p.r.contains (mouse))
    {
        g.setColour (Theme::ink.withAlpha (0.25f));
        g.drawVerticalLine (roundToInt (mouse.x), p.r.getY(), p.r.getBottom());
    }
}

void AliasView::paintSpectrum (Graphics& g)
{
    auto* rt = rate();
    if (rt == nullptr || selectedNote < 0 || (size_t) selectedNote >= rt->notes.size())
        return;

    const auto& n = rt->notes[(size_t) selectedNote];
    auto titleRow = spectrumArea.withHeight (20);
    sectionTitle (g, titleRow, (report->isEffect ? "Output for a " + Theme::formatHz (n.expectedF0) + " input tone (" + noteLabel (n.note) + ")"
                                                 : "Spectrum of " + noteLabel (n.note)) + " at " + String (rt->sampleRate / 1000.0, 1) + " kHz",
                  n.silent ? String ("silent: not judged")
                           : "f0 " + Theme::formatHz (n.measuredF0) + ",  worst spur "
                             + (n.belowFloor() ? n.spurText() : String (n.worstSpurDbc, 1) + " dBc at " + Theme::formatHz (n.worstSpurHz))
                             + ",  all non-harmonic energy " + String (n.inharmonicDbc, 1) + " dBc.");

    const auto p = spectrumPlot();
    const auto xt = p.logX ? std::vector<double> { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 40000 }
                           : Theme::niceTicks (0, p.x1, 8);
    p.drawGrid (g, xt, { -160, -140, -120, -100, -80, -60, -40, -20, 0 },
                [] (double f) { return f >= 1000 ? String (f / 1000.0, f >= 10000 ? 0 : 1) + "k" : String ((int) f); },
                [] (double v) { return String ((int) v); }, "Frequency (Hz)", "dB");

    const double bin = rt->binHz();

    // harmonic positions: short ticks along the top, so the gaps between them read as "should be empty"
    if (! n.silent)
    {
        g.setColour (Theme::good);
        for (int h = 1; h * n.measuredF0 < p.x1; ++h)
        {
            const float x = p.xPx (h * n.measuredF0);
            if (x < p.r.getX()) continue;
            if (h > 1 && x - p.xPx ((h - 1) * n.measuredF0) < 3.0f) break;
            g.fillRect (x - 0.5f, p.r.getY(), 1.0f, 7.0f);
        }
    }

    // the spectrum: per pixel column, the max of the bins it covers
    Path path;
    const int w = (int) p.r.getWidth();
    for (int px = 0; px < w; ++px)
    {
        const double fa = p.xAt (p.r.getX() + px), fb = p.xAt (p.r.getX() + px + 1);
        const int b0 = jlimit (0, (int) n.spectrumDb.size() - 1, (int) std::floor (fa / bin));
        const int b1 = jlimit (0, (int) n.spectrumDb.size() - 1, (int) std::ceil (fb / bin));
        float v = -200;
        for (int b = b0; b <= b1; ++b) v = jmax (v, n.spectrumDb[(size_t) b]);
        const Point<float> pt (p.r.getX() + px, jlimit (p.r.getY(), p.r.getBottom(), p.yPx (v)));
        if (px == 0) path.startNewSubPath (pt); else path.lineTo (pt);
    }
    g.setColour (Theme::series[0]);
    g.strokePath (path, PathStrokeType (1.2f));

    // non-harmonic peaks, the three worst labelled
    std::vector<int> spurs (n.spurBins);
    std::sort (spurs.begin(), spurs.end(), [&] (int a, int b) { return n.spectrumDb[(size_t) a] > n.spectrumDb[(size_t) b]; });

    // only the worst 40 get a dot: a naive oscillator has hundreds
    if (spurs.size() > 40) spurs.resize (40);

    for (size_t i = spurs.size(); i-- > 0;)
    {
        const int b = spurs[i];
        const Point<float> pt (p.xPx (b * bin), p.yPx (n.spectrumDb[(size_t) b]));
        if (! p.r.contains (pt)) continue;
        g.setColour (Theme::surface);
        g.fillEllipse (Rectangle<float> (9, 9).withCentre (pt));
        g.setColour (Theme::critical);
        g.fillEllipse (Rectangle<float> (6, 6).withCentre (pt));
    }

    // labels for the three worst that don't collide
    std::vector<Rectangle<float>> used;
    g.setFont (Theme::font (11.5f));
    for (size_t i = 0, labelled = 0; i < spurs.size() && labelled < 3; ++i)
    {
        const int b = spurs[i];
        const Point<float> pt (p.xPx (b * bin), p.yPx (n.spectrumDb[(size_t) b]));
        const auto text = Theme::formatHz (b * bin) + "  " + String (n.spectrumDb[(size_t) b], 1) + " dBc";
        auto box = Rectangle<float> (pt.x + 7, pt.y - 18, GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 8, 15)
                       .constrainedWithin (p.r);
        bool clash = false;
        for (auto& u : used) clash = clash || u.intersects (box);
        if (clash) continue;
        used.push_back (box);
        g.setColour (Theme::surface.withAlpha (0.85f));
        g.fillRect (box);
        g.setColour (Theme::ink);
        SelectableText::drawText (g, text, box.withTrimmedLeft (4), Justification::centredLeft);
        ++labelled;
    }

    Theme::drawLegend (g, Rectangle<float> (p.r.getRight() - 360, p.r.getBottom() - 20, 360, 16),
                       { { Theme::series[0], "Spectrum" }, { Theme::good, "Harmonic" }, { Theme::critical, "Non-harmonic peak" } });
}

//==============================================================================
void AliasView::mouseMove (const MouseEvent& e)
{
    mouse = e.position;
    repaint();
}

void AliasView::mouseExit (const MouseEvent&)
{
    mouse = { -1, -1 };
    repaint();
}

void AliasView::mouseDown (const MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;   // the copy menu (MainComponent)
    grabKeyboardFocus();   // so the arrow keys step through the notes

    if (spectrogramPlot().r.contains (e.position) || chartPlot().r.contains (e.position))
        if (const int i = noteIndexAtX (e.position.x); i >= 0)
            selectNote (i);
}

String AliasView::copyText() const
{
    return report != nullptr ? ReportText::aliasingText (*report) : String();
}
