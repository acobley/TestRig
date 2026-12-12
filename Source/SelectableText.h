#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

//==============================================================================
/** Mouse-selectable drawn text, for the results views (which draw their text
    rather than using text boxes).

    A view owns one SelectableText, opens a Scope at the top of paint(), and
    draws its text with SelectableText::drawText / drawFittedText / drawLines
    instead of Graphics::drawText / drawFittedText / TextLayout::draw. Those
    draw exactly what Graphics would, and, while a Scope is open, note every
    glyph drawn and where, and paint the selection's highlight behind the
    glyphs that are selected. With no Scope open (other components, the
    measuring pass, snapshots for the PNG and PDF exports) they only draw.

    Drag over the text to select it (across lines and blocks, in the order it
    was drawn), double-click to select a word, click anywhere to clear it.
    A drag only starts on text, so a click or drag elsewhere (a graph, a card's
    link) keeps doing what it did. Edit > Copy copies the active selection.
*/
class SelectableText final : private juce::MouseListener
{
public:
    explicit SelectableText (juce::Component& owner);
    ~SelectableText() override;

    juce::Component& getOwner() const noexcept   { return owner; }

    /** Open at the top of the owner's paint(): what is drawn until it closes is noted. */
    class Scope
    {
    public:
        Scope (SelectableText&, juce::Graphics&);
        ~Scope();
    private:
        SelectableText* previous;
        JUCE_DECLARE_NON_COPYABLE (Scope)
    };

    /** While one of these exists (component snapshots for the exports), nothing
        is noted and no highlight is drawn. */
    struct NoSelectionDrawn
    {
        NoSelectionDrawn()  { ++suppressed; }
        ~NoSelectionDrawn() { --suppressed; }
    };

    // The drawing functions: the same arguments and output as Graphics's own.
    static void drawText (juce::Graphics&, const juce::String&, juce::Rectangle<float>,
                          juce::Justification, bool useEllipsesIfTooBig = true);
    static void drawText (juce::Graphics&, const juce::String&, juce::Rectangle<int>,
                          juce::Justification, bool useEllipsesIfTooBig = true);
    static void drawFittedText (juce::Graphics&, const juce::String&, juce::Rectangle<int>,
                                juce::Justification, int maximumNumberOfLines, float minimumHorizontalScale = 0.0f);
    /** A word-wrapped, top-left justified TextLayout of `text` in one font and
        colour, drawn line by line where TextLayout::draw (g, area) would draw it. */
    static void drawLines (juce::Graphics&, const juce::TextLayout&, const juce::String& text,
                           const juce::Font&, juce::Colour, juce::Rectangle<float> area);

    bool hasSelection() const noexcept           { return selEnd() > selStart(); }
    juce::String getSelectedText() const;
    void selectAll();
    void clear();

    /** Text drawn under p (owner coordinates), as of the last paint. */
    bool isOverText (juce::Point<float>) const;

    /** Where a click is a link (it keeps the pointing-hand cursor and starts no
        selection), and where a click does something (pointing hand when not
        over text). Both optional. */
    std::function<bool (juce::Point<float>)> isLink, isClickable;

    /** The selection that is showing, if any: only one at a time. */
    static SelectableText* getActive() noexcept  { return active; }

private:
    juce::Component& owner;

    struct Glyph { juce::Rectangle<float> box; float baseline; int run; int start; };
    struct Run   { juce::String text; int first, count; };
    std::vector<Glyph> glyphs;
    std::vector<Run> runs;
    int anchor = 0, caret = 0;
    bool dragging = false;

    int selStart() const noexcept { return juce::jlimit (0, (int) glyphs.size(), juce::jmin (anchor, caret)); }
    int selEnd() const noexcept   { return juce::jlimit (0, (int) glyphs.size(), juce::jmax (anchor, caret)); }

    void record (juce::Graphics&, juce::GlyphArrangement&, const juce::String& text, juce::Point<float> offset);
    int caretAt (juce::Point<float>) const;
    int glyphAt (juce::Point<float>, float slop) const;
    void setSelection (int newAnchor, int newCaret);
    void updateCursor (juce::Point<float>);

    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    /** While there is a selection: a mouse-down anywhere else in the window clears it. */
    struct ClickElsewhere final : juce::MouseListener
    {
        SelectableText& sel;
        explicit ClickElsewhere (SelectableText& s) : sel (s) {}
        void mouseDown (const juce::MouseEvent&) override;
    };
    ClickElsewhere clickElsewhere { *this };
    bool listeningGlobally = false;

    static inline SelectableText* current = nullptr;   // the one noting what is drawn
    static inline SelectableText* active = nullptr;    // the one with a selection
    static inline int suppressed = 0;

    JUCE_DECLARE_NON_COPYABLE (SelectableText)
};
