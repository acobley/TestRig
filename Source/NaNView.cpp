#include "Views.h"
#include "ReportText.h"

using namespace juce;

//==============================================================================
/** Everything in one scrolling page: the parameter grid first (it's where
    most failures turn up), then every other case, grouped. */
class NaNView::Content final : public Component
{
public:
    std::shared_ptr<const TestReport> report;

    struct Hit { Rectangle<float> r; const NaNCase* c; };
    std::vector<Hit> hits, listRows;   // the verdict cells; the rows of the grouped list
    Point<float> mouse { -1, -1 };

    int layoutHeight (int width)
    {
        return (int) paintOrMeasure (nullptr, (float) width);
    }

    SelectableText sel { *this };

    void paint (Graphics& g) override
    {
        SelectableText::Scope scope (sel, g);
        paintOrMeasure (&g, (float) getWidth());

        for (auto& h : hits)
            if (h.r.contains (mouse))
            {
                Theme::drawTooltip (g, mouse, { h.c->group + " / " + h.c->name, verdictName (h.c->verdict) + ": " + h.c->detail },
                                    getLocalBounds().toFloat());
                break;
            }
    }

    void mouseMove (const MouseEvent& e) override { mouse = e.position; repaint(); }

    /** The case under p, for the right-click menu */
    const NaNCase* caseAt (Point<float> p) const
    {
        for (auto* v : { &hits, &listRows })
            for (auto& h : *v)
                if (h.r.contains (p))
                    return h.c;
        return nullptr;
    }
    void mouseExit (const MouseEvent&) override   { mouse = { -1, -1 }; repaint(); }

private:
    static void cell (Graphics& g, Rectangle<float> r, Verdict v)
    {
        const auto c = Theme::verdictColour (v);
        g.setColour (v == Verdict::pass ? c.withAlpha (0.28f) : c);
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (v == Verdict::pass ? Theme::ink.withAlpha (0.8f) : Theme::inkOn (c));
        g.setFont (Theme::font (12.0f, true));
        g.drawText (Theme::verdictIcon (v), r, Justification::centred);
    }

    float paintOrMeasure (Graphics* g, float width)
    {
        if (g == nullptr) {} else { hits.clear(); listRows.clear(); }
        if (report == nullptr) return 0;

        const auto& n = report->nan;
        float y = 8;
        const float left = 16, w = width - 32;

        // ---- parameters
        std::vector<const NaNCase*> mins, maxs;
        for (auto& c : n.cases)
            if (c.parameterIndex >= 0)
            {
                auto& v = c.extreme == 0 ? mins : maxs;
                if ((size_t) c.parameterIndex >= v.size()) v.resize ((size_t) c.parameterIndex + 1, nullptr);
                v[(size_t) c.parameterIndex] = &c;
            }

        if (! mins.empty())
        {
            if (g != nullptr)
            {
                g->setColour (Theme::ink);
                g->setFont (Theme::font (14.0f, true));
                SelectableText::drawText (*g, "Every parameter at its minimum and maximum", Rectangle<float> (left, y, w, 20), Justification::centredLeft);
                g->setColour (Theme::inkDim);
                g->setFont (Theme::font (12.5f));
                SelectableText::drawText (*g, "a chord played with only that parameter moved. Hover a cell for the details.",
                             Rectangle<float> (left + 330, y, w - 330, 20), Justification::centredLeft);
            }
            y += 26;

            const float itemW = 290, rowH = 22;
            const int cols = jmax (1, (int) (w / itemW));

            if (g != nullptr)
            {
                g->setColour (Theme::inkDim);
                g->setFont (Theme::font (11.0f));
                for (int c = 0; c < cols; ++c)
                {
                    SelectableText::drawText (*g, "min", Rectangle<float> (left + c * itemW + 196, y, 40, 14), Justification::centred);
                    SelectableText::drawText (*g, "max", Rectangle<float> (left + c * itemW + 240, y, 40, 14), Justification::centred);
                }
            }
            y += 16;

            const int rows = ((int) mins.size() + cols - 1) / cols;
            for (size_t i = 0; i < mins.size(); ++i)
            {
                const int col = (int) i / rows, row = (int) i % rows;
                const float x = left + col * itemW, yy = y + row * rowH;
                const auto name = i < (size_t) n.parameterNames.size() ? n.parameterNames[(int) i] : String ((int) i);

                if (g != nullptr)
                {
                    g->setColour (Theme::ink);
                    g->setFont (Theme::font (12.5f));
                    SelectableText::drawFittedText (*g, name, Rectangle<float> (x, yy, 190, rowH).toNearestInt(), Justification::centredLeft, 1, 0.8f);

                    for (int e = 0; e < 2; ++e)
                    {
                        const NaNCase* c = e == 0 ? mins[i] : (i < maxs.size() ? maxs[i] : nullptr);
                        if (c == nullptr) continue;
                        const auto r = Rectangle<float> (x + 196 + e * 44, yy + 2, 40, rowH - 4);
                        cell (*g, r, c->verdict);
                        hits.push_back ({ r, c });
                    }
                }
            }
            y += rows * rowH + 18;
        }

        // ---- the rest, by group
        String group;
        for (auto& c : n.cases)
        {
            if (c.parameterIndex >= 0) continue;

            if (c.group != group)
            {
                group = c.group;
                y += 8;
                if (g != nullptr)
                {
                    g->setColour (Theme::ink);
                    g->setFont (Theme::font (14.0f, true));
                    SelectableText::drawText (*g, group, Rectangle<float> (left, y, w, 20), Justification::centredLeft);
                }
                y += 24;
            }

            if (g != nullptr)
            {
                const auto r = Rectangle<float> (left, y + 2, 40, 18);
                cell (*g, r, c.verdict);
                hits.push_back ({ r, &c });
                listRows.push_back ({ Rectangle<float> (left, y, w, 22), &c });
                g->setColour (Theme::ink);
                g->setFont (Theme::font (13.0f));
                SelectableText::drawFittedText (*g, c.name, Rectangle<float> (left + 52, y, 330, 22).toNearestInt(), Justification::centredLeft, 1, 0.8f);
                g->setColour (c.verdict == Verdict::pass ? Theme::inkDim : Theme::ink);
                SelectableText::drawFittedText (*g, c.detail, Rectangle<float> (left + 392, y, w - 392, 22).toNearestInt(), Justification::centredLeft, 1, 0.8f);
            }
            y += 22;
        }

        return y + 16;
    }
};

//==============================================================================
NaNView::NaNView() : content (std::make_unique<Content>())
{
    viewport.setViewedComponent (content.get(), false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
}

NaNView::~NaNView() = default;

void NaNView::setReport (std::shared_ptr<const TestReport> r)
{
    report = r;
    content->report = std::move (r);
    textSel.clear();
    content->sel.clear();
    resized();
    repaint();
}

void NaNView::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (58);
    viewport.setBounds (r);
    const int w = jmax (100, r.getWidth() - viewport.getScrollBarThickness());
    content->setSize (w, jmax (r.getHeight(), content->layoutHeight (w)));
    viewport.setVisible (report != nullptr && report->nan.verdict != Verdict::notRun);
}

void NaNView::paint (Graphics& g)
{
    SelectableText::Scope textScope (textSel, g);
    if (report == nullptr || report->nan.verdict == Verdict::notRun)
    {
        paintEmpty (g, report == nullptr ? "No results yet." : "The NaN/Inf test wasn't run.");
        return;
    }

    g.fillAll (Theme::page);
    textAreas.clear();
    auto r = getLocalBounds().toFloat().reduced (16, 10).removeFromTop (40);
    noteText (r, "NaN/Inf  [" + verdictName (report->nan.verdict) + "]  " + report->nan.summary);
    Theme::drawBadge (g, r.removeFromLeft (92).withSizeKeepingCentre (92, 24), report->nan.verdict);
    g.setColour (Theme::ink);
    g.setFont (Theme::font (14.0f));
    SelectableText::drawFittedText (g, report->nan.summary, r.withTrimmedLeft (14).toNearestInt(), Justification::centredLeft, 2);
}

SelectableText& NaNView::selectableText() { return content->sel; }

String NaNView::copyText() const
{
    return report != nullptr ? ReportText::nanText (*report) : String();
}

ReportView::TextSpot NaNView::textAt (Point<int> p) const
{
    if (report == nullptr) return {};
    if (viewport.isVisible() && viewport.getBounds().contains (p))
    {
        if (auto* c = content->caseAt (content->getLocalPoint (this, p).toFloat()))
            return { "Copy case", c->group + " / " + c->name + ": " + verdictName (c->verdict) + (c->detail.isNotEmpty() ? " - " + c->detail : String()) };
        return {};
    }
    return ReportView::textAt (p);
}
