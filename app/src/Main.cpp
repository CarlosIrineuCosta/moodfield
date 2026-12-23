#include <juce_gui_extra/juce_gui_extra.h>

#include "AppFolders.h"
#include "AudioEngine.h"
#include "MainView.h"

class MoodfieldApp final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override          { return false; }

    void initialise (const juce::String& arguments) override
    {
        folders = AppFolders::find();
        folders.logFile().getParentDirectory().createDirectory();
        logger = std::make_unique<juce::FileLogger> (folders.logFile(), "Moodfield " + getApplicationVersion(), 1024 * 1024);
        juce::Logger::setCurrentLogger (logger.get());

        engine = std::make_unique<AudioEngine> (arguments.contains ("--muted"));
        window = std::make_unique<Window> (*engine, folders);
    }

    void shutdown() override
    {
        window.reset();
        engine.reset();
        juce::Logger::setCurrentLogger (nullptr);
        logger.reset();
    }

private:
    struct Window final : juce::DocumentWindow
    {
        Window (AudioEngine& engine, const AppFolders& folders)
            : DocumentWindow ("Moodfield", juce::Colour (0xff0b0d12), allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainView (engine, folders), false);
            setResizable (true, false);
            setResizeLimits (560, 520, 8000, 8000);
            centreWithSize (900, 680);
            setVisible (true);
        }

        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    };

    AppFolders folders;
    std::unique_ptr<juce::FileLogger> logger;
    std::unique_ptr<AudioEngine> engine;
    std::unique_ptr<Window> window;
};

START_JUCE_APPLICATION (MoodfieldApp)
