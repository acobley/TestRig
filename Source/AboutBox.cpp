#include "AboutBox.h"
#include "BuildInfo.h"
#include "BinaryData.h"

using namespace juce;

namespace
{
    constexpr int boxW = 620, header = 62, rowGap = 26, lineGap = 17, labelX = 32, valueX = 182;
    const char* tagline = "A TEST BENCH FOR AUDIO PLUG-INS";
    const char* footer = "CLICK ANYWHERE OR PRESS ESC TO CLOSE";

    /** A path on up to maxLines lines, broken after a / or \\ (as WornVinyl's
        About does); too long, and the start is dropped for "...": the end of
        a path is what matters. */
    StringArray wrapPath (const String& path, const Font& font, float width, int maxLines)
    {
        StringArray pieces;
        String cur;
        for (auto c : path)
        {
            cur << String::charToString (c);
            if (c == '/' || c == '\\') { pieces.add (cur); cur.clear(); }
        }
        if (cur.isNotEmpty()) pieces.add (cur);

        const auto w = [&] (const String& s) { return GlyphArrangement::getStringWidth (font, s); };
        StringArray lines;
        String line;
        for (auto& p : pieces)
        {
            if (w (line + p) <= width) { line << p; continue; }
            if (line.isNotEmpty()) { lines.add (line); line.clear(); }
            for (auto c : p)
            {
                if (line.isNotEmpty() && w (line + String::charToString (c)) > width) { lines.add (line); line.clear(); }
                line << String::charToString (c);
            }
        }
        if (line.isNotEmpty()) lines.add (line);

        if (lines.size() > maxLines)
        {
            lines.removeRange (0, lines.size() - maxLines);
            lines.set (0, "..." + lines[0]);
        }
        return lines;
    }
}

AboutBox::AboutBox()
{
    icon = Drawable::createFromImageData (BinaryData::TestRigIcon_svg, BinaryData::TestRigIcon_svgSize);

    const auto app = File::getSpecialLocation (File::currentApplicationFile).getFullPathName();
    rows = {
        { "Version",      BuildInfo::version() },
        { "Build",        BuildInfo::build() },
        { "Compiled",     BuildInfo::compiled() },
        { "Platform",     BuildInfo::platform() },
        { "Hosts",        BuildInfo::formats() },
        { "Framework",    BuildInfo::juce() },
        { "Running from", app, 3 },
        { "Authors",      BuildInfo::authors() },
    };

    closeButton.onClick = [this] { close(); };
    addAndMakeVisible (closeButton);
    setWantsKeyboardFocus (true);
}

int AboutBox::boxHeight() const
{
    int h = header + 56;   // the header band, the tagline
    for (auto& r : rows)
        h += rowGap + lineGap * (r.lines - 1);
    return h + 60;         // the rule and the way out
}

Rectangle<int> AboutBox::boxBounds() const
{
    return getLocalBounds().withSizeKeepingCentre (jmin (boxW, getWidth() - 20), jmin (boxHeight(), getHeight() - 20));
}

void AboutBox::showOver (Component& parent)
{
    parent.addAndMakeVisible (this);
    setBounds (parent.getLocalBounds());
    toFront (true);
    grabKeyboardFocus();
}

void AboutBox::close()
{
    if (auto* p = getParentComponent())
        p->removeChildComponent (this);
    if (onClose)
        onClose();
}

bool AboutBox::keyPressed (const KeyPress& k)
{
    if (k == KeyPress::escapeKey || k == KeyPress::returnKey)
    {
        close();
        return true;
    }
    return false;
}

void AboutBox::resized()
{
    const auto box = boxBounds();
    closeButton.setBounds (box.getRight() - 24 - 80, box.getBottom() - 38, 80, 26);
}

void AboutBox::paint (Graphics& g)
{
    // the window, dimmed
    g.fillAll (Colours::black.withAlpha (0.7f));

    // the box: a section with a header band
    const auto box = boxBounds().toFloat();
    g.setColour (Theme::surface);
    g.fillRoundedRectangle (box, 8.0f);
    g.setColour (Theme::outline);
    g.drawRoundedRectangle (box, 8.0f, 1.2f);

    const auto band = box.reduced (1.2f).removeFromTop ((float) header);
    g.setColour (Theme::raised);
    g.fillRect (band);
    g.setColour (Theme::series[0]);
    g.fillRect (band.withY (band.getBottom()).withHeight (2.0f));

    // the icon and the name, centred in the band
    const auto nameFont = Theme::font (30.0f, true);
    const float nameW = GlyphArrangement::getStringWidth (nameFont, "TestRig");
    const float iconSize = 44.0f, gap = 12.0f;
    const float left = box.getCentreX() - (iconSize + gap + nameW) / 2.0f;
    if (icon != nullptr)
        icon->drawWithin (g, { left, band.getCentreY() - iconSize / 2.0f, iconSize, iconSize }, RectanglePlacement::centred, 1.0f);
    g.setColour (Theme::ink);
    g.setFont (nameFont);
    g.drawText ("TestRig", Rectangle<float> (left + iconSize + gap, band.getY(), nameW + 4.0f, band.getHeight()),
                Justification::centredLeft);

    g.setColour (Theme::inkDim);
    g.setFont (Theme::font (12.0f, true));
    g.drawText (tagline, Rectangle<float> (box.getX(), band.getBottom() + 14.0f, box.getWidth(), 18.0f), Justification::centred);

    // the rows
    float y = band.getBottom() + 46.0f;
    const float valueW = box.getWidth() - (float) valueX - 32.0f;
    for (auto& r : rows)
    {
        g.setColour (Theme::inkDim);
        g.setFont (Theme::font (12.5f, true));
        g.drawText (r.label, Rectangle<float> (box.getX() + (float) labelX, y, (float) (valueX - labelX - 8), 18.0f),
                    Justification::centredLeft);
        g.setColour (Theme::ink);
        const auto valueFont = Theme::font (13.5f);
        g.setFont (valueFont);
        const auto lines = r.lines > 1 ? wrapPath (r.value, valueFont, valueW, r.lines) : StringArray (r.value);
        for (int l = 0; l < lines.size(); ++l)
            g.drawText (lines[l], Rectangle<float> (box.getX() + (float) valueX, y + (float) (lineGap * l), valueW, 18.0f),
                        Justification::centredLeft, true);
        y += (float) (rowGap + lineGap * (r.lines - 1));
    }

    // the way out
    g.setColour (Theme::grid);
    g.fillRect (box.getX() + 24.0f, box.getBottom() - 50.0f, box.getWidth() - 48.0f, 1.0f);
    g.setColour (Theme::inkDim);
    g.setFont (Theme::font (11.5f, true));
    g.drawText (footer, Rectangle<float> (box.getX() + 24.0f, box.getBottom() - 38.0f, box.getWidth() - 140.0f, 26.0f),
                Justification::centredLeft);
}
