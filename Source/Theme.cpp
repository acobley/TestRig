#include "Theme.h"
#include "SelectableText.h"

using namespace juce;

namespace Theme
{

Colour verdictColour (Verdict v)
{
    switch (v)
    {
        case Verdict::info: return series[0];
        case Verdict::pass: return good;
        case Verdict::warn: return warning;
        case Verdict::fail: return critical;
        case Verdict::notRun: break;
    }
    return inkDim;
}

String verdictIcon (Verdict v)
{
    switch (v)
    {
        case Verdict::info: return "i";
        case Verdict::pass: return String (CharPointer_UTF8 ("\xe2\x9c\x93"));   // check mark
        case Verdict::warn: return "!";
        case Verdict::fail: return String (CharPointer_UTF8 ("\xe2\x9c\x95"));   // multiplication x
        case Verdict::notRun: break;
    }
    return String (CharPointer_UTF8 ("\xe2\x80\x93"));
}

Colour inkOn (Colour fill)
{
    return fill == warning ? Colour (0xff0b0b0b) : Colours::white;
}

Colour ramp (float t)
{
    // dark surface, then the blue ramp's 700 -> 100 steps
    static const Colour stops[] { Colour (0xff191919), Colour (0xff0e3d7e), Colour (0xff1b64be),
                                  Colour (0xff338ced), Colour (0xff84b9f3), Colour (0xffcce3fd), Colour (0xffffffff) };
    constexpr int n = (int) std::size (stops);
    t = jlimit (0.0f, 1.0f, t) * (n - 1);
    const int i = jmin (n - 2, (int) t);
    return stops[i].interpolatedWith (stops[i + 1], t - (float) i);
}

Font font (float height, bool bold)
{
    return Font (FontOptions (height, bold ? Font::bold : Font::plain));
}

Font mono (float height)
{
    return Font (FontOptions (Font::getDefaultMonospacedFontName(), height, Font::plain));
}

void drawBadge (Graphics& g, Rectangle<float> r, Verdict v, float textHeight)
{
    const auto c = verdictColour (v);
    g.setColour (v == Verdict::notRun ? raised : c);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (v == Verdict::notRun ? inkDim : inkOn (c));
    g.setFont (font (textHeight, true));
    SelectableText::drawText (g, verdictIcon (v) + "  " + verdictName (v), r, Justification::centred);
}

std::vector<double> niceTicks (double lo, double hi, int count)
{
    std::vector<double> t;
    if (hi <= lo || count < 1) return t;

    const double raw = (hi - lo) / count;
    const double mag = std::pow (10.0, std::floor (std::log10 (raw)));
    double step = mag;
    for (double m : { 1.0, 2.0, 5.0, 10.0 })
        if (raw <= m * mag) { step = m * mag; break; }

    for (double v = std::ceil (lo / step) * step; v <= hi + step * 1e-6; v += step)
        t.push_back (std::abs (v) < step * 1e-9 ? 0.0 : v);
    return t;
}

String formatHz (double hz)
{
    if (hz >= 1000.0) return String (hz / 1000.0, hz >= 10000.0 ? 1 : 2) + " kHz";
    return (hz < 100.0 ? String (hz, 1) : String (roundToInt (hz))) + " Hz";
}

//==============================================================================
float PlotArea::xPx (double x) const
{
    const double t = logX ? (std::log (jmax (x, 1e-12)) - std::log (x0)) / (std::log (x1) - std::log (x0))
                          : (x - x0) / (x1 - x0);
    return r.getX() + (float) t * r.getWidth();
}

float PlotArea::yPx (double y) const
{
    const double t = logY ? (std::log (jmax (y, 1e-12)) - std::log (y0)) / (std::log (y1) - std::log (y0))
                          : (y - y0) / (y1 - y0);
    return r.getBottom() - (float) t * r.getHeight();
}

double PlotArea::xAt (float px) const
{
    const double t = (px - r.getX()) / r.getWidth();
    return logX ? std::exp (std::log (x0) + t * (std::log (x1) - std::log (x0))) : x0 + t * (x1 - x0);
}

double PlotArea::yAt (float py) const
{
    const double t = (r.getBottom() - py) / r.getHeight();
    return logY ? std::exp (std::log (y0) + t * (std::log (y1) - std::log (y0))) : y0 + t * (y1 - y0);
}

void PlotArea::drawGrid (Graphics& g, const std::vector<double>& xTicks, const std::vector<double>& yTicks,
                         std::function<String (double)> xLabel, std::function<String (double)> yLabel,
                         const String& xTitle, const String& yTitle) const
{
    g.setColour (surface);
    g.fillRect (r);

    g.setFont (font (11.5f));

    for (double y : yTicks)
    {
        const float py = yPx (y);
        if (py < r.getY() - 0.5f || py > r.getBottom() + 0.5f) continue;
        g.setColour (grid);
        g.drawHorizontalLine (roundToInt (py), r.getX(), r.getRight());
        g.setColour (inkDim);
        SelectableText::drawText (g, yLabel (y), Rectangle<float> (r.getX() - 56, py - 7, 50, 14), Justification::centredRight);
    }

    for (double x : xTicks)
    {
        const float px = xPx (x);
        if (px < r.getX() - 0.5f || px > r.getRight() + 0.5f) continue;
        g.setColour (grid);
        g.drawVerticalLine (roundToInt (px), r.getY(), r.getBottom());
        g.setColour (inkDim);
        SelectableText::drawText (g, xLabel (x), Rectangle<float> (px - 40, r.getBottom() + 3, 80, 14), Justification::centredTop);
    }

    g.setColour (inkDim);
    SelectableText::drawText (g, xTitle, Rectangle<float> (r.getX(), r.getBottom() + 17, r.getWidth(), 15), Justification::centred);

    if (yTitle.isNotEmpty())
    {
        Graphics::ScopedSaveState s (g);
        const auto c = Point<float> (r.getX() - 50, r.getCentreY());
        g.addTransform (AffineTransform::rotation (-MathConstants<float>::halfPi, c.x, c.y));
        g.drawText (yTitle, Rectangle<float> (c.x - r.getHeight() / 2, c.y - 8, r.getHeight(), 16), Justification::centred);
    }
}

void drawTooltip (Graphics& g, Point<float> at, const StringArray& lines, Rectangle<float> bounds)
{
    if (lines.isEmpty()) return;

    const auto f = font (12.5f);
    float w = 0;
    for (auto& l : lines)
        w = jmax (w, GlyphArrangement::getStringWidth (f, l));
    const float h = 6.0f + 16.0f * (float) lines.size();
    w += 14.0f;

    Rectangle<float> box (at.x + 14, at.y - h - 6, w, h);
    if (box.getRight() > bounds.getRight()) box.setX (at.x - 14 - w);
    if (box.getY() < bounds.getY()) box.setY (at.y + 10);
    box = box.constrainedWithin (bounds);

    g.setColour (Colour (0xf0282828));
    g.fillRoundedRectangle (box, 4.0f);
    g.setColour (outline);
    g.drawRoundedRectangle (box, 4.0f, 1.0f);

    g.setFont (f);
    for (int i = 0; i < lines.size(); ++i)
    {
        g.setColour (i == 0 ? ink : inkDim.brighter (0.3f));
        g.drawText (lines[i], box.withTrimmedLeft (7).withTrimmedTop (3 + 16.0f * i).withHeight (16), Justification::centredLeft);
    }
}

void drawLegend (Graphics& g, Rectangle<float> r, const std::vector<std::pair<Colour, String>>& items)
{
    g.setFont (font (12.0f));
    float x = r.getX();
    for (auto& [c, name] : items)
    {
        g.setColour (c);
        g.fillRoundedRectangle (x, r.getCentreY() - 1.5f, 14.0f, 3.0f, 1.5f);
        g.setColour (inkDim);
        const float w = GlyphArrangement::getStringWidth (g.getCurrentFont(), name);
        SelectableText::drawText (g, name, Rectangle<float> (x + 19, r.getY(), w + 4, r.getHeight()), Justification::centredLeft);
        x += 19 + w + 18;
    }
}

//==============================================================================
LookAndFeel::LookAndFeel()
{
    setColourScheme ({ page, surface, raised, outline, ink, raised, ink, series[0], ink });

    setColour (ResizableWindow::backgroundColourId, page);
    setColour (TextButton::buttonColourId, raised);
    setColour (TextButton::buttonOnColourId, series[0]);
    setColour (TextButton::textColourOffId, ink);
    setColour (TextButton::textColourOnId, Colours::white);
    setColour (ComboBox::backgroundColourId, raised);
    setColour (ComboBox::outlineColourId, outline);
    setColour (ListBox::backgroundColourId, surface);
    setColour (ListBox::outlineColourId, outline);
    setColour (TextEditor::backgroundColourId, surface);
    setColour (TextEditor::outlineColourId, outline);
    setColour (TextEditor::focusedOutlineColourId, series[0]);
    setColour (Label::textColourId, ink);
    setColour (ToggleButton::textColourId, ink);
    setColour (ToggleButton::tickColourId, ink);
    setColour (ToggleButton::tickDisabledColourId, inkDim);
    setColour (TabbedComponent::backgroundColourId, page);
    setColour (TabbedComponent::outlineColourId, outline);
    setColour (TabbedButtonBar::tabOutlineColourId, outline);
    setColour (TabbedButtonBar::frontOutlineColourId, outline);
    setColour (TabbedButtonBar::tabTextColourId, inkDim);
    setColour (TabbedButtonBar::frontTextColourId, ink);
    setColour (ProgressBar::backgroundColourId, raised);
    setColour (ProgressBar::foregroundColourId, series[0]);
    setColour (PopupMenu::backgroundColourId, raised);
    setColour (PopupMenu::highlightedBackgroundColourId, series[0]);
    setColour (ScrollBar::thumbColourId, Colour (0xff4a4a4a));
}

}
