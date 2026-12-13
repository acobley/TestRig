#include "Views.h"
#include "ReportText.h"

using namespace juce;

namespace
{
    constexpr int rowHeight = 26;
}

SettingsView::SettingsView()
{
    changedOnly.setToggleState (true, dontSendNotification);
    changedOnly.onClick = [this] { refilter(); };
    addAndMakeVisible (changedOnly);

    search.setTextToShowWhenEmpty ("Search parameters", Theme::inkDim);
    search.setFont (Theme::font (14.0f));
    search.onTextChange = [this] { refilter(); };
    addAndMakeVisible (search);

    list.setRowHeight (rowHeight);
    list.setMultipleSelectionEnabled (true);   // shift/Cmd-click rows, then Copy takes just those
    list.setColour (ListBox::backgroundColourId, Theme::page);
    list.setColour (ListBox::outlineColourId, Theme::outline);
    list.setOutlineThickness (1);
    addAndMakeVisible (list);
    list.addMouseListener (this, true);
}

void SettingsView::setReport (std::shared_ptr<const TestReport> r)
{
    report = std::move (r);
    textSel.clear();
    const bool has = report != nullptr && report->error.isEmpty() && ! report->pluginSettings.params.empty();
    // changed only, when anything was changed
    changedOnly.setToggleState (has && report->pluginSettings.numChanged() > 0, dontSendNotification);
    search.setText ({}, false);
    for (auto* c : std::initializer_list<Component*> { &changedOnly, &search, &list })
        c->setVisible (has);
    refilter();
    repaint();
}

void SettingsView::refilter()
{
    shown.clear();
    if (report != nullptr)
    {
        const auto q = search.getText().trim();
        for (auto& p : report->pluginSettings.params)
        {
            if (changedOnly.getToggleState() && ! p.changed) continue;
            if (q.isNotEmpty() && ! p.name.containsIgnoreCase (q) && ! p.valueText.containsIgnoreCase (q)) continue;
            shown.push_back (&p);
        }
    }
    list.deselectAllRows();
    list.updateContent();
    list.repaint();
    repaint();
}

void SettingsView::resized()
{
    auto r = getLocalBounds().reduced (24, 20);
    r.removeFromTop (66);
    auto controls = r.removeFromTop (30);
    changedOnly.setBounds (controls.removeFromLeft (150));
    search.setBounds (controls.removeFromLeft (300).reduced (0, 1));
    r.removeFromTop (34);   // the column headings
    list.setBounds (r);
}

void SettingsView::paint (Graphics& g)
{
    SelectableText::Scope textScope (textSel, g);
    if (report == nullptr || report->error.isNotEmpty() || report->pluginSettings.params.empty())
    {
        paintEmpty (g, report == nullptr ? String ("Run the tests to see the plug-in's settings as they were tested.")
                                         : String ("The plug-in has no automatable parameters to list."));
        return;
    }

    g.fillAll (Theme::page);
    const auto& ps = report->pluginSettings;
    auto r = getLocalBounds().reduced (24, 20);
    textAreas.clear();

    g.setColour (Theme::ink);
    g.setFont (Theme::font (22.0f, true));
    SelectableText::drawText (g, "Plug-in settings as tested", r.removeFromTop (30), Justification::centredLeft);

    const int n = (int) ps.params.size(), changed = ps.numChanged();
    String sub;
    if (ps.program.isNotEmpty()) sub << "Program \"" << ps.program << "\"  -  ";
    sub << n << " parameter" << (n == 1 ? "" : "s") << ", " << changed << " changed from default";
    if (ps.totalParameters > n) sub << "  -  " << (ps.totalParameters - n) << " MIDI controller stand-ins not listed";
    sub << "  -  every test started from these, and they were put back afterwards";
    g.setColour (Theme::inkDim);
    g.setFont (Theme::font (13.5f));
    noteText (r.withHeight (22).toFloat(), sub);
    SelectableText::drawText (g, sub, r.removeFromTop (22), Justification::centredLeft);

    r.removeFromTop (14 + 30);
    // what the filter leaves, next to the controls
    SelectableText::drawText (g, String ((int) shown.size()) + " shown", r.withY (r.getY() - 30).withHeight (30).withTrimmedLeft (470), Justification::centredLeft);

    auto head = r.removeFromTop (34).withTrimmedLeft (14);
    const int w = head.getWidth();
    g.setColour (Theme::inkDim);
    g.setFont (Theme::font (13.0f, true));
    SelectableText::drawText (g, "Parameter", head.removeFromLeft (w * 45 / 100), Justification::centredLeft);
    SelectableText::drawText (g, "Value", head.removeFromLeft (w * 30 / 100), Justification::centredLeft);
    SelectableText::drawText (g, "Default", head, Justification::centredLeft);

    if (shown.empty())
    {
        g.setColour (Theme::inkDim);
        g.setFont (Theme::font (14.0f));
        SelectableText::drawText (g, "No parameter matches.", r.reduced (16), Justification::topLeft);
    }
}

void SettingsView::paintListBoxItem (int row, Graphics& g, int width, int height, bool selected)
{
    if (! isPositiveAndBelow (row, (int) shown.size())) return;
    const auto& p = *shown[(size_t) row];

    g.fillAll (selected ? Theme::raised : (row % 2 ? Theme::surface : Theme::page));
    if (p.changed)
    {
        // marked by weight and a bar, not colour alone
        g.setColour (Theme::series[0]);
        g.fillRect (0, 3, 4, height - 6);
    }

    auto r = Rectangle<int> (14, 0, width - 20, height);
    const int w = r.getWidth();
    g.setColour (Theme::ink);
    g.setFont (Theme::font (14.0f, p.changed));
    SelectableText::drawText (g, p.name + (p.isBypass && ! p.name.containsIgnoreCase ("bypass") ? "  (bypass)" : "") + (p.readOnly ? "  (read-only, live)" : p.automatable ? "" : "  (not automatable)") + (p.setForTest ? "  (set by TestRig for the external input)" : ""), r.removeFromLeft (w * 45 / 100).reduced (0, 0).withTrimmedRight (8), Justification::centredLeft, true);
    if (p.readOnly) g.setColour (Theme::inkDim);   // the plug-in's latest reading, not a setting
    SelectableText::drawText (g, p.valueText, r.removeFromLeft (w * 30 / 100).withTrimmedRight (8), Justification::centredLeft, true);
    g.setColour (Theme::inkDim);
    g.setFont (Theme::font (14.0f));
    SelectableText::drawText (g, p.defaultText + (p.changed ? "  (changed)" : ""), r, Justification::centredLeft, true);
}

int SettingsView::rowAt (const MouseEvent& e)
{
    const auto p = e.getEventRelativeTo (&list).getPosition();
    return jlimit (0, jmax (0, (int) shown.size() - 1), list.getRowContainingPosition (p.x, jlimit (0, list.getHeight() - 1, p.y)));
}

void SettingsView::mouseDown (const MouseEvent& e)
{
    dragFromRow = dragToRow = -1;
    if (e.eventComponent != this && list.isParentOf (e.eventComponent) && ! e.mods.isPopupMenu() && ! e.mods.isAnyModifierKeyDown() && ! shown.empty())
        dragFromRow = rowAt (e);
}

void SettingsView::mouseDrag (const MouseEvent& e)
{
    if (dragFromRow < 0 || ! e.mouseWasDraggedSinceMouseDown()) return;
    const int to = rowAt (e);
    if (to == dragToRow) return;
    dragToRow = to;
    list.selectRangeOfRows (dragFromRow, dragToRow);
}

void SettingsView::mouseUp (const MouseEvent&)
{
    // the row under the mouse-up may have just selected itself alone: put the range back
    if (dragFromRow >= 0 && dragToRow >= 0)
        list.selectRangeOfRows (dragFromRow, dragToRow, true);
    dragFromRow = dragToRow = -1;
}

void SettingsView::selectAllText()
{
    if (list.isVisible() && ! shown.empty())
        list.selectRangeOfRows (0, (int) shown.size() - 1);
}

String SettingsView::copyText() const
{
    if (report == nullptr || report->error.isNotEmpty() || report->pluginSettings.params.empty()) return {};
    // the rows shown (as filtered), or the selected ones if any are
    std::vector<const ParamSetting*> rows;
    const auto sel = list.getSelectedRows();
    for (int i = 0; i < sel.size(); ++i)
        if (isPositiveAndBelow (sel[i], (int) shown.size())) rows.push_back (shown[(size_t) sel[i]]);
    if (rows.empty()) rows = shown;
    return ReportText::paramTable (rows);
}

ReportView::TextSpot SettingsView::textAt (Point<int> p) const
{
    if (list.isVisible() && list.getBounds().contains (p))
    {
        const int row = list.getRowContainingPosition (p.x - list.getX(), p.y - list.getY());
        if (isPositiveAndBelow (row, (int) shown.size()))
            return { "Copy row", ReportText::paramTable ({ shown[(size_t) row] }).fromFirstOccurrenceOf ("\n", false, false).trimEnd() };
        return {};
    }
    return ReportView::textAt (p);
}
