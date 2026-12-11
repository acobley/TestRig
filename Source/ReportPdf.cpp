#include "ReportPdf.h"
#include "ReportText.h"
#include "PdfWriter.h"
#include "Theme.h"

using namespace juce;

namespace
{
    using PFont = PdfWriter::Font;

    constexpr float margin = 40.0f;
    constexpr float textSize = 8.5f, leading = 11.0f;   // the Courier summary
    const Colour ink (0xff1a1a1a), dim (0xff6b6b6b), rule (0xffd0d0d0);

    /** Splits the summary into lines no wider than `chars`, continuing a
        wrapped line indented like the one it came from. */
    StringArray wrap (const String& text, int chars)
    {
        StringArray out;
        for (auto line : StringArray::fromLines (text))   // split first: toLatin1 drops line breaks
        {
            line = PdfWriter::toLatin1 (line);
            const int indent = line.length() - line.trimStart().length();
            const String pad = String::repeatedString (" ", jmin (indent + 4, chars / 3));
            while (line.length() > chars)
            {
                int cut = line.substring (0, chars).lastIndexOfChar (' ');
                if (cut <= indent + 8) cut = chars;
                out.add (line.substring (0, cut));
                line = pad + line.substring (cut).trimStart();
            }
            out.add (line);
        }
        return out;
    }

    void badge (PdfWriter& pdf, float x, float y, const String& label, Verdict v)
    {
        const auto fill = v == Verdict::notRun ? Colour (0xffbdbdbd) : Theme::verdictColour (v);
        const float w = PdfWriter::textWidth (label, PFont::helveticaBold, 11.0f) + 16.0f;
        pdf.fillRect ({ x, y, w, 18.0f }, fill);
        pdf.text (x + 8.0f, y + 13.0f, PFont::helveticaBold, 11.0f, label,
                  fill.getPerceivedBrightness() > 0.6f ? Colours::black : Colours::white);
    }

    void footer (PdfWriter& pdf, const TestReport& r, int page, int pages)
    {
        const float y = pdf.getPageHeight() - 22.0f;
        pdf.line (margin, y - 12.0f, pdf.getPageWidth() - margin, y - 12.0f, 0.5f, rule);
        pdf.text (margin, y, PFont::helvetica, 8.0f,
                  "TestRig report: " + r.plugin.name + "  -  " + r.started.formatted ("%Y-%m-%d %H:%M"), dim);
        const String n = "Page " + String (page) + " of " + String (pages);
        pdf.text (pdf.getPageWidth() - margin - PdfWriter::textWidth (n, PFont::helvetica, 8.0f), y, PFont::helvetica, 8.0f, n, dim);
    }
}

namespace ReportPdf
{
    bool write (const TestReport& r, const std::vector<Page>& tabs, const File& file)
    {
        PdfWriter pdf;
        const float W = pdf.getPageWidth(), H = pdf.getPageHeight();
        const int chars = (int) ((W - 2 * margin) / (0.6f * textSize));

        // the text summary, without its first line (the title says it)
        auto lines = wrap (ReportText::make (r).fromFirstOccurrenceOf ("\n", false, false).trimEnd(), chars);

        const float firstTop = 150.0f, laterTop = margin + 10.0f, bottom = H - 48.0f;
        const int firstLines = (int) ((bottom - firstTop) / leading), laterLines = (int) ((bottom - laterTop) / leading);
        const int textPages = lines.size() <= firstLines ? 1 : 1 + (lines.size() - firstLines + laterLines - 1) / laterLines;
        const int pages = textPages + (int) tabs.size();

        // ---- title page(s)
        pdf.newPage();
        pdf.text (margin, margin + 20.0f, PFont::helveticaBold, 22.0f, "TestRig report: " + r.plugin.name, ink);
        pdf.text (margin, margin + 42.0f, PFont::helvetica, 11.0f,
                  r.plugin.manufacturerName + "  -  version " + r.plugin.version + "  -  "
                  + (r.plugin.pluginFormatName == "AudioUnit" ? String ("Audio Unit") : r.plugin.pluginFormatName)
                  + (r.isEffect ? " effect" : " instrument") + "  -  tested " + r.started.formatted ("%d %b %Y, %H:%M"), dim);
        badge (pdf, margin, margin + 56.0f, r.error.isNotEmpty() ? String ("COULD NOT RUN") : "OVERALL: " + verdictName (r.overall()),
               r.error.isNotEmpty() ? Verdict::fail : r.overall());
        pdf.line (margin, firstTop - 22.0f, W - margin, firstTop - 22.0f, 0.5f, rule);

        int page = 1, row = 0;
        float y = firstTop;
        for (auto& l : lines)
        {
            const int perPage = page == 1 ? firstLines : laterLines;
            if (row == perPage)
            {
                footer (pdf, r, page, pages);
                pdf.newPage();
                ++page; row = 0; y = laterTop;
            }
            pdf.text (margin, y, PFont::courier, textSize, l, ink);
            y += leading;
            ++row;
        }
        footer (pdf, r, page, pages);

        // ---- one page per tab
        for (auto& t : tabs)
        {
            pdf.newPage();
            ++page;
            pdf.text (margin, margin + 6.0f, PFont::helveticaBold, 18.0f, t.title, ink);
            float x = margin + PdfWriter::textWidth (t.title, PFont::helveticaBold, 18.0f) + 14.0f;
            if (t.verdict != Verdict::notRun)
                badge (pdf, x, margin - 8.0f, verdictName (t.verdict), t.verdict);

            float top = margin + 18.0f;
            if (t.summary.isNotEmpty())
            {
                // one line, shortened to fit
                auto s = PdfWriter::toLatin1 (t.summary);
                if (PdfWriter::textWidth (s, PFont::helvetica, 10.0f) > W - 2 * margin)
                {
                    while (s.length() > 10 && PdfWriter::textWidth (s + "...", PFont::helvetica, 10.0f) > W - 2 * margin)
                        s = s.dropLastCharacters (1);
                    s = s.trimEnd() + "...";
                }
                pdf.text (margin, top + 10.0f, PFont::helvetica, 10.0f, s, dim);
                top += 18.0f;
            }

            pdf.image (t.picture, { margin, top + 6.0f, W - 2 * margin, H - 48.0f - top - 10.0f });
            footer (pdf, r, page, pages);
        }

        return pdf.writeTo (file);
    }
}
