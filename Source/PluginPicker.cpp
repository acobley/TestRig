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
    loadExtInputs();
    refresh();
    updateStatus();
    queueProbes();
}

PluginPicker::~PluginPicker()
{
    probeTimer.stopTimer();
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
        if (isTestable (d) && (d.isInstrument != showEffects || (showEffects && extInputOf (d).has_value()))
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

void PluginPicker::select (const String& id, bool refreshIfMissing, bool asEffect)
{
    // which tab it belongs on: an effect's, or an instrument's unless it's
    // wanted as an effect (and has an input to be one)
    const auto tabFor = [&] (const PluginDescription& d)
    {
        return ! d.isInstrument || (asEffect && extInputOf (d).has_value());
    };
    const auto rowHere = [&]
    {
        for (int i = 0; i < shown.size(); ++i)
            if (shown[i].fileOrIdentifier == id && (! refreshIfMissing || tabFor (shown[i]) == showEffects))
                return i;
        return -1;
    };

    // just added (Add, or the command line): the list hears of it
    // asynchronously, so bring it in now, or a later refresh would put the
    // old selection back and load that over it
    if (refreshIfMissing && rowHere() < 0)
    {
        search.setText ({}, false);
        refresh (false);
    }

    if (refreshIfMissing)
        for (auto& d : known.getTypes())
            if (d.fileOrIdentifier == id && isTestable (d))
            {
                if (tabFor (d) != showEffects)
                    kindTabs.setCurrentTabIndex (tabFor (d) ? 1 : 0);   // refreshes, synchronously
                break;
            }

    if (const int i = rowHere(); i >= 0)
        list.selectRow (i, false, true);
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

    // an instrument on the Effects tab: tested through its audio input
    float extraW = 0;
    if (showEffects && d.isInstrument)
    {
        const String kind = String ("Instrument ") + String::fromUTF8 ("\xc2\xb7") + " ext in";
        extraW = GlyphArrangement::getStringWidth (g.getCurrentFont(), kind) + 12.0f;
        const auto box = Rectangle<float> (tagBox.getX() - extraW - 6.0f, 6.0f, extraW, 16.0f);
        g.setColour (Theme::series[2].withAlpha (0.25f));
        g.fillRoundedRectangle (box, 3.0f);
        g.setColour (Theme::ink);
        g.drawText (kind, box, Justification::centred);
        extraW += 6.0f;
    }

    g.setColour (Theme::ink);
    g.setFont (Theme::font (14.0f, true));
    g.drawText (d.name, 10, 4, w - 26 - (int) tagW - (int) extraW, 18, Justification::centredLeft);
    g.setColour (Theme::inkDim);
    g.setFont (Theme::font (12.0f));
    String where = d.pluginFormatName == "AudioUnit" ? d.category
                                                     : File (d.fileOrIdentifier).getParentDirectory().getFileName();
    if (showEffects && d.isInstrument)
        if (const auto e = extInputOf (d); e.has_value())
            where = "input \"" + (e->busName.isNotEmpty() ? e->busName : String ("audio in")) + "\", note held";
    g.drawText (d.manufacturerName + "  " + d.version + (where.isNotEmpty() ? "  -  " + where : String()),
                10, 21, w - 16, 15, Justification::centredLeft);
}

void PluginPicker::selectedRowsChanged (int row)
{
    if (! quiet && isPositiveAndBelow (row, shown.size()) && onChoose)
        onChoose (shown[row], showEffects && shown[row].isInstrument);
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
    queueProbes();
    if (onListChanged) onListChanged();
}

//==============================================================================
std::optional<ExtInput::CacheEntry> PluginPicker::extInputOf (const PluginDescription& d) const
{
    switch (ExtInput::fromDescription (d))
    {
        case ExtInput::Known::no: return std::nullopt;
        case ExtInput::Known::yes:
        {
            // the bus name, if a load found it
            if (auto it = extInputs.find (ExtInput::cacheKey (d)); it != extInputs.end() && it->second.hasInput)
                return it->second;
            ExtInput::CacheEntry e;
            e.hasInput = true;
            e.channels = d.numInputChannels;
            return e;
        }
        case ExtInput::Known::unknown: break;
    }
    if (auto it = extInputs.find (ExtInput::cacheKey (d)); it != extInputs.end() && it->second.hasInput)
        return it->second;
    return std::nullopt;
}

void PluginPicker::noteExtInput (const PluginDescription& d, const ExtInput::CacheEntry& e)
{
    const auto key = ExtInput::cacheKey (d);
    auto it = extInputs.find (key);
    const bool changed = it == extInputs.end() || it->second.hasInput != e.hasInput || it->second.busName != e.busName;
    extInputs[key] = e;
    if (! changed) return;
    saveExtInputs();
    if (showEffects) refresh();
}

void PluginPicker::loadExtInputs()
{
    extInputs.clear();
    for (auto& line : StringArray::fromLines (settings.getValue ("extInputs")))
        if (auto e = ExtInput::decode (line.fromFirstOccurrenceOf ("\t", false, false)); e.has_value() && line.containsChar ('\t'))
            extInputs[line.upToFirstOccurrenceOf ("\t", false, false)] = *e;

    // a probe that never came back crashed the app: don't try that one again
    const auto crashed = settings.getValue ("extInputProbing");
    if (crashed.isNotEmpty())
    {
        extInputs[crashed] = {};
        settings.removeValue ("extInputProbing");
        saveExtInputs();
    }
}

void PluginPicker::saveExtInputs()
{
    StringArray lines;
    for (auto& [key, e] : extInputs)
        lines.add (key + "\t" + ExtInput::encode (e));
    settings.setValue ("extInputs", lines.joinIntoString ("\n"));
    settings.saveIfNeeded();
}

void PluginPicker::queueProbes()
{
    probeQueue.clear();
    for (auto& d : known.getTypes())
        if (isTestable (d) && ExtInput::fromDescription (d) == ExtInput::Known::unknown
            && extInputs.find (ExtInput::cacheKey (d)) == extInputs.end())
            probeQueue.add (d.fileOrIdentifier + "\n" + d.pluginFormatName);
    if (! probeQueue.isEmpty())
        probeTimer.startTimer (400);
}

void PluginPicker::probeNext()
{
    // not while scanning or testing (the picker is disabled during a run)
    if (scanning || ! isEnabled())
        return;
    if (probeQueue.isEmpty())
    {
        probeTimer.stopTimer();
        return;
    }

    const auto item = probeQueue[0];
    probeQueue.remove (0);
    const auto id = item.upToFirstOccurrenceOf ("\n", false, false);
    const auto format = item.fromFirstOccurrenceOf ("\n", false, false);
    for (auto& d : known.getTypes())
        if (d.fileOrIdentifier == id && d.pluginFormatName == format)
        {
            const auto key = ExtInput::cacheKey (d);
            if (extInputs.find (key) != extInputs.end()) break;
            settings.setValue ("extInputProbing", key);
            settings.saveIfNeeded();
            const auto e = PluginScan::probeExtInput (formats, d);
            settings.removeValue ("extInputProbing");
            noteExtInput (d, e.value_or (ExtInput::CacheEntry {}));
            settings.saveIfNeeded();
            break;
        }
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
