#pragma once

#include <juce_graphics/juce_graphics.h>
#include <string>

//==============================================================================
/** A small PDF 1.4 writer: pages of text and pictures, nothing else. JUCE has
    none, and this needs no other library, so it builds wherever TestRig does.

    Coordinates are in points from the page's top-left corner (PDF's own run
    from the bottom-left; this turns them round). Text uses the standard
    Type 1 fonts every PDF reader has, so nothing is embedded; characters
    outside Latin-1 become ASCII look-alikes. Pictures are stored as
    zlib-compressed RGB.
*/
class PdfWriter
{
public:
    enum class Font { helvetica, helveticaBold, courier };

    /** A4 landscape by default. */
    explicit PdfWriter (float pageWidth = 842.0f, float pageHeight = 595.0f);

    float getPageWidth() const  { return width; }
    float getPageHeight() const { return height; }

    void newPage();
    int getNumPages() const { return (int) pages.size(); }

    void text (float x, float baselineY, Font, float size, const juce::String&, juce::Colour = juce::Colours::black);
    void fillRect (juce::Rectangle<float>, juce::Colour);
    void line (float x1, float y1, float x2, float y2, float thickness, juce::Colour);

    /** Draws the image as large as fits in `area`, keeping its shape, centred. */
    void image (const juce::Image&, juce::Rectangle<float> area);

    /** Width of a string in points (Courier exactly, Helvetica roughly). */
    static float textWidth (const juce::String&, Font, float size);

    /** The text as the PDF will show it: Latin-1, with look-alikes for the rest. */
    static juce::String toLatin1 (const juce::String&);

    bool writeTo (juce::OutputStream&) const;
    bool writeTo (const juce::File&) const;

private:
    struct Picture { int width, height; juce::MemoryBlock compressedRgb; };
    struct Page { std::string content; std::vector<int> pictures; };   // content: raw bytes (Latin-1 text)

    float width, height;
    std::vector<Page> pages;
    std::vector<Picture> pictures;

    Page& current();
};
