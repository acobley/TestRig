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
    void shutdown() override
    {
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (nullptr);
       #endif
        mainWindow.reset();
    }
    void systemRequestedQuit() override                    { quit(); }

    //==========================================================================
    /** The menus: Edit > Copy, Copy Full Report and Select All (MainComponent's
        commands, with their shortcuts), and Help > About TestRig. On macOS
        the app menu has About TestRig too (the Mac convention); on Windows
        the menu bar is in the window, above the content. */
    class Menus final : public juce::MenuBarModel
    {
    public:
        std::function<void()> onAbout;
        juce::ApplicationCommandManager* commands = nullptr;

        juce::StringArray getMenuBarNames() override { return { "Edit", "Help" }; }

        juce::PopupMenu getMenuForIndex (int index, const juce::String&) override
        {
            juce::PopupMenu m;
            if (index == 0 && commands != nullptr)
            {
                m.addCommandItem (commands, MainComponent::copyCommand);
                m.addCommandItem (commands, MainComponent::copyFullReportCommand);
                m.addSeparator();
                m.addCommandItem (commands, MainComponent::selectAllCommand);
            }
            else if (index == 1)
            {
                m.addItem (aboutId, "About TestRig");
            }
            return m;
        }

        void menuItemSelected (int id, int) override
        {
            if (id == aboutId && onAbout)
                onAbout();
        }

        static constexpr int aboutId = 1;
    };

    class MainWindow final : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (const juce::String& name)
            : DocumentWindow (name, Theme::page, DocumentWindow::allButtons)
        {
            auto* content = new MainComponent();
            menus.onAbout = [this]
            {
                if (auto* mc = dynamic_cast<MainComponent*> (getContentComponent()))
                    mc->showAbout();
            };
            menus.commands = &content->getCommandManager();
            menus.setApplicationCommandManagerToWatch (menus.commands);
            // Cmd/Ctrl+C and Cmd/Ctrl+Shift+C wherever the focus is (or with none)
            addKeyListener (menus.commands->getKeyMappings());
           #if JUCE_MAC
            juce::PopupMenu appleItems;
            appleItems.addItem (Menus::aboutId, "About TestRig");
            juce::MenuBarModel::setMacMainMenu (&menus, &appleItems);
           #else
            setMenuBar (&menus);   // before the content, so the window grows to hold both
           #endif

            setUsingNativeTitleBar (true);
            setContentOwned (content, true);
            setResizable (true, true);
            fitOnScreen();
            setVisible (true);
        }

        /** Size and place the window inside the primary display's usable area (no
            taskbar, Dock or menu bar), title bar included. centreWithSize() centres
            on the whole monitor, so on a screen shorter than the window (a 1366x768
            laptop, or 1080p at 150% scaling) the native title bar - and with it the
            close button - ended up above the top of the screen. */
        void fitOnScreen()
        {
            const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
            if (display == nullptr)
            {
                setResizeLimits (1100, 720, 4000, 3000);
                centreWithSize (getWidth(), getHeight());
                return;
            }

            auto area = display->userArea;
           #if JUCE_WINDOWS
            area = area.withSizeKeepingCentre (area.getWidth() * 9 / 10, area.getHeight() * 9 / 10);
           #endif

            // The native title bar and frame lie outside getWidth()/getHeight():
            // leave room for them (generously; Windows' frame is the larger)
            const auto inner = juce::Rectangle<int> (area.getX() + 8, area.getY() + 40,
                                                     area.getWidth() - 16, area.getHeight() - 48);

            const int minW = juce::jmin (1100, inner.getWidth());
            const int minH = juce::jmin (720, inner.getHeight());
            setResizeLimits (minW, minH, 4000, 3000);

            const int w = juce::jlimit (minW, inner.getWidth(), getWidth());
            const int h = juce::jlimit (minH, inner.getHeight(), getHeight());
            setBounds (inner.withSizeKeepingCentre (w, h));
        }

        ~MainWindow() override
        {
            removeKeyListener (menus.commands->getKeyMappings());
           #if ! JUCE_MAC
            setMenuBar (nullptr);
           #endif
        }

        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

    private:
        Menus menus;
    };

private:
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (TestRigApplication)
