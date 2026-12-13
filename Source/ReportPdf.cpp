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

namespace
{
    /** Shortened with "..." to fit `width` points. */
    String fit (String t, PFont f, float size, float width)
    {
        t = PdfWriter::toLatin1 (t);
        if (PdfWriter::textWidth (t, f, size) <= width) return t;
        while (t.length() > 1 && PdfWriter::textWidth (t + "...", f, size) > width)
            t = t.dropLastCharacters (1);
        return t.trimEnd() + "...";
    }

    /** The settings pages: changed parameters first, then all of them, in two
        columns, continuing onto as many pages as it takes. */
    struct SettingsPages
    {
        struct Item { String heading; const ParamSetting* p = nullptr; };
        std::vector<Item> items;
        static constexpr float rowH = 11.5f, size = 8.5f, top = margin + 46.0f;
        int rowsPerColumn = 1;

        SettingsPages (const PluginSettings& ps, float pageHeight)
        {
            rowsPerColumn = jmax (1, (int) ((pageHeight - 48.0f - top) / rowH));
            if (ps.params.empty()) return;
            const int changed = ps.numChanged();
            if (changed > 0)
            {
                items.push_back ({ "Changed from default (" + String (changed) + ")" });
                for (auto& p : ps.params) if (p.changed) items.push_back ({ {}, &p });
                items.push_back ({});   // a gap
            }
            items.push_back ({ "All parameters (" + String ((int) ps.params.size()) + ")" });
            for (auto& p : ps.params) items.push_back ({ {}, &p });
        }

        int pages() const { return items.empty() ? 0 : ((int) items.size() + 2 * rowsPerColumn - 1) / (2 * rowsPerColumn); }

        void draw (PdfWriter& pdf, const TestReport& r, int& page, int totalPages) const
        {
            const auto& ps = r.pluginSettings;
            const float W = pdf.getPageWidth(), colGap = 24.0f;
            const float colW = (W - 2 * margin - colGap) / 2;
            const float nameW = colW * 0.45f, valueW = colW * 0.29f, defW = colW - nameW - valueW - 8.0f;

            String sub = String ((int) ps.params.size()) + " parameters, " + String (ps.numChanged()) + " changed from default";
            if (ps.program.isNotEmpty()) sub = "Program \"" + ps.program + "\"  -  " + sub;
            if (ps.totalParameters > (int) ps.params.size()) sub << "  -  " << (ps.totalParameters - (int) ps.params.size()) << " MIDI controller stand-ins not listed";
            sub << ". Every test started from these.";
            bool anyNotAutomatable = false;
            bool anyReadOnly = false;
            for (auto& p : ps.params) { anyNotAutomatable |= ! p.automatable && ! p.readOnly; anyReadOnly |= p.readOnly; }
            if (anyNotAutomatable) sub << "  * not automatable";
            if (anyReadOnly) sub << "  (live) read-only, set by the plug-in as it plays";
            bool anySetForTest = false;
            for (auto& p : ps.params) anySetForTest |= p.setForTest;
            if (anySetForTest) sub << "  + set by TestRig for the external input, for the run only";

            size_t i = 0;
            for (int pg = 0; pg < pages(); ++pg)
            {
                pdf.newPage();
                ++page;
                pdf.text (margin, margin + 6.0f, PFont::helveticaBold, 18.0f, pg == 0 ? "Plug-in settings" : "Plug-in settings (continued)", ink);
                pdf.text (margin, margin + 24.0f, PFont::helvetica, 10.0f, fit (sub, PFont::helvetica, 10.0f, W - 2 * margin), dim);

                for (int col = 0; col < 2; ++col)
                {
                    const float x = margin + (float) col * (colW + colGap);
                    // column headings
                    pdf.text (x + 6.0f, top - 6.0f, PFont::helveticaBold, 7.5f, "PARAMETER", dim);
                    pdf.text (x + 6.0f + nameW, top - 6.0f, PFont::helveticaBold, 7.5f, "VALUE", dim);
                    pdf.text (x + 6.0f + nameW + valueW, top - 6.0f, PFont::helveticaBold, 7.5f, "DEFAULT", dim);
                    pdf.line (x, top - 3.0f, x + colW, top - 3.0f, 0.5f, rule);

                    for (int row = 0; row < rowsPerColumn && i < items.size(); ++row, ++i)
                    {
                        const float y = top + (float) (row + 1) * rowH - 2.5f;
                        auto& it = items[i];
                        if (it.p == nullptr)
                        {
                            if (it.heading.isNotEmpty())
                                pdf.text (x, y, PFont::helveticaBold, 9.0f, it.heading, ink);
                            continue;
                        }
                        const auto& p = *it.p;
                        const auto f = p.changed ? PFont::helveticaBold : PFont::helvetica;
                        if (p.changed)   // weight and a bar, not colour alone
                            pdf.fillRect ({ x, y - 7.5f, 2.5f, 9.0f }, Colour (0xff338ced));
                        pdf.text (x + 6.0f, y, f, size, fit (p.name + (p.isBypass && ! p.name.containsIgnoreCase ("bypass") ? " (bypass)" : "") + (p.readOnly ? " (live)" : p.automatable ? "" : " *") + (p.setForTest ? " +" : ""), f, size, nameW - 6.0f), ink);
                        pdf.text (x + 6.0f + nameW, y, f, size, fit (p.valueText, f, size, valueW - 6.0f), ink);
                        pdf.text (x + 6.0f + nameW + valueW, y, PFont::helvetica, size, fit (p.defaultText, PFont::helvetica, size, defW), dim);
                    }
                }
                footer (pdf, r, page, totalPages);
            }
        }
    };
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
        const SettingsPages settingsPages (r.pluginSettings, H);
        const int pages = textPages + settingsPages.pages() + (int) tabs.size();

        // ---- title page(s)
        pdf.newPage();
        pdf.text (margin, margin + 20.0f, PFont::helveticaBold, 22.0f, "TestRig report: " + r.plugin.name, ink);
        pdf.text (margin, margin + 42.0f, PFont::helvetica, 11.0f,
                  r.plugin.manufacturerName + "  -  version " + r.plugin.version + "  -  "
                  + (r.plugin.pluginFormatName == "AudioUnit" ? String ("Audio Unit") : r.plugin.pluginFormatName)
                  + (r.extInput.used ? " instrument, tested as an effect through its audio input" : r.isEffect ? " effect" : " instrument") + "  -  tested " + r.started.formatted ("%d %b %Y, %H:%M"), dim);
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

        // ---- the plug-in's settings as tested
        if (r.error.isEmpty())
            settingsPages.draw (pdf, r, page, pages);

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
