#include "Views.h"
#include "DistortionAnalysis.h"
#include "ReportText.h"

using namespace juce;

ReportView::TextSpot ReportView::textAt (Point<int> p) const
{
    for (auto& a : textAreas)
        if (a.r.contains (p.toFloat()))
            return { a.label, a.text };
    return {};
}

void ReportView::paintEmpty (Graphics& g, const String& what) const
{
    g.fillAll (Theme::page);
    g.setColour (Theme::inkDim);
    g.setFont (Theme::font (15.0f));
    SelectableText::drawFittedText (g, what, getLocalBounds().reduced (40), Justification::centred, 4);
}

//==============================================================================
/** The page itself, inside a Viewport so that a short window scrolls rather
    than cutting the cards off. paintOrMeasure() lays everything out for a given
    width: with no Graphics it only returns the height the page needs.

    The cards go four (or three) across while each gets at least minCardWidth,
    otherwise two across; their text wraps instead of being cut short, and a
    card grows (with the rest of its row) to fit it. At the Mac's usual window
    size nothing wraps and every card is the old 320 px. */
class SummaryView::Content final : public Component,
                                   public TooltipClient
{
public:
    explicit Content (SummaryView& o) : owner (o)
    {
        // a card opens its tab on a click (a drag selects its text instead);
        // its "See the graphs" and the settings line are links
        sel.isLink = [this] (Point<float> p)
        {
            if (settingsLine.contains (p)) return true;
            for (int i = 0; i < numCards; ++i) if (footers[i].contains (p)) return true;
            return false;
        };
        sel.isClickable = [this] (Point<float> p)
        {
            for (int i = 0; i < numCards; ++i) if (cards[i].contains (p)) return true;
            return false;
        };
    }

    int layoutHeight (int width) { return (int) std::ceil (paintOrMeasure (nullptr, (float) width)); }

    void paint (Graphics& g) override
    {
        SelectableText::Scope scope (sel, g);
        paintOrMeasure (&g, (float) getWidth());
    }

    SelectableText sel { *this };

    void mouseMove (const MouseEvent& e) override
    {
        int h = -1;
        for (int i = 0; i < numCards; ++i) if (cards[i].contains (e.position)) h = i;
        if (settingsLine.contains (e.position)) h = 99;
        if (h != hover) { hover = h; repaint(); }
    }

    void mouseExit (const MouseEvent&) override
    {
        if (hover != -1) { hover = -1; repaint(); }
    }

    void mouseUp (const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) return;   // the copy menu (MainComponent)
        if (e.mouseWasDraggedSinceMouseDown()) return;   // that selected text
        for (int i = 0; i < numCards; ++i)
            if (cards[i].contains (e.position) && owner.onOpenTab)
                owner.onOpenTab (cardTab[i]);
        if (settingsLine.contains (e.position) && owner.onOpenTab)
            owner.onOpenTab (7);
    }

    /** The whole card, uncut, wherever the mouse is over one. */
    String getTooltip() override
    {
        const auto p = getMouseXYRelative().toFloat();
        for (int i = 0; i < numCards; ++i)
            if (cards[i].contains (p))
                return tips[i];
        if (settingsLine.contains (p))
            return settingsTip;
        return {};
    }

    void reset() { hover = -1; numCards = 0; for (auto& c : cards) c = {}; for (auto& f : footers) f = {}; settingsLine = {}; spots.clear(); sel.clear(); }

    /** The card or line under p, for the right-click menu */
    ReportView::TextSpot spotAt (Point<float> p) const
    {
        for (int i = 0; i < numCards; ++i)
            if (cards[i].contains (p))
                return { "Copy card text", tips[i] };
        for (auto& sp : spots)
            if (sp.r.contains (p))
                return { "Copy line", sp.text };
        return {};
    }

    static constexpr float minCardWidth = 220.0f;   // the Mac's 1360 px window gives 231

private:
    SummaryView& owner;
    static constexpr int maxCards = 6;
    Rectangle<float> cards[maxCards], footers[maxCards];   // footers: the "See the graphs" links
    int cardTab[maxCards] {};         // the results tab each card opens
    Rectangle<float> settingsLine;
    String tips[maxCards], settingsTip;
    struct Spot { Rectangle<float> r; String text; };
    std::vector<Spot> spots;   // the header's lines, as drawn
    void spot (bool measuring, Rectangle<float> r, const String& text) { if (! measuring) spots.push_back ({ r, text }); }
    int numCards = 0;
    int hover = -1;
    bool compact = false;   // two across: the cards are wide, so drop the tall fixed blocks and fit the text

    float summaryMin() const { return compact ? 56.0f : summaryMinH; }

    struct Card { String title, question; Verdict v; String summary; StringArray lines; int tab = 0; };

    static TextLayout wrapped (const String& text, const Font& f, Colour colour, float width)
    {
        AttributedString as;
        as.setJustification (Justification::topLeft);
        as.setWordWrap (AttributedString::byWord);
        as.append (text, f, colour);
        TextLayout tl;
        tl.createLayout (as, jmax (1.0f, width));
        return tl;
    }

    static float textHeight (const String& text, const Font& f, float width)
    {
        return wrapped (text, f, Colours::black, width).getHeight();
    }

    // Card metrics: the old fixed sizes are the minimums
    static constexpr float titleH = 30.0f, badgeW = 92.0f, badgeRowH = 28.0f,
                           questionMinH = 34.0f, summaryMinH = 110.0f, lineMinH = 18.0f,
                           cardMinH = 320.0f, padX = 16.0f, padTop = 12.0f, footerH = 18.0f, footerPad = 10.0f;

    static Font titleFont()            { return Theme::font (19.0f, true); }
    static Font questionFont()         { return Theme::font (12.5f); }
    static Font summaryFont()          { return Theme::font (14.0f); }
    static Font lineFont (int cards)   { return Theme::mono (cards > 3 ? 11.5f : 12.5f); }

    static bool badgeOnOwnRow (const Card& c, float innerW)
    {
        return GlyphArrangement::getStringWidth (titleFont(), c.title) + 10.0f + badgeW > innerW;
    }

    /** A detail line that fits on one row when squeezed no narrower than
        lineMinScale is drawn that way, as it always was; a longer one wraps. */
    static constexpr float lineMinScale = 0.75f;
    bool lineFitsSqueezed (const String& l, float innerW) const
    {
        return GlyphArrangement::getStringWidth (lineFont (numCards), l) * lineMinScale <= innerW;
    }

    static String summaryText (const Card& c) { return c.v == Verdict::notRun ? String ("Not run.") : c.summary; }

    float cardHeight (const Card& c, float cardW) const
    {
        const float innerW = cardW - 2 * padX;
        float h = 4.0f + padTop + titleH + (badgeOnOwnRow (c, innerW) ? badgeRowH : 0.0f);
        h += jmax (questionMinH, textHeight (c.question, questionFont(), innerW) + 4.0f);
        h += jmax (summaryMin(), textHeight (summaryText (c), summaryFont(), innerW) + 6.0f);
        for (auto& l : c.lines)
            h += lineFitsSqueezed (l, innerW) ? lineMinH
                                              : jmax (lineMinH, textHeight (l, lineFont (numCards), innerW) + 2.0f);
        h += 8.0f + footerH + footerPad;
        return compact ? h : jmax (cardMinH, h);
    }

    void drawCard (Graphics& g, int i, const Card& c, Rectangle<float> card) const
    {
        g.setColour (hover == i ? Theme::raised : Theme::surface);
        g.fillRoundedRectangle (card, 6.0f);
        g.setColour (Theme::verdictColour (c.v));
        g.fillRoundedRectangle (card.removeFromTop (4.0f), 2.0f);

        auto in = card.reduced (padX, padTop);
        const float innerW = in.getWidth();
        auto top = in.removeFromTop (titleH);
        g.setColour (Theme::ink);
        g.setFont (titleFont());
        SelectableText::drawText (g, c.title, top, Justification::centredLeft, true);
        if (badgeOnOwnRow (c, innerW))
        {
            // too narrow for both on one line: the badge goes under the title
            auto badgeRow = in.removeFromTop (badgeRowH);
            Theme::drawBadge (g, badgeRow.removeFromLeft (jmin (badgeW, innerW)).reduced (0, 3).translated (0, -2), c.v);
        }
        else
        {
            Theme::drawBadge (g, top.removeFromRight (badgeW).reduced (0, 3), c.v);
        }

        auto draw = [&] (const String& text, const Font& f, Colour colour, float minH, float pad)
        {
            auto tl = wrapped (text, f, colour, innerW);
            auto area = in.removeFromTop (jmax (minH, tl.getHeight() + pad));
            SelectableText::drawLines (g, tl, text, f, colour, area.withHeight (tl.getHeight()));
            return area;
        };

        draw (c.question, questionFont(), Theme::inkDim, questionMinH, 4.0f);
        draw (summaryText (c), summaryFont(), Theme::ink, summaryMin(), 6.0f);
        for (auto& l : c.lines)
        {
            if (lineFitsSqueezed (l, innerW))
            {
                // as before: one line, squeezed a little if need be
                g.setFont (lineFont (numCards));
                g.setColour (Theme::inkDim);
                SelectableText::drawFittedText (g, l, in.removeFromTop (lineMinH).toNearestInt(), Justification::centredLeft, 1, lineMinScale);
            }
            else
            {
                auto tl = wrapped (l, lineFont (numCards), Theme::inkDim, innerW);
                auto area = in.removeFromTop (jmax (lineMinH, tl.getHeight() + 2.0f));
                SelectableText::drawLines (g, tl, l, lineFont (numCards), Theme::inkDim, area.withSizeKeepingCentre (innerW, tl.getHeight()));
            }
        }

        g.setFont (Theme::font (12.0f));
        g.setColour (Theme::series[0]);
        SelectableText::drawText (g, "See the graphs  >", card.reduced (padX, footerPad).removeFromBottom (footerH), Justification::centredRight);
    }

    float paintOrMeasure (Graphics* gp, float width)
    {
        const auto& rp = owner.report;
        if (rp == nullptr) return 0.0f;

        // Measuring needs no drawing: paint into an image that is never used
        Image scratch;
        std::unique_ptr<Graphics> scratchG;
        if (gp == nullptr)
        {
            scratch = Image (Image::ARGB, 1, 1, false);
            scratchG = std::make_unique<Graphics> (scratch);
            gp = scratchG.get();
        }
        else
        {
            settingsLine = {};
            spots.clear();
        }
        auto& g = *gp;
        const bool measuring = scratchG != nullptr;

    auto r = Rectangle<float> (0, 0, width, 100000.0f).reduced (24, 20);

    // Header
    g.setColour (Theme::ink);
    g.setFont (Theme::font (24.0f, true));
    spot (measuring, r.withHeight (32), rp->plugin.name);
    SelectableText::drawText (g, rp->plugin.name, r.removeFromTop (32), Justification::centredLeft);

    g.setColour (Theme::inkDim);
    g.setFont (Theme::font (13.5f));
    String sub = String (rp->extInput.used ? "Instrument, tested as an effect" : rp->isEffect ? "Effect" : "Instrument") + "  -  " + rp->plugin.manufacturerName + "  -  " + rp->plugin.pluginFormatName + " " + rp->plugin.version
               + "  -  " + rp->started.toString (true, true) + "  -  " + String (rp->secondsTaken, 1) + " s";
    if (rp->cancelled) sub << "  -  STOPPED before the end: results are partial";
    spot (measuring, r.withHeight (20), sub);
    SelectableText::drawText (g, sub, r.removeFromTop (20), Justification::centredLeft);
    spot (measuring, r.withHeight (18), rp->plugin.fileOrIdentifier);
    SelectableText::drawText (g, rp->plugin.fileOrIdentifier, r.removeFromTop (18), Justification::centredLeft);
    if (! rp->machine.isEmpty())
    {
        const auto on = "Tested on " + rp->machine.describe();
        spot (measuring, r.withHeight (18), on);
        SelectableText::drawFittedText (g, on, r.removeFromTop (18).toNearestInt(), Justification::centredLeft, 1, 0.7f);
    }

    if (rp->extInput.used)
    {
        // an instrument tested as an effect: through which input, and whether it got through
        const auto& e = rp->extInput;
        r.removeFromTop (6);
        auto block = r.removeFromTop (e.profileLabel.isNotEmpty() ? 94.0f : 58.0f);
        spot (measuring, block, ReportText::extInputText (*rp).trim());
        g.setColour (e.verdict == Verdict::fail ? Theme::critical : e.verdict == Verdict::warn ? Theme::warning : Theme::series[2]);
        g.fillRect (block.removeFromLeft (4.0f));
        block.removeFromLeft (10.0f);
        g.setColour (Theme::ink);
        g.setFont (Theme::font (13.5f, true));
        SelectableText::drawFittedText (g, "Instrument tested as an effect through " + e.describe() + ".",
                          block.removeFromTop (20).toNearestInt(), Justification::centredLeft, 1, 0.8f);
        g.setFont (Theme::font (13.0f));
        g.setColour (Theme::inkDim);
        if (rp->error.isEmpty())
            SelectableText::drawFittedText (g, e.summary, block.removeFromTop (36).toNearestInt(), Justification::topLeft, 2, 0.85f);
        else
            block.removeFromTop (36);
        if (e.profileLabel.isNotEmpty())
        {
            g.setColour (Theme::warning);
            SelectableText::drawFittedText (g, "Set for the run only, then put back: " + e.profileLabel + " (" + e.profileChanges.joinIntoString ("; ") + ").",
                              block.removeFromTop (36).toNearestInt(), Justification::topLeft, 2, 0.85f);
        }
    }

    if (rp->error.isEmpty() && ! rp->pluginSettings.params.empty())
    {
        // the settings the tests ran with; opens the Settings tab
        const auto& ps = rp->pluginSettings;
        const int changed = ps.numChanged();
        String line = "Settings: " + (changed == 0 ? String ("all ") + String ((int) ps.params.size()) + " parameters at default"
                                                   : String (changed) + " changed from default (" + ps.changedList (4) + ")");
        if (ps.program.isNotEmpty()) line << "  -  program \"" << ps.program << "\"";
        line << "   >";
        auto row = r.removeFromTop (24).withTrimmedTop (4);
        g.setFont (Theme::font (13.5f, changed > 0));
        g.setColour (hover == 99 ? Theme::ink : Theme::series[0]);
        const float textW = jmin (row.getWidth(), GlyphArrangement::getStringWidth (g.getCurrentFont(), line) + 4.0f);
        if (! measuring) { settingsLine = row.withWidth (textW); settingsTip = line.dropLastCharacters (4); }
        spot (measuring, row, line.dropLastCharacters (4));
        SelectableText::drawText (g, line, row, Justification::centredLeft, true);
    }

    r.removeFromTop (14);
    auto overallRow = r.removeFromTop (40);
    spot (measuring, overallRow.withWidth (200), "Overall: " + verdictName (rp->overall()));
    g.setColour (Theme::ink);
    g.setFont (Theme::font (16.0f, true));
    SelectableText::drawText (g, "Overall", overallRow.removeFromLeft (80), Justification::centredLeft);
    Theme::drawBadge (g, overallRow.removeFromLeft (120).reduced (0, 4), rp->overall(), 15.0f);

    if (rp->stateNotRestored.size() > 0)
    {
        // a note about the plug-in, not a verdict: it doesn't change Overall
        auto note = overallRow.withTrimmedLeft (20.0f);
        spot (measuring, note, "Note: " + rp->stateNote());
        g.setColour (Theme::warning);
        g.fillRect (note.removeFromLeft (4.0f).reduced (0, 2));
        g.setColour (Theme::ink);
        g.setFont (Theme::font (13.5f));
        SelectableText::drawFittedText (g, "Note: " + rp->stateNote(), note.withTrimmedLeft (10.0f).toNearestInt(), Justification::centredLeft, 2, 0.9f);
    }

    if (rp->error.isNotEmpty())
    {
        g.setColour (Theme::critical);
        spot (measuring, r.withHeight (60), rp->error);
        SelectableText::drawFittedText (g, rp->error, r.removeFromTop (60).toNearestInt(), Justification::topLeft, 3);
        return r.getY() + 20.0f;
    }

    r.removeFromTop (18);

    // Aliasing, Denormals, NaN/Inf, Response (effects) and Distortion
    Card c[maxCards];
    numCards = 0;

    c[0] = { "Aliasing", rp->isEffect ? "Does the effect add energy that isn't a harmonic of the input tone?"
                                          : "Does the instrument make energy that isn't a harmonic of the note?", rp->aliasing.verdict, rp->aliasing.summary, {} };
    for (size_t i = 0; i < rp->aliasing.rates.size(); ++i)
    {
        auto& rate = rp->aliasing.rates[i];
        const AliasNote* w = nullptr;
        for (auto& n : rate.notes) if (! n.silent && (w == nullptr || n.worstSpurDbc > w->worstSpurDbc)) w = &n;
        c[0].lines.add (String (rate.sampleRate / 1000.0, 1) + " kHz:  "
                        + (w == nullptr ? String ("silent")
                           : w->belowFloor() ? "below the " + String (roundToInt (w->floorDbc + 6.0f)) + " dBc floor"
                                             : "worst " + String (w->worstSpurDbc, 1) + " dBc on " + MidiMessage::getMidiNoteName (w->note, true, true, 4)));
    }

    c[1] = { "Denormals", rp->isEffect ? "Does it slow down, or leave tiny values behind, once the input stops?"
                                                : "Does it slow down, or leave tiny values behind, once a note dies away?", rp->denormals.verdict, rp->denormals.summary, {} };
    if (rp->denormals.verdict != Verdict::notRun)
    {
        auto& d = rp->denormals;
        c[1].lines.add ("Tail block, FTZ off/on:  " + String (roundToInt (d.tailMicros)) + " / " + String (roundToInt (d.tailMicrosFTZ)) + " us");
        c[1].lines.add ("Denormal samples in output:  " + String (d.subnormalOutputSamples));
        c[1].lines.add (d.silentAfterSeconds >= 0 ? "Silent " + String (d.silentAfterSeconds - d.noteOffSeconds, 2) + " s after note-off"
                                                  : String ("Never reaches exact silence"));
    }

    c[2] = { "NaN / Inf", "Does any output sample ever stop being a number?", rp->nan.verdict, rp->nan.summary, {} };
    if (rp->nan.verdict != Verdict::notRun)
    {
        int f = 0, w = 0, p = 0;
        for (auto& k : rp->nan.cases) { if (k.verdict == Verdict::fail) ++f; else if (k.verdict == Verdict::warn) ++w; else ++p; }
        c[2].lines.add (String (p) + " cases clean,  " + String (w) + " blew up,  " + String (f) + " NaN/Inf");
        c[2].lines.add (String ((double) rp->nan.samplesChecked / 1.0e6, 1) + " million samples checked");
    }

    if (rp->isEffect)
    {
        auto& rs = rp->response;
        c[3] = { "Response", "Which frequencies does it boost, cut or shift in phase?", rs.verdict, rs.summary, {} };
        for (auto& rr : rs.rates)
        {
            if (rr.peakOffset.empty()) continue;
            c[3].lines.add (String (rr.sampleRate / 1000.0, 1) + " kHz:  latency " + String (rr.reportedLatency)
                            + (rr.peakOffset[0] == 0 ? String (", lines up")
                                                     : ", peak " + String (rr.peakOffset[0] > 0 ? "+" : "") + String (rr.peakOffset[0])));
        }
    }

    {
        auto& dt = rp->distortion;
        c[4] = { "Distortion", rp->isEffect ? "How much harmonic distortion does it add to a pure tone?"
                                            : "How rich in harmonics is the note it plays? Information, not pass/fail.",
                 dt.verdict, dt.summary, {} };
        for (auto& dr : dt.rates)
        {
            if (dr.silent) { c[4].lines.add (String (dr.sampleRate / 1000.0, 1) + " kHz:  silent"); continue; }
            c[4].lines.add (String (dr.sampleRate / 1000.0, 1) + " kHz:  THD " + DistortionAnalysis::percentText (dr.thdPercent)
                            + " (" + String (dr.thdDb, 1) + " dB)");
        }
        if (! dt.rates.empty() && ! dt.rates[0].silent)
        {
            String hs;
            for (auto& h : dt.rates[0].harmonics)
                if (h.h <= 4 && ! h.aboveNyquist) hs << (hs.isEmpty() ? "" : "  ") << "H" << h.h << " " << (h.atFloor ? "<" : "") << String (h.dbc, 1);
            c[4].lines.add (hs + " dB");
        }
    }

    {
        auto& pn = rp->paramNoise;
        c[5] = { "Parameter noise", "Does moving a parameter click or make zipper noise?", pn.verdict, pn.summary, {} };
        int f = 0, w = 0;
        for (auto& k : pn.cases) { if (k.verdict == Verdict::fail) ++f; else if (k.verdict == Verdict::warn) ++w; }
        if (pn.verdict != Verdict::notRun)
        {
            c[5].lines.add (String ((int) pn.cases.size()) + " moved:  " + String (f) + " click" + (f == 1 ? "" : "s") + ",  " + String (w) + " borderline");
            if (! pn.cases.empty() && (f + w) > 0)
                c[5].lines.add ("Worst: " + pn.cases.front().name);
        }
    }

    // the cards shown, in order, and the tab each opens
    {
        Card shown[maxCards];
        const int tabOf[] { 1, 2, 3, 4, 5, 6 };
        const bool paramNoiseOnly = rp->settings.runParamNoise;   // a run of its own
        for (int i = 0; i < maxCards; ++i)
        {
            if (paramNoiseOnly != (i == 5)) continue;
            if (i == 3 && ! rp->isEffect) continue;
            shown[numCards] = c[i];
            shown[numCards].tab = tabOf[i];
            ++numCards;
        }
        for (int i = 0; i < numCards; ++i) { c[i] = shown[i]; if (! measuring) cardTab[i] = c[i].tab; }
    }

    // All across while each card gets minCardWidth, else three, else two
    const float gap = 16.0f;
    const auto fits = [&] (int n) { return (r.getWidth() - (float) (n - 1) * gap) / (float) n >= minCardWidth; };
    int cols = numCards;
    if (! fits (cols))
        cols = numCards > 3 && fits (3) ? 3 : 2;
    compact = cols < numCards;
    const float w = (r.getWidth() - (float) (cols - 1) * gap) / (float) cols;

    float y = r.getY();
    for (int row = 0; row * cols < numCards; ++row)
    {
        const int first = row * cols, last = jmin (numCards, first + cols);
        float h = 0.0f;
        for (int i = first; i < last; ++i) h = jmax (h, cardHeight (c[i], w));

        for (int i = first; i < last; ++i)
        {
            auto card = Rectangle<float> (r.getX() + (float) (i - first) * (w + gap), y, w, h);
            if (! measuring)
            {
                cards[i] = card;
                {
                    // the link: the footer's right-aligned words
                    auto f = card.reduced (padX, footerPad).removeFromBottom (footerH);
                    footers[i] = f.withLeft (f.getRight() - GlyphArrangement::getStringWidth (Theme::font (12.0f), "See the graphs  >") - 4.0f);
                }
                tips[i] = c[i].title + ": " + verdictName (c[i].v) + "\n" + c[i].question + "\n\n" + summaryText (c[i])
                        + (c[i].lines.isEmpty() ? String() : "\n\n" + c[i].lines.joinIntoString ("\n"));
                drawCard (g, i, c[i], card);
            }
        }
        y += h + gap;
    }

    return y - gap + 20.0f;
    }
};

//==============================================================================
SummaryView::SummaryView() : content (std::make_unique<Content> (*this))
{
    viewport.setViewedComponent (content.get(), false);
    viewport.setScrollBarsShown (true, false);
    addChildComponent (viewport);
}

SummaryView::~SummaryView() = default;

void SummaryView::setReport (std::shared_ptr<const TestReport> r)
{
    report = std::move (r);
    content->reset();
    resized();
    repaint();
    content->repaint();
}

void SummaryView::resized()
{
    viewport.setBounds (getLocalBounds());
    viewport.setVisible (report != nullptr);
    if (report == nullptr) return;

    // the scroll bar takes width only when the page is taller than the view
    int w = getWidth();
    int h = content->layoutHeight (w);
    if (h > getHeight())
    {
        w = jmax (100, w - viewport.getScrollBarThickness());
        h = content->layoutHeight (w);
    }
    content->setSize (w, jmax (getHeight(), h));
}

SelectableText& SummaryView::selectableText() { return content->sel; }

String SummaryView::copyText() const
{
    return report != nullptr ? ReportText::make (*report) : String();
}

ReportView::TextSpot SummaryView::textAt (Point<int> p) const
{
    if (report == nullptr) return {};
    return content->spotAt (content->getLocalPoint (this, p).toFloat());
}

void SummaryView::paint (Graphics& g)
{
    SelectableText::Scope textScope (textSel, g);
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
}
