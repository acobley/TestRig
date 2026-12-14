#include "MainComponent.h"
#include "CrashNote.h"
#include "ReportText.h"
#include "ReportPdf.h"

using namespace juce;

namespace
{
    const double rateChoices[] { 44100.0, 48000.0, 88200.0, 96000.0 };
    const int blockChoices[] { 32, 64, 128, 256, 512, 1024, 2048 };
    const int stepChoices[] { 1, 2, 3, 4, 6, 12 };
    const int tailChoices[] { 10, 20, 30, 60 };
    const int levelChoices[] { -24, -18, -12, -6, -3, 0 };
    const int thdHzChoices[] { 100, 500, 1000, 3000, 5000 };

    void dimLabel (Label& l, const String& text)
    {
        l.setText (text, dontSendNotification);
        l.setColour (Label::textColourId, Theme::inkDim);
    }
}

//==============================================================================
/** Runs the tests on a worker thread. The status and log go through a lock
    to the message thread, which polls them. */
class MainComponent::RunThread final : public Thread
{
public:
    RunThread (AudioPluginInstance& p, const TestSettings& s, const PluginDescription& d)
        : Thread ("TestRig run"),
          runner (p, s,
                  [this] (double f, const String& st) { fraction = f; const ScopedLock l (lock); status = st; },
                  [this] (const String& line) { const ScopedLock l (lock); log.add (line); })
    {
        report = std::make_shared<TestReport>();
        report->plugin = d;
    }

    ~RunThread() override
    {
        runner.stop();
        stopThread (30000);
    }

    void run() override
    {
        runner.run (*report);
        done = true;
    }

    void stop() { runner.stop(); }

    TestRunner runner;
    std::shared_ptr<TestReport> report;
    std::atomic<double> fraction { 0.0 };
    std::atomic<bool> done { false };
    CriticalSection lock;
    String status;
    StringArray log;
};

//==============================================================================
class MainComponent::EditorWindow final : public DocumentWindow
{
public:
    EditorWindow (AudioPluginInstance& p, std::function<void()> closed)
        : DocumentWindow (p.getName() + " - patch", Theme::surface, DocumentWindow::closeButton),
          onClosed (std::move (closed))
    {
        AudioProcessorEditor* ed = p.hasEditor() ? p.createEditorIfNeeded() : nullptr;
        if (ed == nullptr)
            ed = new GenericAudioProcessorEditor (p);

        setUsingNativeTitleBar (true);
        setContentOwned (ed, true);
        setResizable (ed->isResizable(), false);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }

    void closeButtonPressed() override { if (onClosed) onClosed(); }

private:
    std::function<void()> onClosed;
};

//==============================================================================
MainComponent::MainComponent()
{
    setLookAndFeel (&lookAndFeel);
    LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);

    PropertiesFile::Options o;
    o.applicationName = "TestRig";
    o.filenameSuffix = ".settings";
    o.folderName = "TestRig";
    o.osxLibrarySubFolder = "Application Support";
    properties.setStorageParameters (o);

    formats.addDefaultFormats();

    if (auto xml = properties.getUserSettings()->getXmlValue ("knownPlugins"))
        known.recreateFromXml (*xml);

    // a plug-in that took TestRig down last time: say which, and where
    const auto crashNote = properties.getUserSettings()->getFile().getSiblingFile ("LastPluginCrash.txt");
    crashNote.getParentDirectory().createDirectory();
    if (crashNote.existsAsFile())
    {
        const auto lines = StringArray::fromLines (crashNote.loadFileAsString().trim());
        crashNote.deleteFile();
        const auto name = lines[0].isNotEmpty() ? lines[0] : String ("A plug-in");
        const auto stage = lines[1].isNotEmpty() ? lines[1] : String ("loading or testing it");
        const auto text = name + " crashed while TestRig was at \"" + stage + "\", and took TestRig down with it. "
                          "A plug-in runs inside TestRig, so when it crashes TestRig can't carry on. "
                          "That's a fault to report to the plug-in's maker (or to TestRig, if every host copes with it).";
        MessageManager::callAsync ([sp = SafePointer<MainComponent> (this), text]
        {
            if (sp == nullptr) return;
            sp->appendLog ("Last time: " + text);
            AlertWindow::showAsync (MessageBoxOptions::makeOptionsOk (MessageBoxIconType::WarningIcon, "A plug-in crashed TestRig", text), nullptr);
        });
    }
    CrashNote::install (crashNote.getFullPathName().toRawUTF8());

    const auto pedal = properties.getUserSettings()->getFile().getSiblingFile ("RecentlyCrashedPluginsList");
    picker = std::make_unique<PluginPicker> (formats, known, pedal, *properties.getUserSettings());
    picker->onChoose = [this] (const PluginDescription& d, bool asEffect) { choose (d, asEffect); };
    picker->onListChanged = [this] { saveKnownList(); };
    addAndMakeVisible (*picker);

    // ---- settings
    settingsTitle.setText ("Settings", dontSendNotification);
    settingsTitle.setFont (Theme::font (15.0f, true));
    addAndMakeVisible (settingsTitle);

    for (auto* l : { &ratesLabel, &blockLabel, &notesLabel, &toLabel, &stepLabel, &tailLabel, &levelLabel, &testsLabel })
        addAndMakeVisible (l);
    dimLabel (ratesLabel, "Sample rates");
    dimLabel (blockLabel, "Block size");
    dimLabel (notesLabel, "Sweep notes");
    dimLabel (toLabel, "to");
    dimLabel (stepLabel, "every");
    dimLabel (tailLabel, "Denormal tail");
    dimLabel (levelLabel, "FX input");
    dimLabel (testsLabel, "Tests");
    toLabel.setJustificationType (Justification::centred);
    stepLabel.setJustificationType (Justification::centred);

    for (double r : rateChoices)
    {
        auto* b = rateButtons.add (new ToggleButton (String (r / 1000.0, 1)));
        b->setTooltip ("Run the aliasing sweep at " + String (r) + " Hz. The first one ticked is also used for the other two tests.");
        b->onClick = [this] { updateButtons(); };
        addAndMakeVisible (b);
    }

    for (int b : blockChoices) blockBox.addItem (String (b), b);
    for (int n = 12; n <= 120; ++n)
    {
        lowNoteBox.addItem (MidiMessage::getMidiNoteName (n, true, true, 4), n);
        highNoteBox.addItem (MidiMessage::getMidiNoteName (n, true, true, 4), n);
    }
    for (int s : stepChoices) stepBox.addItem (s == 1 ? "semitone" : String (s) + " semitones", s);
    for (int t : tailChoices) tailBox.addItem (String (t) + " s", t);
    for (int l : levelChoices) levelBox.addItem (String (l) + " dBFS peak", l == 0 ? 1000 : l + 100);   // ids can't be 0 or negative
    levelBox.setTooltip ("Effects only: the level of the test tones and the response sweep fed in (a chord's tones share it). "
                         "Drive a saturator or compressor harder to see more of its aliasing.");

    for (int hz : thdHzChoices) thdHzBox.addItem (hz >= 1000 ? String (hz / 1000) + " kHz" : String (hz) + " Hz", hz);
    thdHzBox.setTooltip ("The distortion test's tone (an effect's, at the FX input level, moved to an odd FFT bin) "
                         "or, for an instrument, the note nearest it (B5, 988 Hz, for 1 kHz)");

    for (auto* c : { &blockBox, &lowNoteBox, &highNoteBox, &stepBox, &tailBox, &levelBox, &thdHzBox })
        addAndMakeVisible (c);

    responseToggle.setTooltip ("Effects only: sweep a sine through the effect and graph its frequency response (gain) and phase");
    distortionToggle.setTooltip ("Play one steady tone (an instrument: hold one note) and measure its harmonics re the fundamental: "
                                 "THD, THD+N and H2..H10, as The Lab's Distortion view. Information, not pass/fail");
    for (auto* t : { &aliasToggle, &denormalToggle, &nanToggle, &responseToggle, &distortionToggle })
    {
        t->onClick = [this] { updateButtons(); };
        addAndMakeVisible (t);
    }

    loadSettings();

    editButton.setTooltip ("Open the instrument's editor to set up the patch to test. Tests use the patch as it is when you press Run.");
    editButton.onClick = [this] { openEditor(); };
    runButton.setColour (TextButton::buttonColourId, Theme::series[0]);
    runButton.onClick = [this] { startRun(); };
    stopButton.onClick = [this] { if (run != nullptr) { run->stop(); stopButton.setEnabled (false); } };
    exportButton.setTooltip ("Save the graphs (PNG), a text summary, CSV data and the PDF report to a folder");
    exportButton.onClick = [this] { exportReport(); };
    pdfButton.setTooltip ("Save the report as one PDF: the verdicts and summary, then a page per results tab");
    pdfButton.onClick = [this] { savePdfAs(); };
    paramNoiseButton.setTooltip ("Not part of Run Tests: hold three notes (an effect: tones at their pitches) while each parameter in turn "
                                 "is swept slowly, swept fast and jumped, and find the ones that click or make zipper noise. "
                                 "Offline, so seconds to a minute or two. The box beside it keeps only parameters whose names contain what you type.");
    paramNoiseButton.onClick = [this] { startRun (true); };
    paramFilter.setTextToShowWhenEmpty ("every parameter, or e.g. cutoff, res", Theme::inkDim);
    paramFilter.setTooltip ("Parameter noise: only the parameters whose names contain one of these comma-separated parts (empty: all of them)");
    paramFilter.setText (properties.getUserSettings()->getValue ("paramNoiseFilter"), false);
    paramFilter.onReturnKey = [this] { startRun (true); };
    for (auto* b : { &editButton, &runButton, &stopButton, &exportButton, &pdfButton, &paramNoiseButton })
        addAndMakeVisible (b);
    addAndMakeVisible (paramFilter);

    addAndMakeVisible (progressBar);
    statusLabel.setColour (Label::textColourId, Theme::inkDim);
    statusLabel.setMinimumHorizontalScale (0.6f);
    addAndMakeVisible (statusLabel);
    loadedLabel.setColour (Label::textColourId, Theme::ink);
    loadedLabel.setFont (Theme::font (13.5f, true));
    loadedLabel.setMinimumHorizontalScale (0.6f);
    addAndMakeVisible (loadedLabel);

    // ---- results
    logView.setMultiLine (true);
    logView.setReadOnly (true);
    logView.setCaretVisible (false);
    logView.setFont (Theme::mono (12.5f));
    logView.setColour (TextEditor::textColourId, Theme::ink);

    tabs.setTabBarDepth (34);
    tabs.setOutline (0);
    tabs.addTab ("Summary", Theme::page, &summaryView, false);
    tabs.addTab ("Aliasing", Theme::page, &aliasView, false);
    tabs.addTab ("Denormals", Theme::page, &denormalView, false);
    tabs.addTab ("NaN / Inf", Theme::page, &nanView, false);
    tabs.addTab ("Response", Theme::page, &responseView, false);
    tabs.addTab ("Distortion", Theme::page, &distortionView, false);
    tabs.addTab ("Param noise", Theme::page, &paramNoiseView, false);
    tabs.addTab ("Settings", Theme::page, &settingsView, false);
    tabs.addTab ("Log", Theme::page, &logView, false);
    addAndMakeVisible (tabs);

    summaryView.onOpenTab = [this] (int t) { tabs.setCurrentTabIndex (t); };
    for (ReportView* v : std::initializer_list<ReportView*> { &summaryView, &aliasView, &denormalView, &nanView, &responseView, &distortionView, &paramNoiseView, &settingsView })
    {
        v->setReport (nullptr);
        v->addMouseListener (this, true);   // right-click: the copy menu
    }

    commands.registerAllCommandsForTarget (this);
    commands.setFirstCommandTarget (this);

    // scan when there's nothing known yet, and once after Audio Units were
    // added (lists saved before then hold only VST3s)
    if (known.getNumTypes() == 0 || ! properties.getUserSettings()->getBoolValue ("scannedAudioUnits"))
    {
        properties.getUserSettings()->setValue ("scannedAudioUnits", true);
        MessageManager::callAsync ([sp = SafePointer<MainComponent> (this)] { if (sp != nullptr) sp->picker->scan(); });
    }

    const auto last = properties.getUserSettings()->getValue ("lastPlugin");
    if (last.isNotEmpty())
        MessageManager::callAsync ([sp = SafePointer<MainComponent> (this), last,
                                    asEffect = properties.getUserSettings()->getBoolValue ("lastPluginAsEffect")]
                                   { if (sp != nullptr) sp->picker->select (last, true, asEffect); });

    updateButtons();
    setSize (1360, 880);
}

MainComponent::~MainComponent()
{
    stopTimer();
    run.reset();
    saveSettings();
    unload();
    picker.reset();
    tabs.clearTabs();
    LookAndFeel::setDefaultLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

//==============================================================================
void MainComponent::choose (const PluginDescription& d, bool asEffect)
{
    if (run != nullptr)
        return;
    if (d.fileOrIdentifier == description.fileOrIdentifier && d.uniqueId == description.uniqueId && (instance != nullptr || loading))
    {
        // the same instrument, picked from the other tab: no reload, just how it's tested
        if (testAsEffect != (asEffect && d.isInstrument))
        {
            testAsEffect = asEffect && d.isInstrument;
            properties.getUserSettings()->setValue ("lastPluginAsEffect", testAsEffect);
            if (! loading)
                statusLabel.setText (kindText() + ", " + String (instance->getParameters().size()) + " parameters. Set it up with Edit Patch, then Run Tests.",
                                     dontSendNotification);
            updateButtons();
        }
        return;
    }

    unload();
    description = d;
    testAsEffect = asEffect && d.isInstrument;
    loading = true;
    const int generation = ++loadGeneration;
    statusLabel.setText ("Loading " + d.name + "...", dontSendNotification);
    updateButtons();
    CrashNote::setPlugin (d.name.toRawUTF8());
    CrashNote::setStage ("Loading the plug-in");

    // Asynchronously, as a DAW does: some plug-ins (AUv3, some AUs) can only
    // be created that way. A callback for a plug-in picked before this one is
    // dropped (and its instance deleted).
    formats.createPluginInstanceAsync (d, rateChoices[0], 512,
        [sp = SafePointer<MainComponent> (this), generation] (std::unique_ptr<AudioPluginInstance> created, const String& error)
        {
            if (sp != nullptr && generation == sp->loadGeneration)
                sp->loaded (std::move (created), error);
        });
}

void MainComponent::loaded (std::unique_ptr<AudioPluginInstance> created, const String& error)
{
    instance = std::move (created);
    CrashNote::clear();

    // what it says about its inputs, for the Effects tab (a VST3 whose
    // side-chain is off by default only shows it once loaded)
    if (instance != nullptr && description.isInstrument)
    {
        const auto buses = ExtInput::inputBuses (*instance);
        ExtInput::CacheEntry e;
        if (const int b = ExtInput::chooseBus (buses); b >= 0)
            e = { true, buses[(size_t) b].name, buses[(size_t) b].channels };
        picker->noteExtInput (description, e);
        // picked to test as an effect before the list knew it had an input
        // (the command line, a VST3 not yet looked at): show it on the Effects tab now
        if (testAsEffect && e.hasInput)
            picker->select (description.fileOrIdentifier, true, true);
    }

    if (instance == nullptr)
    {
        loading = false;
        loadedLabel.setText ({}, dontSendNotification);
        statusLabel.setText ("Couldn't load " + description.name + ": " + error, dontSendNotification);
        appendLog ("Couldn't load " + description.fileOrIdentifier + ": " + error);
        updateButtons();
        if (std::exchange (whenReady, nullptr) != nullptr && quitAfterRun)
            JUCEApplication::quit();
        return;
    }

    // Give it time on the message thread before anything plays it or opens
    // its editor. Some plug-ins finish setting up there after they're
    // created: Korg's wavestate checks its licence that way, and if audio
    // starts first it stays silent and says it isn't activated.
    statusLabel.setText ("Loading " + description.name + "... (letting it finish setting up)", dontSendNotification);
    Timer::callAfterDelay (settleMilliseconds, [sp = SafePointer<MainComponent> (this), generation = loadGeneration]
    {
        if (sp != nullptr && generation == sp->loadGeneration && sp->instance != nullptr)
            sp->ready();
    });
}

void MainComponent::ready()
{
    loading = false;
    loadedLabel.setText (description.name + " (" + PluginPicker::formatTag (description) + ") loaded", dontSendNotification);
    statusLabel.setText (kindText() + ", " + String (instance->getParameters().size())
                         + " parameters. Set it up with Edit Patch, then Run Tests.",
                         dontSendNotification);
    properties.getUserSettings()->setValue ("lastPlugin", description.fileOrIdentifier);
    properties.getUserSettings()->setValue ("lastPluginAsEffect", testAsEffect);
    updateButtons();

    if (auto f = std::exchange (whenReady, nullptr))
        f();
}

String MainComponent::kindText() const
{
    if (! description.isInstrument) return "Effect";
    if (! testAsEffect) return "Instrument";
    const auto e = picker->extInputOf (description);
    return "Instrument tested as an effect: test audio into its \"" + (e.has_value() && e->busName.isNotEmpty() ? e->busName : String ("audio"))
         + "\" input, " + MidiMessage::getMidiNoteName (69, true, true, 4) + " held";
}

void MainComponent::unload()
{
    ++loadGeneration;       // a load still under way is no longer wanted
    loading = false;
    whenReady = nullptr;
    editorWindow.reset();   // the editor before the instance it belongs to
    instance.reset();
    description = {};
    loadedLabel.setText ({}, dontSendNotification);
}

void MainComponent::openEditor()
{
    if (instance == nullptr || loading || run != nullptr) return;

    if (editorWindow != nullptr)
    {
        editorWindow->toFront (true);
        return;
    }

    // The SafePointer is made out here, not in the inner lambda: MSVC reads
    // `this` in a nested lambda's init-capture as the enclosing lambda
    editorWindow = std::make_unique<EditorWindow> (*instance, [sp = SafePointer<MainComponent> (this)]
    {
        MessageManager::callAsync ([sp] { if (sp != nullptr) sp->editorWindow.reset(); });
    });
}

//==============================================================================
TestSettings MainComponent::readSettings() const
{
    TestSettings s;
    s.sampleRates.clear();
    for (int i = 0; i < rateButtons.size(); ++i)
        if (rateButtons[i]->getToggleState())
            s.sampleRates.push_back (rateChoices[i]);
    if (s.sampleRates.empty())
        s.sampleRates.push_back (44100.0);

    s.blockSize = jmax (32, blockBox.getSelectedId());
    s.lowNote = lowNoteBox.getSelectedId();
    s.highNote = jmax (s.lowNote, highNoteBox.getSelectedId());
    s.noteStep = jmax (1, stepBox.getSelectedId());
    s.denormalTailSeconds = jmax (5, tailBox.getSelectedId());
    s.fxInputDb = levelBox.getSelectedId() == 1000 ? 0.0f : (float) (levelBox.getSelectedId() - 100);
    s.runAliasing = aliasToggle.getToggleState();
    s.runDenormals = denormalToggle.getToggleState();
    s.runNaN = nanToggle.getToggleState();
    s.runResponse = responseToggle.getToggleState();
    s.runDistortion = distortionToggle.getToggleState();
    s.distortionHz = jmax (20, thdHzBox.getSelectedId());
    s.distortionDb = s.fxInputDb;
    s.instrumentAsEffect = testAsEffect && description.isInstrument;
    return s;
}

void MainComponent::loadSettings()
{
    auto* p = properties.getUserSettings();
    const auto rates = StringArray::fromTokens (p->getValue ("rates", "44100,96000"), ",", "");
    for (int i = 0; i < rateButtons.size(); ++i)
        rateButtons[i]->setToggleState (rates.contains (String ((int) rateChoices[i])), dontSendNotification);

    blockBox.setSelectedId (p->getIntValue ("block", 512), dontSendNotification);
    lowNoteBox.setSelectedId (p->getIntValue ("lowNote", 36), dontSendNotification);
    highNoteBox.setSelectedId (p->getIntValue ("highNote", 108), dontSendNotification);
    stepBox.setSelectedId (p->getIntValue ("step", 1), dontSendNotification);
    tailBox.setSelectedId (p->getIntValue ("tail", 20), dontSendNotification);
    const int level = p->getIntValue ("fxInputDb", -6);
    levelBox.setSelectedId (level == 0 ? 1000 : level + 100, dontSendNotification);
    aliasToggle.setToggleState (p->getBoolValue ("aliasing", true), dontSendNotification);
    denormalToggle.setToggleState (p->getBoolValue ("denormals", true), dontSendNotification);
    nanToggle.setToggleState (p->getBoolValue ("nan", true), dontSendNotification);
    responseToggle.setToggleState (p->getBoolValue ("response", true), dontSendNotification);
    distortionToggle.setToggleState (p->getBoolValue ("distortion", true), dontSendNotification);
    thdHzBox.setSelectedId (p->getIntValue ("thdHz", 1000), dontSendNotification);
    if (thdHzBox.getSelectedId() == 0) thdHzBox.setSelectedId (1000, dontSendNotification);
}

void MainComponent::saveSettings()
{
    auto* p = properties.getUserSettings();
    StringArray rates;
    for (int i = 0; i < rateButtons.size(); ++i)
        if (rateButtons[i]->getToggleState()) rates.add (String ((int) rateChoices[i]));
    p->setValue ("rates", rates.joinIntoString (","));
    p->setValue ("block", blockBox.getSelectedId());
    p->setValue ("lowNote", lowNoteBox.getSelectedId());
    p->setValue ("highNote", highNoteBox.getSelectedId());
    p->setValue ("step", stepBox.getSelectedId());
    p->setValue ("tail", tailBox.getSelectedId());
    p->setValue ("fxInputDb", levelBox.getSelectedId() == 1000 ? 0 : levelBox.getSelectedId() - 100);
    p->setValue ("aliasing", aliasToggle.getToggleState());
    p->setValue ("denormals", denormalToggle.getToggleState());
    p->setValue ("nan", nanToggle.getToggleState());
    p->setValue ("response", responseToggle.getToggleState());
    p->setValue ("distortion", distortionToggle.getToggleState());
    p->setValue ("thdHz", thdHzBox.getSelectedId());
    p->setValue ("paramNoiseFilter", paramFilter.getText().trim());
    p->saveIfNeeded();
}

void MainComponent::saveKnownList()
{
    if (auto xml = known.createXml())
        properties.getUserSettings()->setValue ("knownPlugins", xml.get());
    properties.getUserSettings()->saveIfNeeded();
}

void MainComponent::updateButtons()
{
    commands.commandStatusChanged();   // Edit > Copy Full Report needs a report
    const bool running = run != nullptr;
    const bool anyTest = aliasToggle.getToggleState() || denormalToggle.getToggleState() || nanToggle.getToggleState()
                      || distortionToggle.getToggleState() || (responseToggle.getToggleState() && runsAsEffect());
    bool anyRate = false;
    for (auto* b : rateButtons) anyRate = anyRate || b->getToggleState();

    const bool ready = instance != nullptr && ! loading;
    runButton.setEnabled (! running && ready && anyTest && anyRate);
    stopButton.setEnabled (running);
    editButton.setEnabled (! running && ready);
    exportButton.setEnabled (! running && lastReport != nullptr);
    pdfButton.setEnabled (! running && lastReport != nullptr);
    paramNoiseButton.setEnabled (! running && ready && anyRate);
    paramFilter.setEnabled (! running);
    picker->setEnabled (! running);

    for (Component* c : { (Component*) &blockBox, (Component*) &lowNoteBox, (Component*) &highNoteBox, (Component*) &stepBox,
                          (Component*) &tailBox, (Component*) &levelBox, (Component*) &thdHzBox, (Component*) &aliasToggle, (Component*) &denormalToggle, (Component*) &nanToggle,
                          (Component*) &responseToggle, (Component*) &distortionToggle })
        c->setEnabled (! running);
    for (auto* b : rateButtons) b->setEnabled (! running);
}

//==============================================================================
void MainComponent::startRun (bool paramNoise)
{
    if (instance == nullptr || loading || run != nullptr) return;

    saveSettings();
    editorWindow.reset();   // nothing else touches the plug-in during the run

    auto s = readSettings();
    if (paramNoise)
    {
        // on its own: the standard tests aren't part of it
        s.runAliasing = s.runDenormals = s.runNaN = s.runResponse = s.runDistortion = false;
        s.runParamNoise = true;
        s.paramNoiseFilter = paramFilter.getText().trim();
    }

    logView.clear();
    appendLog ((paramNoise ? "Parameter noise: " : "Testing ") + description.name + " (" + description.fileOrIdentifier + ")");

    run = std::make_unique<RunThread> (*instance, s, description);
    run->startThread (Thread::Priority::high);
    progress = 0;
    startTimerHz (20);
    updateButtons();
}

void MainComponent::timerCallback()
{
    if (run == nullptr) { stopTimer(); return; }

    progress = run->fraction.load();
    StringArray lines;
    {
        const ScopedLock l (run->lock);
        statusLabel.setText (run->status, dontSendNotification);
        lines.swapWith (run->log);
    }
    for (auto& l : lines) appendLog (l);

    if (run->done)
        finishRun();
}

void MainComponent::finishRun()
{
    stopTimer();
    run->stopThread (5000);

    lastReport = run->report;
    run.reset();
    progress = 1.0;

    for (ReportView* v : std::initializer_list<ReportView*> { &summaryView, &aliasView, &denormalView, &nanView, &responseView, &distortionView, &paramNoiseView, &settingsView })
        v->setReport (lastReport);

    const auto v = lastReport->overall();
    statusLabel.setText (lastReport->error.isNotEmpty() ? "Couldn't run: " + lastReport->error
                         : (lastReport->cancelled ? "Stopped. " : "Finished: ") + verdictName (v) + " in "
                           + String (lastReport->secondsTaken, 1) + " s", dontSendNotification);
    appendLog ("\n" + ReportText::make (*lastReport));
    tabs.setCurrentTabIndex (lastReport->settings.runParamNoise && lastReport->error.isEmpty() ? paramNoiseTab : 0);
    updateButtons();

    if (exportAfterRun != File())
        exportTo (std::exchange (exportAfterRun, File()));
    if (pdfAfterRun != File())
    {
        const auto f = std::exchange (pdfAfterRun, File());
        appendLog (savePdf (f) ? "PDF saved to " + f.getFullPathName() : "Couldn't save the PDF to " + f.getFullPathName());
    }
    if (quitAfterRun)
        JUCEApplication::quit();
}

void MainComponent::appendLog (const String& line)
{
    logView.moveCaretToEnd();
    logView.insertTextAtCaret (line + "\n");
}

//==============================================================================
void MainComponent::exportReport()
{
    if (lastReport == nullptr) return;

    chooser = std::make_unique<FileChooser> ("Choose a folder for the report",
                                             File::getSpecialLocation (File::userDocumentsDirectory));
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                          [this] (const FileChooser& fc)
    {
        auto parent = fc.getResult();
        if (parent == File() || lastReport == nullptr) return;
        exportTo (parent);
    });
}

void MainComponent::exportTo (File parent)
{
    if (lastReport == nullptr) return;

    const auto name = File::createLegalFileName (lastReport->plugin.name + " " + lastReport->started.formatted ("%Y-%m-%d %H%M"));
    auto dir = parent.getChildFile (name);
    dir.createDirectory();

    dir.getChildFile ("summary.txt").replaceWithText (ReportText::make (*lastReport));
    if (! lastReport->settings.runParamNoise)   // (a parameter noise run is a run of its own)
    {
        dir.getChildFile ("aliasing.csv").replaceWithText (ReportText::aliasCsv (*lastReport));
        dir.getChildFile ("nan-cases.csv").replaceWithText (ReportText::nanCsv (*lastReport));
    }
    dir.getChildFile ("settings.csv").replaceWithText (ReportText::settingsCsv (*lastReport));
    if (lastReport->isEffect)
        dir.getChildFile ("response.csv").replaceWithText (ReportText::responseCsv (*lastReport));
    if (lastReport->distortion.verdict != Verdict::notRun)
    {
        dir.getChildFile ("distortion.csv").replaceWithText (ReportText::distortionCsv (*lastReport));
        dir.getChildFile ("distortion-spectrum.csv").replaceWithText (ReportText::distortionSpectrumCsv (*lastReport));
    }
    if (lastReport->paramNoise.verdict != Verdict::notRun)
    {
        dir.getChildFile ("param-noise.csv").replaceWithText (ReportText::paramNoiseCsv (*lastReport));
        ReportText::writeParamNoiseClips (*lastReport, dir.getChildFile ("param-noise-clips"), false);
    }
    dir.getChildFile ("log.txt").replaceWithText (logView.getText());
    savePdf (dir.getChildFile ("report.pdf"));

    {
        SelectableText::NoSelectionDrawn plain;
        auto img = createComponentSnapshot (getLocalBounds(), true, 1.0f);
        FileOutputStream out (dir.getChildFile ("0-window.png"));
        if (out.openedOk()) { out.setPosition (0); out.truncate(); PNGImageFormat().writeImageToStream (img, out); }
    }

    const int current = tabs.getCurrentTabIndex();
    // tab indices as in the constructor
    const char* names[] { "1-summary.png", "2-aliasing.png", "3-denormals.png", "4-nan-inf.png", "5-response.png", "6-distortion.png", "8-param-noise.png", "7-settings.png" };
    const bool paramNoiseOnly = lastReport->settings.runParamNoise;
    for (int i = 0; i < 8; ++i)
    {
        if (paramNoiseOnly && i >= 1 && i <= 5) continue;   // the standard tests didn't run
        if (i == 4 && ! lastReport->isEffect) continue;
        if (i == 5 && lastReport->distortion.verdict == Verdict::notRun) continue;
        if (i == paramNoiseTab && lastReport->paramNoise.verdict == Verdict::notRun) continue;
        tabs.setCurrentTabIndex (i);
        if (auto* c = tabs.getCurrentContentComponent())
        {
            SelectableText::NoSelectionDrawn plain;
            auto img = c->createComponentSnapshot (c->getLocalBounds(), true, 2.0f);
            FileOutputStream out (dir.getChildFile (names[i]));
            if (out.openedOk())
            {
                out.setPosition (0);
                out.truncate();
                PNGImageFormat().writeImageToStream (img, out);
            }
        }
    }
    tabs.setCurrentTabIndex (current);


    statusLabel.setText ("Report saved to " + dir.getFullPathName(), dontSendNotification);
    if (! quitAfterRun)
        dir.revealToUser();
}

void MainComponent::savePdfAs()
{
    if (lastReport == nullptr) return;

    const auto name = File::createLegalFileName (lastReport->plugin.name + " " + lastReport->started.formatted ("%Y-%m-%d %H%M")) + ".pdf";
    chooser = std::make_unique<FileChooser> ("Save the report as a PDF",
                                             File::getSpecialLocation (File::userDocumentsDirectory).getChildFile (name), "*.pdf");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                          [this] (const FileChooser& fc)
    {
        auto file = fc.getResult();
        if (file == File() || lastReport == nullptr) return;
        if (! file.hasFileExtension ("pdf")) file = file.withFileExtension ("pdf");
        if (savePdf (file))
        {
            statusLabel.setText ("PDF saved to " + file.getFullPathName(), dontSendNotification);
            file.revealToUser();
        }
        else
            statusLabel.setText ("Couldn't save " + file.getFullPathName(), dontSendNotification);
    });
}

bool MainComponent::savePdf (const File& file)
{
    if (lastReport == nullptr) return false;
    const auto& r = *lastReport;

    // Each tab drawn at a fixed size, so the PDF looks the same whatever
    // the window's size, at 2x for sharpness. Tab indices as in the
    // constructor: 0 summary, 1 aliasing, 2 denormals, 3 NaN/Inf, 4 response, 5 distortion, 6 parameter noise.
    struct Tab { int index; String title; const Verdict verdict; String summary; bool ran; };
    const Tab list[] {
        { 0, "Summary",            r.overall(),         {},                   r.error.isEmpty() },
        { 1, "Aliasing",           r.aliasing.verdict,  r.aliasing.summary,   r.aliasing.verdict != Verdict::notRun },
        { 2, "Denormals",          r.denormals.verdict, r.denormals.summary,  r.denormals.verdict != Verdict::notRun },
        { 3, "NaN / Inf",          r.nan.verdict,       r.nan.summary,        r.nan.verdict != Verdict::notRun },
        { 4, "Frequency response", r.response.verdict,  r.response.summary,   r.isEffect && r.response.verdict != Verdict::notRun },
        { 5, "Distortion",         r.distortion.verdict, r.distortion.summary, r.distortion.verdict != Verdict::notRun },
        { paramNoiseTab, "Parameter noise", r.paramNoise.verdict, r.paramNoise.summary, r.paramNoise.verdict != Verdict::notRun },
    };

    const Rectangle<int> size (0, 0, 1500, 920);
    std::vector<ReportPdf::Page> pages;
    const int current = tabs.getCurrentTabIndex();
    for (auto& t : list)
    {
        if (! t.ran) continue;
        tabs.setCurrentTabIndex (t.index);
        if (auto* c = tabs.getCurrentContentComponent())
        {
            // the summary's cards are short: no need for a page of empty space under them
            const auto area = t.index == 0 ? size.withHeight (560) : size;
            c->setBounds (area);
            SelectableText::NoSelectionDrawn plain;
            pages.push_back ({ t.title, t.verdict, t.summary, c->createComponentSnapshot (area, true, 2.0f) });
        }
    }
    tabs.setCurrentTabIndex (current);
    tabs.resized();   // the tab shown goes back to the window's size

    return ReportPdf::write (r, pages, file);
}

void MainComponent::runFromCommandLine (const StringArray& args)
{
    if (args.isEmpty() || args[0].startsWith ("-"))
        return;

    const int e = args.indexOf ("--export");
    if (e >= 0) exportAfterRun = File::getCurrentWorkingDirectory().getChildFile (args[e + 1]);
    if (const int p = args.indexOf ("--pdf"); p >= 0) pdfAfterRun = File::getCurrentWorkingDirectory().getChildFile (args[p + 1]);
    quitAfterRun = args.contains ("--quit");

    // a .vst3 or .component path, or an Audio Unit identifier as it is
    const auto path = args[0].startsWith ("AudioUnit:") ? args[0]
                                                        : File::getCurrentWorkingDirectory().getChildFile (args[0]).getFullPathName();
    OwnedArray<PluginDescription> found;
    for (auto* f : formats.getFormats())
        if (f->fileMightContainThisPluginType (path))
            known.scanAndAddFile (path, true, found, *f);
    for (int i = found.size(); --i >= 0;)
        if (! PluginPicker::isTestable (*found[i]))
            found.remove (i);

    const PluginDescription* pick = found.isEmpty() ? nullptr : found[0];
    for (auto* d : found) if (d->isInstrument) { pick = d; break; }
    const bool asEffect = args.contains ("--as-effect") || args.contains ("--sidechain");

    if (pick != nullptr)
    {
        // selecting it loads it (as the tab it lands on says); choose() then
        // makes sure it's tested as asked, without a second load
        picker->select (pick->fileOrIdentifier, true, asEffect);
        choose (*pick, asEffect);

        // once it has loaded and settled: --set "Name=0.5" (a parameter,
        // normalised 0-1, as in TestRigCli), then run
        whenReady = [this, args]
        {
            for (int i = 0; i + 1 < args.size(); ++i)
                if (args[i] == "--set")
                    for (auto* p : instance->getParameters())
                        if (p->getName (256).equalsIgnoreCase (args[i + 1].upToFirstOccurrenceOf ("=", false, false).trim()))
                            p->setValue (jlimit (0.0f, 1.0f, args[i + 1].fromFirstOccurrenceOf ("=", false, false).getFloatValue()));
            const int ps = args.indexOf ("--param-sweep");
            if (ps >= 0)
                paramFilter.setText (ps + 1 < args.size() && ! args[ps + 1].startsWith ("--") ? args[ps + 1] : String(), false);
            startRun (ps >= 0);
        };
        return;
    }

    appendLog ("No VST3 or Audio Unit instrument or effect in " + path);
    if (quitAfterRun) JUCEApplication::quit();
}

//==============================================================================
void MainComponent::paint (Graphics& g)
{
    g.fillAll (Theme::page);
    g.setColour (Theme::surface);
    g.fillRect (getLocalBounds().removeFromLeft (340));
    g.setColour (Theme::outline);
    g.drawVerticalLine (340, 0.0f, (float) getHeight());
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    auto left = r.removeFromLeft (340).reduced (14, 12);
    r.removeFromLeft (1);
    tabs.setBounds (r);

    // bottom up: status, progress, buttons, settings; the list takes the rest
    statusLabel.setBounds (left.removeFromBottom (36));
    progressBar.setBounds (left.removeFromBottom (18));
    left.removeFromBottom (8);

    auto row2 = left.removeFromBottom (30);
    stopButton.setBounds (row2.removeFromLeft (70));
    row2.removeFromLeft (6);
    const int half = (row2.getWidth() - 6) / 2;
    exportButton.setBounds (row2.removeFromLeft (half));
    row2.removeFromLeft (6);
    pdfButton.setBounds (row2);
    left.removeFromBottom (6);
    auto row1 = left.removeFromBottom (36);
    editButton.setBounds (row1.removeFromLeft (110));
    row1.removeFromLeft (6);
    runButton.setBounds (row1);
    left.removeFromBottom (6);
    auto row0 = left.removeFromBottom (30);
    paramNoiseButton.setBounds (row0.removeFromLeft (130));
    row0.removeFromLeft (6);
    paramFilter.setBounds (row0.reduced (0, 2));
    left.removeFromBottom (6);
    loadedLabel.setBounds (left.removeFromBottom (22));
    left.removeFromBottom (10);

    const int rowH = 26, labelW = 92;
    auto settings = left.removeFromBottom (rowH * 9 + 30);
    settingsTitle.setBounds (settings.removeFromTop (26));

    auto line = settings.removeFromTop (rowH);
    ratesLabel.setBounds (line.removeFromLeft (labelW));
    const int bw = line.getWidth() / jmax (1, rateButtons.size());
    for (auto* b : rateButtons) b->setBounds (line.removeFromLeft (bw));

    line = settings.removeFromTop (rowH);
    blockLabel.setBounds (line.removeFromLeft (labelW));
    blockBox.setBounds (line.removeFromLeft (90).reduced (0, 2));

    line = settings.removeFromTop (rowH);
    notesLabel.setBounds (line.removeFromLeft (labelW));
    lowNoteBox.setBounds (line.removeFromLeft (80).reduced (0, 2));
    toLabel.setBounds (line.removeFromLeft (26));
    highNoteBox.setBounds (line.removeFromLeft (80).reduced (0, 2));

    line = settings.removeFromTop (rowH);
    stepLabel.setBounds (line.removeFromLeft (labelW).withTrimmedRight (6));
    stepLabel.setJustificationType (Justification::centredRight);
    stepBox.setBounds (line.removeFromLeft (186).reduced (0, 2));

    line = settings.removeFromTop (rowH);
    tailLabel.setBounds (line.removeFromLeft (labelW));
    tailBox.setBounds (line.removeFromLeft (90).reduced (0, 2));

    line = settings.removeFromTop (rowH);
    levelLabel.setBounds (line.removeFromLeft (labelW));
    levelBox.setBounds (line.removeFromLeft (140).reduced (0, 2));

    line = settings.removeFromTop (rowH);
    testsLabel.setBounds (line.removeFromLeft (labelW));
    const int tw = line.getWidth() / 2;
    aliasToggle.setBounds (line.removeFromLeft (tw));
    denormalToggle.setBounds (line);

    line = settings.removeFromTop (rowH);
    line.removeFromLeft (labelW);
    nanToggle.setBounds (line.removeFromLeft (tw));
    responseToggle.setBounds (line);

    line = settings.removeFromTop (rowH);
    line.removeFromLeft (labelW);
    distortionToggle.setBounds (line.removeFromLeft (tw));
    thdHzBox.setBounds (line.removeFromLeft (90).reduced (0, 2));

    left.removeFromBottom (10);
    picker->setBounds (left);
}

//==============================================================================
void MainComponent::showAbout()
{
    if (about != nullptr && about->isShowing())
        return;
    about = std::make_unique<AboutBox>();
    about->onClose = [sp = SafePointer<MainComponent> (this)]
    {
        // not deleted from inside its own callback
        MessageManager::callAsync ([sp] { if (sp != nullptr) sp->about.reset(); });
    };
    about->showOver (*this);
}

//==============================================================================
// Copying: Edit > Copy, Edit > Copy Full Report, and the results tabs' right-click menu

void MainComponent::copyToClipboard (const String& text)
{
    if (text.isNotEmpty())
        SystemClipboard::copyTextToClipboard (text);
}

String MainComponent::currentTabText() const
{
    auto* c = tabs.getCurrentContentComponent();
    if (c == &logView) return logView.getText();
    if (auto* v = dynamic_cast<ReportView*> (c)) return v->copyText();
    return {};
}

String MainComponent::currentTabName() const
{
    return tabs.getCurrentTabName();
}

void MainComponent::getAllCommands (Array<CommandID>& ids)
{
    ids.addArray ({ copyCommand, copyFullReportCommand, selectAllCommand });
}

void MainComponent::getCommandInfo (CommandID id, ApplicationCommandInfo& info)
{
    if (id == copyCommand)
    {
        info.setInfo ("Copy", "Copy the selected text, or the current tab's results as text", "Edit", 0);
        info.addDefaultKeypress ('c', ModifierKeys::commandModifier);
    }
    else if (id == copyFullReportCommand)
    {
        info.setInfo ("Copy Full Report", "Copy the whole report as text", "Edit", 0);
        info.addDefaultKeypress ('c', ModifierKeys::commandModifier | ModifierKeys::shiftModifier);
        info.setActive (lastReport != nullptr);
    }
    else if (id == selectAllCommand)
    {
        info.setInfo ("Select All", "Select all of the current tab's text", "Edit", 0);
        info.addDefaultKeypress ('a', ModifierKeys::commandModifier);
    }
}

/** The drawn text selected (dragged over) in the tab showing, if any. */
static SelectableText* shownSelection()
{
    auto* s = SelectableText::getActive();
    return s != nullptr && s->hasSelection() && s->getOwner().isShowing() ? s : nullptr;
}

bool MainComponent::perform (const InvocationInfo& info)
{
    if (info.commandID == copyCommand)
    {
        // a text box with a selection (the log, the parameter search) copies that
        if (auto* ed = dynamic_cast<TextEditor*> (Component::getCurrentlyFocusedComponent()))
            if (! ed->getHighlightedRegion().isEmpty())
            {
                ed->copy();
                return true;
            }
        // then drawn text dragged over in a results tab
        if (auto* sel = shownSelection())
        {
            copyToClipboard (sel->getSelectedText());
            return true;
        }
        copyToClipboard (currentTabText());
        return true;
    }
    if (info.commandID == selectAllCommand)
    {
        if (auto* ed = dynamic_cast<TextEditor*> (Component::getCurrentlyFocusedComponent()))
        {
            ed->selectAll();
            return true;
        }
        auto* c = tabs.getCurrentContentComponent();
        if (c == &logView)
        {
            logView.grabKeyboardFocus();
            logView.selectAll();
        }
        else if (auto* v = dynamic_cast<ReportView*> (c))
            v->selectAllText();
        return true;
    }
    if (info.commandID == copyFullReportCommand)
    {
        if (lastReport != nullptr)
            copyToClipboard (ReportText::full (*lastReport));
        return true;
    }
    return false;
}

void MainComponent::mouseDown (const MouseEvent& e)
{
    if (! e.mods.isPopupMenu() || e.eventComponent == this)
        return;
    // text boxes have their own menu (Copy, Select All); controls keep their clicks
    for (auto* c = e.eventComponent; c != nullptr; c = c->getParentComponent())
    {
        if (dynamic_cast<TextEditor*> (c) != nullptr || dynamic_cast<ComboBox*> (c) != nullptr || dynamic_cast<Button*> (c) != nullptr)
            return;
        if (auto* v = dynamic_cast<ReportView*> (c))
        {
            showCopyMenu (*v, e.getEventRelativeTo (v).getPosition());
            return;
        }
    }
}

void MainComponent::showCopyMenu (ReportView& view, Point<int> p)
{
    PopupMenu m;
    if (auto* sel = shownSelection(); sel != nullptr && (&sel->getOwner() == &view || view.isParentOf (&sel->getOwner())))
    {
        m.addItem ("Copy selection", [t = sel->getSelectedText()] { copyToClipboard (t); });
        m.addSeparator();
    }
    const auto spot = view.textAt (p);
    if (spot.text.isNotEmpty())
        m.addItem (spot.label, [t = spot.text] { copyToClipboard (t); });

    if (&view != &summaryView)
    {
        const auto tabText = view.copyText();
        m.addItem ("Copy " + currentTabName() + " tab", tabText.isNotEmpty(), false, [tabText] { copyToClipboard (tabText); });
    }

    const auto report = lastReport;
    m.addItem ("Copy summary", report != nullptr, false, [report] { if (report != nullptr) copyToClipboard (ReportText::make (*report)); });
    m.addItem ("Copy full report", report != nullptr, false, [report] { if (report != nullptr) copyToClipboard (ReportText::full (*report)); });

    m.showMenuAsync (PopupMenu::Options().withMousePosition());
}
