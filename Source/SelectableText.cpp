#include "SelectableText.h"

using namespace juce;

namespace
{
    const Colour highlight = Colour (0xff338ced).withAlpha (0.42f);   // Theme::series[0], see-through
}

SelectableText::SelectableText (Component& o) : owner (o)
{
    owner.addMouseListener (this, false);
}

SelectableText::~SelectableText()
{
    owner.removeMouseListener (this);
    if (listeningGlobally) Desktop::getInstance().removeGlobalMouseListener (&clickElsewhere);
    if (active == this) active = nullptr;
    if (current == this) current = nullptr;
}

SelectableText::Scope::Scope (SelectableText& s, Graphics&) : previous (current)
{
    if (suppressed > 0) { current = nullptr; return; }
    s.glyphs.clear();
    s.runs.clear();
    current = &s;
}

SelectableText::Scope::~Scope() { current = previous; }

//==============================================================================
// Drawing: the arrangements are made exactly as Graphics::drawText and
// drawFittedText make theirs (juce_GraphicsContext.cpp), so nothing moves.

void SelectableText::drawText (Graphics& g, const String& text, Rectangle<float> area,
                               Justification just, bool useEllipsesIfTooBig)
{
    if (current == nullptr) { g.drawText (text, area, just, useEllipsesIfTooBig); return; }
    if (text.isEmpty()) return;

    GlyphArrangement arr;
    arr.addCurtailedLineOfText (g.getCurrentFont(), text, 0.0f, 0.0f, area.getWidth(), useEllipsesIfTooBig);
    arr.justifyGlyphs (0, arr.getNumGlyphs(), 0.0f, 0.0f, area.getWidth(), area.getHeight(), just);
    current->record (g, arr, text, area.getPosition());
    if (g.getInternalContext().clipRegionIntersects (area.getSmallestIntegerContainer()))
        arr.draw (g, AffineTransform::translation (area.getX(), area.getY()));
}

void SelectableText::drawText (Graphics& g, const String& text, Rectangle<int> area,
                               Justification just, bool useEllipsesIfTooBig)
{
    drawText (g, text, area.toFloat(), just, useEllipsesIfTooBig);
}

void SelectableText::drawFittedText (Graphics& g, const String& text, Rectangle<int> area,
                                     Justification just, int maxLines, float minScale)
{
    if (current == nullptr) { g.drawFittedText (text, area, just, maxLines, minScale); return; }
    if (text.isEmpty() || area.isEmpty()) return;

    GlyphArrangement arr;
    arr.addFittedText (g.getCurrentFont(), text, 0.0f, 0.0f, (float) area.getWidth(), (float) area.getHeight(),
                       just, maxLines, minScale);
    current->record (g, arr, text, area.getPosition().toFloat());
    if (g.getInternalContext().clipRegionIntersects (area))
        arr.draw (g, AffineTransform::translation ((float) area.getX(), (float) area.getY()));
}

void SelectableText::drawLines (Graphics& g, const TextLayout& tl, const String& text,
                                const Font& font, Colour colour, Rectangle<float> area)
{
    if (current == nullptr) { tl.draw (g, area); return; }

    // where TextLayout::draw puts a top-left justified layout
    const auto origin = area.getPosition();

    GlyphArrangement arr;
    for (auto& line : tl)
        arr.addLineOfText (font, text.substring (line.stringRange.getStart(), line.stringRange.getEnd()),
                           line.lineOrigin.x, line.lineOrigin.y);

    current->record (g, arr, text, origin);
    Graphics::ScopedSaveState state (g);
    g.setColour (colour);
    arr.draw (g, AffineTransform::translation (origin.x, origin.y));
}

void SelectableText::record (Graphics& g, GlyphArrangement& arr, const String& text, Point<float> offset)
{
    // Which character each glyph starts: its own, found in order in the text
    // (a ligature's glyph covers several, an ellipsis's dots none).
    const int first = (int) glyphs.size(), len = text.length();
    int p = 0;
    for (int i = 0; i < arr.getNumGlyphs(); ++i)
    {
        const auto& pg = arr.getGlyph (i);
        int start = jmin (p, len);
        for (int q = p; q < jmin (len, p + 8); ++q)
            if (text[q] == pg.getCharacter()) { start = q; p = q + 1; break; }
        glyphs.push_back ({ pg.getBounds().translated (offset.x, offset.y), pg.getBaselineY() + offset.y, (int) runs.size(), start });
    }
    runs.push_back ({ text, first, arr.getNumGlyphs() });

    // the highlight, behind the glyphs: one box per line of selected glyphs
    const int s = jmax (first, selStart()), e = jmin (first + arr.getNumGlyphs(), selEnd());
    if (s >= e) return;
    Graphics::ScopedSaveState state (g);   // the glyphs are drawn in the colour set before
    g.setColour (highlight);
    Rectangle<float> box;
    for (int i = s; i < e; ++i)
    {
        const auto& gl = glyphs[(size_t) i];
        if (! box.isEmpty() && std::abs (gl.box.getY() - box.getY()) < 1.0f && gl.box.getX() >= box.getX() - 1.0f)
            box = box.getUnion (gl.box);
        else
        {
            if (! box.isEmpty()) g.fillRect (box);
            box = gl.box;
        }
    }
    if (! box.isEmpty()) g.fillRect (box);
}

//==============================================================================
String SelectableText::getSelectedText() const
{
    const int s = selStart(), e = selEnd();
    String out;
    float lastBaseline = 0.0f, lastRight = 0.0f;
    for (auto& r : runs)
    {
        const int a = jmax (s, r.first), b = jmin (e, r.first + r.count);
        if (a >= b) continue;
        const int from = glyphs[(size_t) a].start;
        const int to = b == r.first + r.count ? r.text.length() : glyphs[(size_t) b].start;   // a cut-off line copies whole
        const auto& g0 = glyphs[(size_t) a];
        if (out.isNotEmpty())
            out << (std::abs (g0.baseline - lastBaseline) > 2.0f ? "\n" : g0.box.getX() - lastRight > 16.0f ? "\t" : " ");
        out << r.text.substring (from, jmax (from, to));
        lastBaseline = glyphs[(size_t) b - 1].baseline;
        lastRight = glyphs[(size_t) b - 1].box.getRight();
    }
    return out.trim();
}

void SelectableText::selectAll()  { setSelection (0, (int) glyphs.size()); }
void SelectableText::clear()      { setSelection (0, 0); }

void SelectableText::setSelection (int newAnchor, int newCaret)
{
    const bool had = hasSelection();
    anchor = newAnchor;
    caret = newCaret;
    const bool has = hasSelection();

    if (has && active != this)
    {
        if (active != nullptr) active->clear();
        active = this;
    }
    else if (! has && active == this)
        active = nullptr;

    if (has != listeningGlobally)
    {
        listeningGlobally = has;
        if (has) Desktop::getInstance().addGlobalMouseListener (&clickElsewhere);
        else     Desktop::getInstance().removeGlobalMouseListener (&clickElsewhere);
    }
    if (had || has) owner.repaint();
}

void SelectableText::ClickElsewhere::mouseDown (const MouseEvent& e)
{
    // the owner's own clicks it handles itself; menus (pop-ups, the menu bar) leave it
    auto* c = e.eventComponent;
    if (c == nullptr || c == &sel.owner || c->getTopLevelComponent() != sel.owner.getTopLevelComponent()) return;
    if (c->findParentComponentOfClass<MenuBarComponent>() != nullptr || dynamic_cast<MenuBarComponent*> (c) != nullptr) return;
    sel.clear();
}

//==============================================================================
int SelectableText::glyphAt (Point<float> p, float slop) const
{
    for (int i = 0; i < (int) glyphs.size(); ++i)
        if (glyphs[(size_t) i].box.expanded (slop, 0.0f).contains (p))
            return i;
    return -1;
}

bool SelectableText::isOverText (Point<float> p) const { return glyphAt (p, 3.0f) >= 0; }

int SelectableText::caretAt (Point<float> p) const
{
    // the nearest glyph, a line away counting for more than a glyph along
    int best = -1;
    float bestD = std::numeric_limits<float>::max();
    for (int i = 0; i < (int) glyphs.size(); ++i)
    {
        const auto& b = glyphs[(size_t) i].box;
        const float dx = p.x < b.getX() ? b.getX() - p.x : p.x > b.getRight() ? p.x - b.getRight() : 0.0f;
        const float dy = p.y < b.getY() ? b.getY() - p.y : p.y > b.getBottom() ? p.y - b.getBottom() : 0.0f;
        const float d = dy * 8.0f + dx;
        if (d < bestD) { bestD = d; best = i; }
    }
    if (best < 0) return 0;
    return p.x < glyphs[(size_t) best].box.getCentreX() ? best : best + 1;
}

void SelectableText::updateCursor (Point<float> p)
{
    const bool link = isLink != nullptr && isLink (p);
    const bool text = ! link && isOverText (p);
    const bool click = link || (! text && isClickable != nullptr && isClickable (p));
    owner.setMouseCursor (text ? MouseCursor::IBeamCursor : click ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor);
}

void SelectableText::mouseMove (const MouseEvent& e)
{
    if (e.eventComponent == &owner) updateCursor (e.position);
}

void SelectableText::mouseDown (const MouseEvent& e)
{
    if (e.eventComponent != &owner || e.mods.isPopupMenu()) return;   // a right-click keeps it, for the copy menu
    dragging = false;
    const bool onText = isOverText (e.position) && ! (isLink != nullptr && isLink (e.position));
    if (e.mods.isShiftDown() && hasSelection() && onText)
    {
        dragging = true;   // shift-click extends it
        setSelection (anchor, caretAt (e.position));
        return;
    }
    clear();
    if (! onText) return;
    dragging = true;
    anchor = caret = caretAt (e.position);
    // Cmd/Ctrl+C should copy this, not a text box that still has the focus
    if (dynamic_cast<TextEditor*> (Component::getCurrentlyFocusedComponent()) != nullptr)
        Component::unfocusAllComponents();
}

void SelectableText::mouseDrag (const MouseEvent& e)
{
    if (e.eventComponent != &owner || ! dragging || e.mods.isPopupMenu()) return;
    if (! e.mouseWasDraggedSinceMouseDown()) return;
    setSelection (anchor, caretAt (e.position));
}

void SelectableText::mouseUp (const MouseEvent& e)
{
    if (e.eventComponent != &owner) return;
    dragging = false;
    updateCursor (e.position);
}

void SelectableText::mouseDoubleClick (const MouseEvent& e)
{
    if (e.eventComponent != &owner || e.mods.isPopupMenu()) return;
    const int i = glyphAt (e.position, 3.0f);
    if (i < 0) return;
    const auto& r = runs[(size_t) glyphs[(size_t) i].run];
    const auto isWordChar = [&] (int k) { const auto c = r.text[glyphs[(size_t) k].start]; return ! CharacterFunctions::isWhitespace (c); };
    if (! isWordChar (i)) return;
    int a = i, b = i + 1;
    while (a > r.first && isWordChar (a - 1)) --a;
    while (b < r.first + r.count && isWordChar (b)) ++b;
    setSelection (a, b);
}
