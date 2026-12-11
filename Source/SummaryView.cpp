#include "Views.h"

using namespace juce;

void ReportView::paintEmpty (Graphics& g, const String& what) const
{
    g.fillAll (Theme::page);
    g.setColour (Theme::inkDim);
    g.setFont (Theme::font (15.0f));
    g.drawFittedText (what, getLocalBounds().reduced (40), Justification::centred, 4);
}

//==============================================================================
SummaryView::SummaryView()
{
    setMouseCursor (MouseCursor::NormalCursor);
}

void SummaryView::setReport (std::shared_ptr<const TestReport> r)
{
    report = std::move (r);
    numCards = report != nullptr && report->isEffect ? 4 : 3;
    hover = -1;
    repaint();
}

void SummaryView::paint (Graphics& g)
{
    if (report == nullptr)
    {
        paintEmpty (g, "Pick an instrument or an effect on the left and press Run Tests.\n\n"
                       "Instruments are played with MIDI notes; effects are fed sine tones at the same pitches, then test signals. "
                       "Anything that isn't a harmonic of the note or tone counts against the aliasing test, so for an instrument "
                       "test a plain patch (one oscillator, filter open, no unison, chorus or noise), and for an effect turn off "
                       "modulation, noise and pitch-shifting.");
        return;
    }

    g.fillAll (Theme::page);
    auto r = getLocalBounds().toFloat().reduced (24, 20);

    // Header
    g.setColour (Theme::ink);
    g.setFont (Theme::font (24.0f, true));
    g.drawText (report->plugin.name, r.removeFromTop (32), Justification::centredLeft);

    g.setColour (Theme::inkDim);
    g.setFont (Theme::font (13.5f));
    String sub = String (report->isEffect ? "Effect" : "Instrument") + "  -  " + report->plugin.manufacturerName + "  -  " + report->plugin.pluginFormatName + " " + report->plugin.version
               + "  -  " + report->started.toString (true, true) + "  -  " + String (report->secondsTaken, 1) + " s";
    if (report->cancelled) sub << "  -  STOPPED before the end: results are partial";
    g.drawText (sub, r.removeFromTop (20), Justification::centredLeft);
    g.drawText (report->plugin.fileOrIdentifier, r.removeFromTop (18), Justification::centredLeft);

    settingsLine = {};
    if (report->error.isEmpty() && ! report->pluginSettings.params.empty())
    {
        // the settings the tests ran with; opens the Settings tab
        const auto& ps = report->pluginSettings;
        const int changed = ps.numChanged();
        String line = "Settings: " + (changed == 0 ? String ("all ") + String ((int) ps.params.size()) + " parameters at default"
                                                   : String (changed) + " changed from default (" + ps.changedList (4) + ")");
        if (ps.program.isNotEmpty()) line << "  -  program \"" << ps.program << "\"";
        line << "   >";
        auto row = r.removeFromTop (24).withTrimmedTop (4);
        g.setFont (Theme::font (13.5f, changed > 0));
        g.setColour (hover == 99 ? Theme::ink : Theme::series[0]);
        const float textW = jmin (row.getWidth(), GlyphArrangement::getStringWidth (g.getCurrentFont(), line) + 4.0f);
        settingsLine = row.withWidth (textW);
        g.drawText (line, row, Justification::centredLeft, true);
    }

    r.removeFromTop (14);
    auto overallRow = r.removeFromTop (40);
    g.setColour (Theme::ink);
    g.setFont (Theme::font (16.0f, true));
    g.drawText ("Overall", overallRow.removeFromLeft (80), Justification::centredLeft);
    Theme::drawBadge (g, overallRow.removeFromLeft (120).reduced (0, 4), report->overall(), 15.0f);

    if (report->stateNotRestored.size() > 0)
    {
        // a note about the plug-in, not a verdict: it doesn't change Overall
        auto note = overallRow.withTrimmedLeft (20.0f);
        g.setColour (Theme::warning);
        g.fillRect (note.removeFromLeft (4.0f).reduced (0, 2));
        g.setColour (Theme::ink);
        g.setFont (Theme::font (13.5f));
        g.drawFittedText ("Note: " + report->stateNote(), note.withTrimmedLeft (10.0f).toNearestInt(), Justification::centredLeft, 2, 0.9f);
    }

    if (report->error.isNotEmpty())
    {
        g.setColour (Theme::critical);
        g.drawFittedText (report->error, r.removeFromTop (60).toNearestInt(), Justification::topLeft, 3);
        return;
    }

    r.removeFromTop (18);

    // Three cards, four for an effect
    struct Card { String title, question; Verdict v; String summary; StringArray lines; };
    Card c[4];
    numCards = report->isEffect ? 4 : 3;

    c[0] = { "Aliasing", report->isEffect ? "Does the effect add energy that isn't a harmonic of the input tone?"
                                          : "Does the instrument make energy that isn't a harmonic of the note?", report->aliasing.verdict, report->aliasing.summary, {} };
    for (size_t i = 0; i < report->aliasing.rates.size(); ++i)
    {
        auto& rate = report->aliasing.rates[i];
        const AliasNote* w = nullptr;
        for (auto& n : rate.notes) if (! n.silent && (w == nullptr || n.worstSpurDbc > w->worstSpurDbc)) w = &n;
        c[0].lines.add (String (rate.sampleRate / 1000.0, 1) + " kHz:  "
                        + (w == nullptr ? String ("silent")
                           : w->belowFloor() ? "below the " + String (roundToInt (w->floorDbc + 6.0f)) + " dBc floor"
                                             : "worst " + String (w->worstSpurDbc, 1) + " dBc on " + MidiMessage::getMidiNoteName (w->note, true, true, 4)));
    }

    c[1] = { "Denormals", report->isEffect ? "Does it slow down, or leave tiny values behind, once the input stops?"
                                                : "Does it slow down, or leave tiny values behind, once a note dies away?", report->denormals.verdict, report->denormals.summary, {} };
    if (report->denormals.verdict != Verdict::notRun)
    {
        auto& d = report->denormals;
        c[1].lines.add ("Tail block, FTZ off/on:  " + String (roundToInt (d.tailMicros)) + " / " + String (roundToInt (d.tailMicrosFTZ)) + " us");
        c[1].lines.add ("Denormal samples in output:  " + String (d.subnormalOutputSamples));
        c[1].lines.add (d.silentAfterSeconds >= 0 ? "Silent " + String (d.silentAfterSeconds - d.noteOffSeconds, 2) + " s after note-off"
                                                  : String ("Never reaches exact silence"));
    }

    c[2] = { "NaN / Inf", "Does any output sample ever stop being a number?", report->nan.verdict, report->nan.summary, {} };
    if (report->nan.verdict != Verdict::notRun)
    {
        int f = 0, w = 0, p = 0;
        for (auto& k : report->nan.cases) { if (k.verdict == Verdict::fail) ++f; else if (k.verdict == Verdict::warn) ++w; else ++p; }
        c[2].lines.add (String (p) + " cases clean,  " + String (w) + " blew up,  " + String (f) + " NaN/Inf");
        c[2].lines.add (String ((double) report->nan.samplesChecked / 1.0e6, 1) + " million samples checked");
    }

    if (report->isEffect)
    {
        auto& rs = report->response;
        c[3] = { "Response", "Which frequencies does it boost, cut or shift in phase?", rs.verdict, rs.summary, {} };
        for (auto& rr : rs.rates)
        {
            if (rr.peakOffset.empty()) continue;
            c[3].lines.add (String (rr.sampleRate / 1000.0, 1) + " kHz:  latency " + String (rr.reportedLatency)
                            + (rr.peakOffset[0] == 0 ? String (", lines up")
                                                     : ", peak " + String (rr.peakOffset[0] > 0 ? "+" : "") + String (rr.peakOffset[0])));
        }
    }

    const float gap = 16.0f;
    const float w = (r.getWidth() - (float) (numCards - 1) * gap) / (float) numCards;
    const float h = jmin (320.0f, r.getHeight());

    for (int i = 0; i < numCards; ++i)
    {
        auto card = Rectangle<float> (r.getX() + i * (w + gap), r.getY(), w, h);
        cards[i] = card;

        g.setColour (hover == i ? Theme::raised : Theme::surface);
        g.fillRoundedRectangle (card, 6.0f);
        g.setColour (Theme::verdictColour (c[i].v));
        g.fillRoundedRectangle (card.removeFromTop (4.0f), 2.0f);

        auto in = card.reduced (16, 12);
        auto top = in.removeFromTop (30);
        g.setColour (Theme::ink);
        g.setFont (Theme::font (19.0f, true));
        g.drawText (c[i].title, top, Justification::centredLeft);
        Theme::drawBadge (g, top.removeFromRight (92).reduced (0, 3), c[i].v);

        g.setColour (Theme::inkDim);
        g.setFont (Theme::font (12.5f));
        g.drawFittedText (c[i].question, in.removeFromTop (34).toNearestInt(), Justification::topLeft, 2, 1.0f);

        g.setColour (Theme::ink);
        g.setFont (Theme::font (14.0f));
        g.drawFittedText (c[i].v == Verdict::notRun ? String ("Not run.") : c[i].summary,
                          in.removeFromTop (110).toNearestInt(), Justification::topLeft, 6, 1.0f);

        g.setFont (Theme::mono (numCards > 3 ? 11.5f : 12.5f));
        g.setColour (Theme::inkDim);
        for (auto& l : c[i].lines)
            g.drawFittedText (l, in.removeFromTop (18).toNearestInt(), Justification::centredLeft, 1, 0.75f);

        g.setFont (Theme::font (12.0f));
        g.setColour (Theme::series[0]);
        g.drawText ("See the graphs  >", card.reduced (16, 10).removeFromBottom (18), Justification::centredRight);
    }
}

void SummaryView::mouseMove (const MouseEvent& e)
{
    int h = -1;
    for (int i = 0; i < numCards; ++i) if (cards[i].contains (e.position)) h = i;
    if (settingsLine.contains (e.position)) h = 99;
    if (h != hover) { hover = h; repaint(); }
    setMouseCursor (hover >= 0 ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor);
}

void SummaryView::mouseUp (const MouseEvent& e)
{
    for (int i = 0; i < numCards; ++i)
        if (cards[i].contains (e.position) && onOpenTab)
            onOpenTab (i + 1);
    if (settingsLine.contains (e.position) && onOpenTab)
        onOpenTab (5);
}
