#pragma once

#include "Theme.h"
#include "PluginScan.h"
#include <atomic>
#include <optional>

//==============================================================================
/** The plug-in list, with an Instruments tab and an Effects tab over the
    VST3s and Audio Units in the known-plug-in list (each row tagged with its
    format), a search box, Scan (the standard VST3 folders and every
    registered Audio Unit), Folders (extra VST3 folders to scan, saved in the
    settings) and Add (one .vst3 or .component bundle, e.g. straight out of a
    build folder, without installing it). A status line under the list says
    what the last scan found; its tooltip lists the folders and failures.

    A plug-in that crashes the scan is noted in the dead-man's-pedal file and
    skipped the next time, so a relaunch carries on past it.
*/
class PluginPicker final : public juce::Component,
                           private juce::ListBoxModel,
                           private juce::Thread,
                           private juce::Timer,
                           private juce::ChangeListener
{
public:
    PluginPicker (juce::AudioPluginFormatManager&, juce::KnownPluginList&, juce::File deadMansPedal,
                  juce::PropertiesFile& settings);
    ~PluginPicker() override;

    std::function<void (const juce::PluginDescription&)> onChoose;
    std::function<void()> onListChanged;   // save it

    void scan();
    void addFile();
    /** Selects it, switching to the tab it's on. */
    void select (const juce::String& fileOrIdentifier, bool refreshIfMissing = true);

    void resized() override;
    void paintOverChildren (juce::Graphics&) override;

private:
    juce::AudioPluginFormatManager& formats;
    juce::KnownPluginList& known;
    const juce::File deadMansPedal;
    juce::PropertiesFile& settings;
    juce::StringArray extraFolders;     // "extraVst3Folders" in the settings

    juce::Array<juce::PluginDescription> shown;
    juce::TabbedButtonBar kindTabs { juce::TabbedButtonBar::TabsAtTop };
    bool showEffects = false;
    juce::TextEditor search;
    std::unique_ptr<juce::ChangeListener> tabWatcher;
    juce::ListBox list { "Instruments", this };
    juce::TextButton scanButton { "Scan" }, foldersButton { "Folders..." }, addButton { "Add..." };
    juce::Label statusLine;
    std::optional<PluginScan::Result> lastScan;   // written by the scan thread, read once it's done
    double progress = 0;
    juce::ProgressBar progressBar { progress };
    juce::Label scanLabel;

    std::atomic<double> threadProgress { 0.0 };
    std::atomic<bool> scanning { false };
    juce::CriticalSection nameLock;
    juce::String scanningName, scanningFormat;
    std::unique_ptr<juce::FileChooser> chooser;

    void refresh (bool restoreSelection = true);
    void updateStatus();
    void showFoldersMenu();
    void setExtraFolders (const juce::StringArray&);
    bool quiet = false;   // set while refresh() rebuilds the list
public:
    /** VST3 or AU, and not an AU MIDI processor (no audio to test). */
    static bool isTestable (const juce::PluginDescription&);
    /** "VST3" or "AU". */
    static juce::String formatTag (const juce::PluginDescription&);
private:

    int getNumRows() override { return shown.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void selectedRowsChanged (int row) override;

    void run() override;
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
};
