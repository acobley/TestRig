#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include "TestTypes.h"

//==============================================================================
/** Colours, fonts and the small drawing helpers the views share.

    Dark theme. Series colours are used in a fixed order (blue, orange, aqua,
    yellow) and always mean the same thing within a view: in the aliasing
    chart, the sample rate in the order it appears in the settings; in the
    denormal graphs, blue = host FTZ off, orange = host FTZ on. Status colours
    are kept for pass/warn/fail and always come with an icon and a word.
*/
namespace Theme
{
    const juce::Colour page      { 0xff0b0b0b };
    const juce::Colour surface   { 0xff191919 };
    const juce::Colour raised    { 0xff232323 };
    const juce::Colour ink       { 0xffefefef };
    const juce::Colour inkDim    { 0xff9c9c9c };
    const juce::Colour grid      { 0xff303030 };
    const juce::Colour outline   { 0xff3a3a3a };

    const juce::Colour series[] { juce::Colour (0xff338ced), juce::Colour (0xffe76624),
                                  juce::Colour (0xff00a888), juce::Colour (0xffd28e05) };

    const juce::Colour good      { 0xff0aac23 };
    const juce::Colour warning   { 0xfffbb315 };
    const juce::Colour serious   { 0xfff18a59 };
    const juce::Colour critical  { 0xffdc3c3d };

    juce::Colour verdictColour (Verdict);
    juce::String verdictIcon (Verdict);           // a symbol to go with the colour
    juce::Colour inkOn (juce::Colour fill);       // text colour on a status fill

    /** Sequential single-hue ramp (blue), t in 0..1: dark surface -> pale. */
    juce::Colour ramp (float t);

    juce::Font font (float height, bool bold = false);
    juce::Font mono (float height);

    /** A verdict badge: rounded fill, icon and word. */
    void drawBadge (juce::Graphics&, juce::Rectangle<float>, Verdict, float textHeight = 13.0f);

    /** Ticks at 1-2-5 steps covering [lo, hi], about `count` of them. */
    std::vector<double> niceTicks (double lo, double hi, int count);

    juce::String formatHz (double hz);

    //==============================================================================
    /** Value <-> pixel mapping for one plot, with optional log axes, and the
        recessive frame: hairline grid, tick labels in the dim ink. */
    struct PlotArea
    {
        juce::Rectangle<float> r;
        double x0 = 0, x1 = 1, y0 = 0, y1 = 1;
        bool logX = false, logY = false;

        float xPx (double x) const;
        float yPx (double y) const;
        double xAt (float px) const;
        double yAt (float py) const;

        void drawGrid (juce::Graphics&, const std::vector<double>& xTicks, const std::vector<double>& yTicks,
                       std::function<juce::String (double)> xLabel, std::function<juce::String (double)> yLabel,
                       const juce::String& xTitle, const juce::String& yTitle) const;
    };

    /** Leaves room round a plot for its tick labels and titles. */
    inline juce::Rectangle<float> plotInset (juce::Rectangle<float> r) { return r.withTrimmedLeft (58).withTrimmedBottom (34).withTrimmedTop (8).withTrimmedRight (16); }

    /** Draws a small tooltip box near (x, y), kept inside `bounds`. */
    void drawTooltip (juce::Graphics&, juce::Point<float> at, const juce::StringArray& lines, juce::Rectangle<float> bounds);

    /** Draws a legend: swatches + names, in a row starting at the top-left of r. */
    void drawLegend (juce::Graphics&, juce::Rectangle<float> r, const std::vector<std::pair<juce::Colour, juce::String>>&);

    //==============================================================================
    class LookAndFeel final : public juce::LookAndFeel_V4
    {
    public:
        LookAndFeel();
        juce::Font getTextButtonFont (juce::TextButton&, int) override { return font (14.0f); }
        juce::Font getLabelFont (juce::Label&) override { return font (13.5f); }
        juce::Font getComboBoxFont (juce::ComboBox&) override { return font (13.5f); }
        juce::Font getPopupMenuFont() override { return font (14.0f); }
        juce::Font getTabButtonFont (juce::TabBarButton&, float h) override { return font (juce::jmin (15.0f, h * 0.5f), true); }
    };
}
