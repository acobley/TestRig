#pragma once

#include "PluginPicker.h"
#include "Views.h"
#include "TestRunner.h"
#include "AboutBox.h"

//==============================================================================
/** The window's content: instrument list and settings on the left, result
    tabs on the right. Owns the loaded plug-in (one at a time) and the run.
*/
class MainComponent final : public juce::Component,
                            public juce::ApplicationCommandTarget,
                            private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** TestRig <plugin.vst3 | .component | AU identifier> [--set "Name=0.5"]... [--as-effect] [--param-sweep ["part,part"]] [--export <folder>] [--quit]: load that plug-in
        (--as-effect: an instrument with an audio input, tested through it)
        and run the tests straight away (with the saved settings), or with
        --param-sweep the parameter noise test instead; then optionally save
        the report and quit. */
    void runFromCommandLine (const juce::StringArray& args);

    /** Help > About TestRig: the About box over this window. */
    void showAbout();

    /** Edit > Copy (Cmd/Ctrl+C): the selected text if a text box has some,
        or the drawn text dragged over in a results tab, else the current
        tab's results as plain text. Edit > Select All (Cmd/Ctrl+A): a text
        box's text, or all the current tab's drawn text (Settings: every row). Edit > Copy Full Report
        (Cmd/Ctrl+Shift+C): the whole report. The window passes its keys and
        its menus to these commands. */
    enum CommandIDs { copyCommand = 0x2001, copyFullReportCommand, selectAllCommand };
    juce::ApplicationCommandManager& getCommandManager() { return commands; }

    juce::ApplicationCommandTarget* getNextCommandTarget() override { return nullptr; }
    void getAllCommands (juce::Array<juce::CommandID>&) override;
    void getCommandInfo (juce::CommandID, juce::ApplicationCommandInfo&) override;
    bool perform (const InvocationInfo&) override;

    /** Right-click in a results tab: the copy menu (MainComponent listens to
        every tab's mouse events). */
    void mouseDown (const juce::MouseEvent&) override;

private:
    std::unique_ptr<AboutBox> about;
    juce::ApplicationCommandManager commands;

    /** The Log tab: read-only, selectable text. Cmd/Ctrl+C with nothing
        selected is left to Edit > Copy, which copies the whole log. */
    struct LogView final : juce::TextEditor
    {
        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k == juce::KeyPress ('c', juce::ModifierKeys::commandModifier, 0) && getHighlightedRegion().isEmpty())
                return false;
            return TextEditor::keyPressed (k);
        }
    };

    juce::String currentTabText() const;
    juce::String currentTabName() const;
    void showCopyMenu (ReportView&, juce::Point<int>);
    static void copyToClipboard (const juce::String&);
    class RunThread;
    class EditorWindow;

    Theme::LookAndFeel lookAndFeel;
    juce::ApplicationProperties properties;
    juce::AudioPluginFormatManager formats;
    juce::KnownPluginList known;
    std::unique_ptr<PluginPicker> picker;

    // the loaded instrument
    std::unique_ptr<juce::AudioPluginInstance> instance;
    juce::PluginDescription description;
    std::unique_ptr<EditorWindow> editorWindow;

    // settings
    juce::Label settingsTitle, ratesLabel, blockLabel, notesLabel, toLabel, stepLabel, tailLabel, levelLabel, testsLabel;
    juce::OwnedArray<juce::ToggleButton> rateButtons;
    juce::ComboBox blockBox, lowNoteBox, highNoteBox, stepBox, tailBox, levelBox, thdHzBox;
    juce::ToggleButton aliasToggle { "Aliasing" }, denormalToggle { "Denormals" }, nanToggle { "NaN / Inf" }, responseToggle { "Response (FX)" }, distortionToggle { "Distortion" };

    juce::TextButton editButton { "Edit patch..." }, runButton { "Run Tests" }, stopButton { "Stop" }, exportButton { "Export..." }, pdfButton { "Save PDF..." };

    // Parameter noise: a run of its own, never part of Run Tests; its tab
    static constexpr int paramNoiseTab = 6;
    juce::TextButton paramNoiseButton { "Parameter Noise" };
    juce::TextEditor paramFilter;
    double progress = 0;
    juce::ProgressBar progressBar { progress };
    juce::Label statusLabel, loadedLabel;

    // results
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
    SummaryView summaryView;
    AliasView aliasView;
    DenormalView denormalView;
    NaNView nanView;
    ResponseView responseView;
    DistortionView distortionView;
    ParamNoiseView paramNoiseView;
    SettingsView settingsView;
    LogView logView;

    std::unique_ptr<RunThread> run;
    std::shared_ptr<const TestReport> lastReport;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 600 };

    void choose (const juce::PluginDescription&, bool asEffect = false);
    bool testAsEffect = false;   // an instrument picked from the Effects tab: tested through its audio input
    bool runsAsEffect() const { return ! description.isInstrument || testAsEffect; }
    juce::String kindText() const;
    void loaded (std::unique_ptr<juce::AudioPluginInstance>, const juce::String& error);
    void ready();
    void unload();

    // loading: asynchronous, then settleMilliseconds on the message loop
    // before Edit or Run (see loaded())
    static constexpr int settleMilliseconds = 1000;
    bool loading = false;
    int loadGeneration = 0;
    std::function<void()> whenReady;   // the command line's --set and run
    void openEditor();
    /** Run Tests, or (paramNoise) the parameter noise test on its own. */
    void startRun (bool paramNoise = false);
    void finishRun();
    void exportReport();
    void exportTo (juce::File folder);
    void savePdfAs();
    bool savePdf (const juce::File&);
    juce::File exportAfterRun, pdfAfterRun;
    bool quitAfterRun = false;
    void appendLog (const juce::String&);
    void updateButtons();

    TestSettings readSettings() const;
    void saveSettings();
    void loadSettings();
    void saveKnownList();

    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
