#include "PluginPicker.h"

using namespace juce;

PluginPicker::PluginPicker (AudioPluginFormatManager& f, KnownPluginList& k, File pedal, PropertiesFile& s)
    : Thread ("Plug-in scan"), formats (f), known (k), deadMansPedal (std::move (pedal)), settings (s)
{
    extraFolders = StringArray::fromLines (settings.getValue ("extraVst3Folders"));
    extraFolders.removeEmptyStrings();

    kindTabs.addTab ("Instruments", Theme::surface, 0);
    kindTabs.addTab ("Effects", Theme::surface, 1);
    kindTabs.setCurrentTabIndex (0, false);
    addAndMakeVisible (kindTabs);
    kindTabs.setColour (TabbedButtonBar::tabTextColourId, Theme::inkDim);
    kindTabs.setColour (TabbedButtonBar::frontTextColourId, Theme::ink);
    // TabbedButtonBar has no change callback of its own: poll it cheaply
    struct TabWatcher final : public ChangeListener
    {
        explicit TabWatcher (PluginPicker& p) : owner (p) {}
        void changeListenerCallback (ChangeBroadcaster*) override
        {
            owner.showEffects = owner.kindTabs.getCurrentTabIndex() == 1;
            owner.search.setTextToShowWhenEmpty (owner.showEffects ? "Search effects" : "Search instruments", Theme::inkDim);
            owner.search.repaint();
            owner.list.deselectAllRows();
            owner.refresh();
        }
        PluginPicker& owner;
    };
    tabWatcher = std::make_unique<TabWatcher> (*this);
    kindTabs.addChangeListener (tabWatcher.get());

    search.setTextToShowWhenEmpty ("Search instruments", Theme::inkDim);
    search.onTextChange = [this] { refresh(); };
    addAndMakeVisible (search);

    list.setRowHeight (40);
    list.setColour (ListBox::backgroundColourId, Theme::surface);
    addAndMakeVisible (list);

    scanButton.setTooltip ("Look again for VST3 instruments and effects in the standard folders and your extra folders, "
                           "and every Audio Unit on the system");
    scanButton.onClick = [this] { scan(); };
    addAndMakeVisible (scanButton);

    foldersButton.setTooltip ("Extra folders to look for VST3s in, such as a DAW's own plug-in folder");
    foldersButton.onClick = [this] { showFoldersMenu(); };
    addAndMakeVisible (foldersButton);

    statusLine.setColour (Label::textColourId, Theme::inkDim);
    statusLine.setFont (Theme::font (11.5f));
    statusLine.setJustificationType (Justification::topLeft);
    statusLine.setMinimumHorizontalScale (0.8f);
    statusLine.setBorderSize ({ 0, 2, 0, 2 });
    addAndMakeVisible (statusLine);

    addButton.setTooltip ("Add one .vst3 or .component bundle from anywhere, such as a build folder");
    addButton.onClick = [this] { addFile(); };
    addAndMakeVisible (addButton);

    scanLabel.setColour (Label::textColourId, Theme::inkDim);
    scanLabel.setMinimumHorizontalScale (0.6f);
    addChildComponent (scanLabel);
    addChildComponent (progressBar);

    known.addChangeListener (this);
    refresh();
    updateStatus();
}

PluginPicker::~PluginPicker()
{
    known.removeChangeListener (this);
    kindTabs.removeChangeListener (tabWatcher.get());
    signalThreadShouldExit();
    stopThread (20000);
}

bool PluginPicker::isTestable (const PluginDescription& d)
{
    // VST3 and Audio Units; not an AU MIDI processor ('aumi'): no audio to test
    return (d.pluginFormatName == "VST3" || d.pluginFormatName == "AudioUnit")
        && ! (d.pluginFormatName == "AudioUnit" && d.fileOrIdentifier.contains ("/aumi,"));
}

String PluginPicker::formatTag (const PluginDescription& d)
{
    return d.pluginFormatName == "AudioUnit" ? "AU" : d.pluginFormatName;
}

void PluginPicker::refresh (bool restoreSelection)
{
    // rebuilding the list moves rows about: that's not the user choosing a
    // plug-in, so nothing here may load one
    const ScopedValueSetter<bool> svs (quiet, true);

    const auto previous = list.getSelectedRow() >= 0 && list.getSelectedRow() < shown.size()
                              ? shown[list.getSelectedRow()].fileOrIdentifier : String();
    const auto filter = search.getText().trim();

    shown.clear();
    for (auto& d : known.getTypes())
        if (d.isInstrument != showEffects && isTestable (d)
            && (filter.isEmpty() || d.name.containsIgnoreCase (filter) || d.manufacturerName.containsIgnoreCase (filter)))
            shown.add (d);

    // by name, then VST3 before AU for the same plug-in
    std::sort (shown.begin(), shown.end(), [] (auto& a, auto& b)
    {
        const int c = a.name.compareIgnoreCase (b.name);
        return c != 0 ? c < 0 : a.pluginFormatName.compare (b.pluginFormatName) > 0;
    });
    if (! restoreSelection)
        list.deselectAllRows();
    list.updateContent();
    list.repaint();

    if (restoreSelection && previous.isNotEmpty())
        select (previous, false);
}

void PluginPicker::select (const String& id, bool refreshIfMissing)
{
    // just added (Add, or the command line): the list hears of it
    // asynchronously, so bring it in now, or a later refresh would put the
    // old selection back and load that over it
    if (refreshIfMissing && std::none_of (shown.begin(), shown.end(), [&] (auto& d) { return d.fileOrIdentifier == id; }))
    {
        search.setText ({}, false);
        refresh (false);
    }

    for (auto& d : known.getTypes())
        if (d.fileOrIdentifier == id && d.isInstrument == showEffects && isTestable (d))
        {
            kindTabs.setCurrentTabIndex (d.isInstrument ? 0 : 1);   // refreshes, synchronously
            break;
        }

    for (int i = 0; i < shown.size(); ++i)
        if (shown[i].fileOrIdentifier == id)
        {
            list.selectRow (i, false, true);
            return;
        }
}

void PluginPicker::paintListBoxItem (int row, Graphics& g, int w, int h, bool selected)
{
    if (! isPositiveAndBelow (row, shown.size())) return;
    const auto& d = shown.getReference (row);

    if (selected)
    {
        g.setColour (Theme::series[0].withAlpha (0.35f));
        g.fillRect (0, 0, w, h);
    }

    // the format, as a tag on the right, so the VST3 and the AU of one plug-in tell apart
    const auto tag = formatTag (d);
    g.setFont (Theme::font (11.0f, true));
    const float tagW = GlyphArrangement::getStringWidth (g.getCurrentFont(), tag) + 12.0f;
    const auto tagBox = Rectangle<float> ((float) w - tagW - 8.0f, 6.0f, tagW, 16.0f);
    g.setColour (Theme::raised);
    g.fillRoundedRectangle (tagBox, 3.0f);
    g.setColour (Theme::inkDim);
    g.drawText (tag, tagBox, Justification::centred);

    g.setColour (Theme::ink);
    g.setFont (Theme::font (14.0f, true));
    g.drawText (d.name, 10, 4, w - 26 - (int) tagW, 18, Justification::centredLeft);
    g.setColour (Theme::inkDim);
    g.setFont (Theme::font (12.0f));
    const String where = d.pluginFormatName == "AudioUnit" ? d.category
                                                           : File (d.fileOrIdentifier).getParentDirectory().getFileName();
    g.drawText (d.manufacturerName + "  " + d.version + (where.isNotEmpty() ? "  -  " + where : String()),
                10, 21, w - 16, 15, Justification::centredLeft);
}

void PluginPicker::selectedRowsChanged (int row)
{
    if (! quiet && isPositiveAndBelow (row, shown.size()) && onChoose)
        onChoose (shown[row]);
}

//==============================================================================
void PluginPicker::scan()
{
    if (scanning) return;

    // drop plug-ins whose files have gone (a scan only ever adds)
    for (const auto& t : known.getTypes())
        if (! formats.doesPluginStillExist (t))
            known.removeType (t);

    scanning = true;
    threadProgress = 0;
    scanButton.setEnabled (false);
    foldersButton.setEnabled (false);
    addButton.setEnabled (false);
    statusLine.setText ("Scanning...", dontSendNotification);
    progressBar.setVisible (true);
    scanLabel.setVisible (true);
    startThread();
    startTimerHz (15);
}

void PluginPicker::run()
{
    // every format: VST3 in its standard folders and the extra ones; Audio
    // Units, where the folders are ignored and every registered component is listed
    auto result = PluginScan::scan (formats, known, extraFolders, true, deadMansPedal,
                                    [this] { return threadShouldExit(); },
                                    [this] (const String& format, const String& file, double fraction)
                                    {
                                        const ScopedLock sl (nameLock);
                                        scanningFormat = format;
                                        scanningName = file;
                                        threadProgress = fraction;
                                    });
    {
        const ScopedLock sl (nameLock);
        lastScan = std::move (result);
    }
    scanning = false;
}

void PluginPicker::timerCallback()
{
    progress = threadProgress.load();
    {
        const ScopedLock sl (nameLock);
        // an AU's "file" is its identifier, e.g. AudioUnit:Synths/aumu,NTWS,KORG
        const auto shortName = scanningName.startsWith ("AudioUnit:") ? scanningName.fromLastOccurrenceOf ("/", false, false)
                                                                     : File::createFileWithoutCheckingPath (scanningName).getFileNameWithoutExtension();
        scanLabel.setText ("Scanning " + scanningFormat + ": " + shortName, dontSendNotification);
    }

    if (scanning)
        return;

    stopTimer();
    stopThread (1000);
    progressBar.setVisible (false);
    scanLabel.setVisible (false);
    scanButton.setEnabled (true);
    foldersButton.setEnabled (true);
    addButton.setEnabled (true);
    refresh();
    updateStatus();
    if (onListChanged) onListChanged();
}

void PluginPicker::updateStatus()
{
    std::optional<PluginScan::Result> scanResult;
    {
        const ScopedLock sl (nameLock);
        scanResult = lastScan;
    }

    String line = PluginScan::countText (known);
    String tip;
    if (scanResult.has_value())
    {
        const auto& r = *scanResult;
        line << ". Scanned " << r.folders.size() << (r.folders.size() == 1 ? " VST3 folder" : " VST3 folders")
            #if JUCE_MAC
             << " and the Audio Units"
            #endif
             << (r.failed.isEmpty() ? String (", nothing failed")
                                    : ", " + String (r.failed.size()) + " couldn't be scanned")
             << (r.skipped.isEmpty() ? String() : ", " + String (r.skipped.size()) + " skipped")
             << ". Hover for details.";
        tip = PluginScan::detailText (r);
    }
    else
    {
        line << " known. Scan looks again; hover for the folders.";
        PluginScan::Result folders;
        if (auto* vst3 = [this]() -> AudioPluginFormat* { for (auto* f : formats.getFormats()) if (f->getName() == "VST3") return f; return nullptr; }())
        {
            const auto path = PluginScan::vst3Folders (*vst3, extraFolders);
            for (int i = 0; i < path.getNumPaths(); ++i)
                folders.folders.add (path.getRawString (i));
        }
        folders.skipped = known.getBlacklistedFiles();
        tip = PluginScan::detailText (folders).upToFirstOccurrenceOf ("Nothing failed", false, false).trimEnd();
        if (! folders.skipped.isEmpty())
            tip << "\n" << PluginScan::detailText (folders).fromFirstOccurrenceOf ("Skipped", true, false);
    }
    statusLine.setText (line, dontSendNotification);
    statusLine.setTooltip (tip);
}

void PluginPicker::setExtraFolders (const StringArray& folders)
{
    extraFolders = folders;
    extraFolders.removeEmptyStrings();
    extraFolders.removeDuplicates (true);
    settings.setValue ("extraVst3Folders", extraFolders.joinIntoString ("\n"));
    settings.saveIfNeeded();
    updateStatus();
}

void PluginPicker::showFoldersMenu()
{
    PopupMenu m;
    m.addSectionHeader ("Extra VST3 folders (click one to remove it)");
    if (extraFolders.isEmpty())
        m.addItem ("None yet", false, false, [] {});
    for (auto& f : extraFolders)
        m.addItem (f, true, true, [this, f]
        {
            auto copy = extraFolders;
            copy.removeString (f);
            setExtraFolders (copy);
        });
    m.addSeparator();
    m.addItem ("Add a folder...", [this]
    {
        chooser = std::make_unique<FileChooser> ("Choose a folder of VST3 plug-ins", File());
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                              [this] (const FileChooser& fc)
        {
            const auto dir = fc.getResult();
            if (dir == File() || ! dir.isDirectory()) return;
            auto copy = extraFolders;
            copy.add (dir.getFullPathName());
            setExtraFolders (copy);
            scan();
        });
    });

   #if JUCE_WINDOWS
    // DAWs that keep VST3s of their own outside the standard folders
    StringArray suggestions;
    const auto programFiles = File::getSpecialLocation (File::globalApplicationsDirectory);
    for (auto& daw : programFiles.getChildFile ("Steinberg").findChildFiles (File::findDirectories, false))
        if (daw.getChildFile ("VST3").isDirectory())
            suggestions.add (daw.getChildFile ("VST3").getFullPathName());
    for (auto* sub : { "Cakewalk\\VST3", "Cakewalk\\Shared Plugins" })
        if (programFiles.getChildFile (sub).isDirectory())
            suggestions.add (programFiles.getChildFile (sub).getFullPathName());
    bool header = false;
    for (auto& s : suggestions)
        if (! extraFolders.contains (s, true))
        {
            if (! header) { m.addSeparator(); m.addSectionHeader ("Found on this PC"); header = true; }
            m.addItem ("Add " + s, [this, s]
            {
                auto copy = extraFolders;
                copy.add (s);
                setExtraFolders (copy);
                scan();
            });
        }
   #endif

    m.addSeparator();
    m.addItem ("Show the folders searched...", [this]
    {
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Plug-in folders", statusLine.getTooltip());
    });
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (foldersButton));
}

void PluginPicker::addFile()
{
    chooser = std::make_unique<FileChooser> ("Choose a VST3 or Audio Unit instrument or effect", File(), "*.vst3;*.component");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectDirectories,
                          [this] (const FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (file == File()) return;

        OwnedArray<PluginDescription> found;
        for (auto* f : formats.getFormats())
            if (f->fileMightContainThisPluginType (file.getFullPathName()))
                known.scanAndAddFile (file.getFullPathName(), true, found, *f);
        for (int i = found.size(); --i >= 0;)
            if (! isTestable (*found[i]))
                found.remove (i);

        // the instrument if there is one, else the first effect
        const PluginDescription* inst = found.isEmpty() ? nullptr : found[0];
        for (auto* d : found) if (d->isInstrument) { inst = d; break; }

        if (inst == nullptr)
        {
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Couldn't load it",
                                              file.getFileName() + " couldn't be loaded as a VST3 or an Audio Unit.");
            return;
        }

        search.clear();
        refresh();
        select (inst->fileOrIdentifier);
        if (onListChanged) onListChanged();
    });
}

void PluginPicker::paintOverChildren (Graphics& g)
{
    if (shown.isEmpty() && ! scanning)
    {
        g.setColour (Theme::inkDim);
        g.setFont (Theme::font (13.0f));
        const String kind (showEffects ? "effects" : "instruments");
        g.drawFittedText (known.getNumTypes() == 0 ? "No plug-ins yet: press Scan, or Add one .vst3 or .component directly."
                                                   : "No " + kind + (search.isEmpty() ? " found." : " match."),
                          list.getBounds().reduced (14), Justification::centred, 4);
    }
}

void PluginPicker::resized()
{
    auto r = getLocalBounds();
    auto buttons = r.removeFromBottom (28);
    const int third = (buttons.getWidth() - 12) / 3;
    scanButton.setBounds (buttons.removeFromLeft (third));
    buttons.removeFromLeft (6);
    foldersButton.setBounds (buttons.removeFromLeft (third));
    buttons.removeFromLeft (6);
    addButton.setBounds (buttons);
    r.removeFromBottom (4);
    statusLine.setBounds (r.removeFromBottom (30));
    r.removeFromBottom (2);

    kindTabs.setBounds (r.removeFromTop (30));
    r.removeFromTop (6);
    search.setBounds (r.removeFromTop (26));
    r.removeFromTop (6);
    list.setBounds (r);

    auto overlay = r.withSizeKeepingCentre (r.getWidth() - 20, 50);
    scanLabel.setBounds (overlay.removeFromTop (22));
    progressBar.setBounds (overlay.removeFromTop (20));
}
