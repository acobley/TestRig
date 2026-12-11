#include "MainComponent.h"

class TestRigApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override       { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override    { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override             { return true; }

    void initialise (const juce::String&) override
    {
        mainWindow = std::make_unique<MainWindow> (getApplicationName());

        // macOS adds -psn_... when launched from the Finder; only a path counts
        juce::StringArray args;
        for (auto& a : getCommandLineParameterArray())
            if (! a.startsWith ("-psn"))
                args.add (a);
        if (auto* mc = dynamic_cast<MainComponent*> (mainWindow->getContentComponent()))
            juce::MessageManager::callAsync ([mc, args] { mc->runFromCommandLine (args); });
    }
    void shutdown() override                               { mainWindow.reset(); }
    void systemRequestedQuit() override                    { quit(); }

    class MainWindow final : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (const juce::String& name)
            : DocumentWindow (name, Theme::page, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent(), true);
            setResizable (true, true);
            setResizeLimits (1100, 720, 4000, 3000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }

        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    };

private:
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (TestRigApplication)
