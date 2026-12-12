#pragma once

#include "Theme.h"

//==============================================================================
/** The About box, laid out as WornVinyl's: it opens over the dimmed window,
    a box with a header band (the icon and the name), a tagline, then label /
    value rows - version, the git commit it was built from, when, the
    platform, what it hosts, JUCE, where it is running from, the authors. Any
    click, Escape or Close closes it. Help > About TestRig opens it (and the
    app menu's About TestRig on macOS). */
class AboutBox final : public juce::Component
{
public:
    AboutBox();

    /** Shows it over `parent`, filling it; onClose is called when it closes. */
    void showOver (juce::Component& parent);
    std::function<void()> onClose;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override  { close(); }
    bool keyPressed (const juce::KeyPress&) override;

    juce::Rectangle<int> boxBounds() const;

private:
    struct Row { juce::String label, value; int lines = 1; };
    std::vector<Row> rows;
    std::unique_ptr<juce::Drawable> icon;
    juce::TextButton closeButton { "Close" };

    void close();
    int boxHeight() const;
};
