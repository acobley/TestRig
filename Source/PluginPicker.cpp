#include "PluginPicker.h"

using namespace juce;

PluginPicker::PluginPicker (AudioPluginFormatManager& f, KnownPluginList& k, File pedal)
    : Thread ("Plug-in scan"), formats (f), known (k), deadMansPedal (std::move (pedal))
{
    search.setTextToShowWhenEmpty ("Search instruments", Theme::inkDim);
    search.onTextChange = [this] { refresh(); };
    addAndMakeVisible (search);

    list.setRowHeight (40);
    list.setColour (ListBox::backgroundColourId, Theme::surface);
    addAndMakeVisible (list);

    scanButton.setTooltip ("Look for VST3 instruments in the standard folders");
    scanButton.onClick = [this] { scan(); };
    addAndMakeVisible (scanButton);

    addButton.setTooltip ("Add one .vst3 bundle from anywhere, such as a build folder");
    addButton.onClick = [this] { addFile(); };
    addAndMakeVisible (addButton);

    scanLabel.setColour (Label::textColourId, Theme::inkDim);
    scanLabel.setMinimumHorizontalScale (0.6f);
    addChildComponent (scanLabel);
    addChildComponent (progressBar);

    known.addChangeListener (this);
    refresh();
}

PluginPicker::~PluginPicker()
{
    known.removeChangeListener (this);
    signalThreadShouldExit();
    stopThread (20000);
}

AudioPluginFormat* PluginPicker::vst3() const
{
    for (auto* f : formats.getFormats())
        if (f->getName() == "VST3")
            return f;
    return nullptr;
}

void PluginPicker::refresh()
{
    const auto previous = list.getSelectedRow() >= 0 && list.getSelectedRow() < shown.size()
                              ? shown[list.getSelectedRow()].fileOrIdentifier : String();
    const auto filter = search.getText().trim();

    shown.clear();
    for (auto& d : known.getTypes())
        if (d.isInstrument && d.pluginFormatName == "VST3"
            && (filter.isEmpty() || d.name.containsIgnoreCase (filter) || d.manufacturerName.containsIgnoreCase (filter)))
            shown.add (d);

    std::sort (shown.begin(), shown.end(), [] (auto& a, auto& b) { return a.name.compareIgnoreCase (b.name) < 0; });
    list.updateContent();
    list.repaint();

    if (previous.isNotEmpty())
        select (previous);
}

void PluginPicker::select (const String& id)
{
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

    g.setColour (Theme::ink);
    g.setFont (Theme::font (14.0f, true));
    g.drawText (d.name, 10, 4, w - 16, 18, Justification::centredLeft);
    g.setColour (Theme::inkDim);
    g.setFont (Theme::font (12.0f));
    g.drawText (d.manufacturerName + "  " + d.version + "  -  " + File (d.fileOrIdentifier).getParentDirectory().getFileName(),
                10, 21, w - 16, 15, Justification::centredLeft);
}

void PluginPicker::selectedRowsChanged (int row)
{
    if (isPositiveAndBelow (row, shown.size()) && onChoose)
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
    addButton.setEnabled (false);
    progressBar.setVisible (true);
    scanLabel.setVisible (true);
    startThread();
    startTimerHz (15);
}

void PluginPicker::run()
{
    if (auto* f = vst3())
    {
        PluginDirectoryScanner scanner (known, *f, f->getDefaultLocationsToSearch(), true, deadMansPedal, true);
        String name;
        for (;;)
        {
            if (threadShouldExit()) break;
            {
                const ScopedLock sl (nameLock);
                scanningName = scanner.getNextPluginFileThatWillBeScanned();
            }
            const bool more = scanner.scanNextFile (true, name);
            threadProgress = scanner.getProgress();
            if (! more) break;
        }
    }

    scanning = false;
}

void PluginPicker::timerCallback()
{
    progress = threadProgress.load();
    {
        const ScopedLock sl (nameLock);
        scanLabel.setText ("Scanning " + File::createFileWithoutCheckingPath (scanningName).getFileNameWithoutExtension(),
                           dontSendNotification);
    }

    if (scanning)
        return;

    stopTimer();
    stopThread (1000);
    progressBar.setVisible (false);
    scanLabel.setVisible (false);
    scanButton.setEnabled (true);
    addButton.setEnabled (true);
    refresh();
    if (onListChanged) onListChanged();
}

void PluginPicker::addFile()
{
    chooser = std::make_unique<FileChooser> ("Choose a VST3 instrument", File(), "*.vst3");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectDirectories,
                          [this] (const FileChooser& fc)
    {
        const auto file = fc.getResult();
        auto* f = vst3();
        if (file == File() || f == nullptr) return;

        OwnedArray<PluginDescription> found;
        known.scanAndAddFile (file.getFullPathName(), true, found, *f);

        const PluginDescription* inst = nullptr;
        for (auto* d : found) if (d->isInstrument) { inst = d; break; }

        if (inst == nullptr)
        {
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Not an instrument",
                                              found.isEmpty() ? file.getFileName() + " couldn't be loaded as a VST3."
                                                              : file.getFileName() + " is a VST3 effect, not an instrument.");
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
        g.drawFittedText (known.getNumTypes() == 0 ? "No instruments yet: press Scan, or Add one .vst3 directly."
                                                   : "No VST3 instruments match.",
                          list.getBounds().reduced (14), Justification::centred, 4);
    }
}

void PluginPicker::resized()
{
    auto r = getLocalBounds();
    auto buttons = r.removeFromBottom (28);
    scanButton.setBounds (buttons.removeFromLeft (buttons.getWidth() / 2 - 3));
    buttons.removeFromLeft (6);
    addButton.setBounds (buttons);
    r.removeFromBottom (6);

    search.setBounds (r.removeFromTop (26));
    r.removeFromTop (6);
    list.setBounds (r);

    auto overlay = r.withSizeKeepingCentre (r.getWidth() - 20, 50);
    scanLabel.setBounds (overlay.removeFromTop (22));
    progressBar.setBounds (overlay.removeFromTop (20));
}
