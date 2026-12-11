#include "PdfWriter.h"
#include <cstdio>

using namespace juce;

namespace
{
    std::string num (double v)
    {
        char buf[32];
        std::snprintf (buf, sizeof (buf), "%.2f", v);
        std::string s (buf);
        // trim "12.50" to "12.5" and "12.00" to "12"
        while (! s.empty() && s.back() == '0') s.pop_back();
        if (! s.empty() && s.back() == '.') s.pop_back();
        return s == "-0" ? "0" : s;
    }

    std::string rgb (Colour c, const char* op)
    {
        return num (c.getFloatRed()) + " " + num (c.getFloatGreen()) + " " + num (c.getFloatBlue()) + " " + op + "\n";
    }

    /** One Latin-1 character as a PDF string byte, escaped where it must be. */
    void appendPdfChar (std::string& out, juce_wchar c)
    {
        if (c == '(' || c == ')' || c == '\\') { out += '\\'; out += (char) c; }
        else out += (char) (unsigned char) c;
    }

    const char* fontName (PdfWriter::Font f)
    {
        switch (f)
        {
            case PdfWriter::Font::helveticaBold: return "/F2";
            case PdfWriter::Font::courier:       return "/F3";
            case PdfWriter::Font::helvetica:     break;
        }
        return "/F1";
    }
}

PdfWriter::PdfWriter (float w, float h) : width (w), height (h) {}

void PdfWriter::newPage()            { pages.emplace_back(); }
PdfWriter::Page& PdfWriter::current() { if (pages.empty()) newPage(); return pages.back(); }

String PdfWriter::toLatin1 (const String& s)
{
    String out;
    for (auto p = s.getCharPointer(); ! p.isEmpty();)
    {
        const juce_wchar c = p.getAndAdvance();
        if (c == '\t')                                 out << "    ";
        else if ((c >= 0x20 && c < 0x7f) || (c >= 0xa0 && c <= 0xff)) out << String::charToString (c);
        else switch (c)
        {
            case 0x2013: case 0x2014: case 0x2212: out << "-";   break;   // dashes, minus
            case 0x2018: case 0x2019:              out << "'";   break;
            case 0x201c: case 0x201d:              out << "\"";  break;
            case 0x2026:                           out << "..."; break;
            case 0x2713: case 0x2714:              out << "ok";  break;   // check marks
            case 0x2717: case 0x2718: case 0x00d7: out << "x";   break;
            case 0x2192:                           out << "->";  break;
            case 0x2264:                           out << "<=";  break;
            case 0x2265:                           out << ">=";  break;
            case 0x2248:                           out << "~";   break;
            case '\r': case '\n':                                break;
            default:                               out << "?";   break;
        }
    }
    return out;
}

float PdfWriter::textWidth (const String& s, Font f, float size)
{
    const auto t = toLatin1 (s);
    if (f == Font::courier)
        return 0.6f * size * (float) t.length();

    // Helvetica, roughly: good enough to centre or right-align a heading
    float units = 0;
    for (auto p = t.getCharPointer(); ! p.isEmpty();)
    {
        const auto c = p.getAndAdvance();
        if (c == ' ' || c == 'i' || c == 'l' || c == 'j' || c == '.' || c == ',' || c == ':' || c == '\'') units += 0.278f;
        else if (c == 'f' || c == 't' || c == 'r' || c == '(' || c == ')' || c == '-' || c == '/')         units += 0.333f;
        else if (c == 'm' || c == 'w' || c == 'M' || c == 'W')                                              units += 0.85f;
        else if (CharacterFunctions::isUpperCase (c))                                                       units += 0.68f;
        else                                                                                                units += 0.556f;
    }
    return units * size * (f == Font::helveticaBold ? 1.05f : 1.0f);
}

void PdfWriter::text (float x, float y, Font f, float size, const String& s, Colour colour)
{
    auto& c = current().content;
    c += "BT\n" + rgb (colour, "rg") + fontName (f) + " " + num (size) + " Tf\n"
       + num (x) + " " + num (height - y) + " Td\n(";
    const auto t = toLatin1 (s);
    for (auto p = t.getCharPointer(); ! p.isEmpty();)
        appendPdfChar (c, p.getAndAdvance());
    c += ") Tj\nET\n";
}

void PdfWriter::fillRect (Rectangle<float> r, Colour colour)
{
    current().content += rgb (colour, "rg") + num (r.getX()) + " " + num (height - r.getBottom()) + " "
                       + num (r.getWidth()) + " " + num (r.getHeight()) + " re f\n";
}

void PdfWriter::line (float x1, float y1, float x2, float y2, float thickness, Colour colour)
{
    current().content += rgb (colour, "RG") + num (thickness) + " w " + num (x1) + " " + num (height - y1) + " m "
                       + num (x2) + " " + num (height - y2) + " l S\n";
}

void PdfWriter::image (const Image& img, Rectangle<float> area)
{
    if (! img.isValid() || area.isEmpty()) return;

    // RGB rows, top row first (as PDF images are), zlib-compressed
    Picture pic { img.getWidth(), img.getHeight(), {} };
    {
        MemoryOutputStream mo (pic.compressedRgb, false);
        GZIPCompressorOutputStream z (mo, 6);   // windowBits 0: zlib format, as /FlateDecode wants
        const Image::BitmapData px (img, Image::BitmapData::readOnly);
        HeapBlock<uint8> row ((size_t) pic.width * 3);
        for (int y = 0; y < pic.height; ++y)
        {
            for (int x = 0; x < pic.width; ++x)
            {
                const auto c = px.getPixelColour (x, y);
                row[(size_t) x * 3]     = c.getRed();
                row[(size_t) x * 3 + 1] = c.getGreen();
                row[(size_t) x * 3 + 2] = c.getBlue();
            }
            z.write (row.get(), (size_t) pic.width * 3);
        }
        z.flush();
    }

    const int index = (int) pictures.size();
    pictures.push_back (std::move (pic));

    // as large as fits, keeping its shape
    const float scale = jmin (area.getWidth() / (float) img.getWidth(), area.getHeight() / (float) img.getHeight());
    const auto r = Rectangle<float> ((float) img.getWidth() * scale, (float) img.getHeight() * scale).withCentre (area.getCentre());

    auto& page = current();
    page.pictures.push_back (index);
    page.content += "q " + num (r.getWidth()) + " 0 0 " + num (r.getHeight()) + " " + num (r.getX()) + " "
                  + num (height - r.getBottom()) + " cm /Im" + std::to_string (index) + " Do Q\n";
}

//==============================================================================
bool PdfWriter::writeTo (OutputStream& out) const
{
    // Objects: 1 catalog, 2 page tree, 3-5 fonts, then each picture, then
    // each page's content stream and page object.
    std::vector<int64> offsets;   // offsets[n - 1] = where object n starts
    const auto start = out.getPosition();
    bool ok = true;
    const auto write = [&] (const std::string& s) { ok = out.write (s.data(), s.size()) && ok; };
    const auto begin = [&] (int n)
    {
        if ((int) offsets.size() < n) offsets.resize ((size_t) n, 0);
        offsets[(size_t) n - 1] = out.getPosition() - start;
        write (std::to_string (n) + " 0 obj\n");
    };

    const int firstPicture = 6;
    const int firstPage = firstPicture + (int) pictures.size();
    const auto contentObj = [&] (size_t p) { return firstPage + 2 * (int) p; };
    const auto pageObj    = [&] (size_t p) { return firstPage + 2 * (int) p + 1; };
    const size_t numPages = jmax ((size_t) 1, pages.size());

    write ("%PDF-1.4\n%\xe2\xe3\xcf\xd3\n");   // the second line marks it as binary

    begin (1);
    write ("<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");

    begin (2);
    std::string kids;
    for (size_t p = 0; p < numPages; ++p) kids += std::to_string (pageObj (p)) + " 0 R ";
    write ("<< /Type /Pages /Count " + std::to_string (numPages) + " /Kids [ " + kids + "] >>\nendobj\n");

    const char* fonts[] { "Helvetica", "Helvetica-Bold", "Courier" };
    for (int i = 0; i < 3; ++i)
    {
        begin (3 + i);
        write (std::string ("<< /Type /Font /Subtype /Type1 /BaseFont /") + fonts[i] + " /Encoding /WinAnsiEncoding >>\nendobj\n");
    }

    for (size_t i = 0; i < pictures.size(); ++i)
    {
        const auto& pic = pictures[i];
        begin (firstPicture + (int) i);
        write ("<< /Type /XObject /Subtype /Image /Width " + std::to_string (pic.width) + " /Height " + std::to_string (pic.height)
               + " /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /FlateDecode /Length "
               + std::to_string (pic.compressedRgb.getSize()) + " >>\nstream\n");
        ok = out.write (pic.compressedRgb.getData(), pic.compressedRgb.getSize()) && ok;
        write ("\nendstream\nendobj\n");
    }

    for (size_t p = 0; p < numPages; ++p)
    {
        const std::string content = p < pages.size() ? pages[p].content : std::string();
        begin (contentObj (p));
        write ("<< /Length " + std::to_string (content.size()) + " >>\nstream\n");
        write (content);
        write ("\nendstream\nendobj\n");

        std::string xobjects;
        if (p < pages.size())
            for (int i : pages[p].pictures)
                xobjects += "/Im" + std::to_string (i) + " " + std::to_string (firstPicture + i) + " 0 R ";

        begin (pageObj (p));
        write ("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + num (width) + " " + num (height) + "]"
               " /Resources << /Font << /F1 3 0 R /F2 4 0 R /F3 5 0 R >>"
               + (xobjects.empty() ? std::string() : " /XObject << " + xobjects + ">>")
               + " >> /Contents " + std::to_string (contentObj (p)) + " 0 R >>\nendobj\n");
    }

    // cross-reference table: every entry exactly 20 bytes
    const auto xref = out.getPosition() - start;
    write ("xref\n0 " + std::to_string (offsets.size() + 1) + "\n0000000000 65535 f \n");
    for (auto o : offsets)
    {
        char buf[32];
        std::snprintf (buf, sizeof (buf), "%010lld 00000 n \n", (long long) o);
        write (buf);
    }
    write ("trailer\n<< /Size " + std::to_string (offsets.size() + 1) + " /Root 1 0 R >>\nstartxref\n"
           + std::to_string (xref) + "\n%%EOF\n");

    return ok;
}

bool PdfWriter::writeTo (const File& file) const
{
    TemporaryFile temp (file);
    {
        FileOutputStream out (temp.getFile());
        if (! out.openedOk() || ! writeTo (out))
            return false;
        out.flush();
    }
    return temp.overwriteTargetFileWithTemporary();
}
