#include <juce_gui_extra/juce_gui_extra.h>

#include "AppFolders.h"
#include "AudioEngine.h"
#include "MainView.h"
#include "ControlSurface.h"
#include "CrashRecord.h"
#include "MidiMonitor.h"
#include "PluginLibrary.h"
#include "SpaceLinks.h"

#define NOMINMAX
#include <windows.h>

/** Runs this program again on a desktop that nobody sees, and waits for it. A test there can not
    show a window on the screens or take the keyboard. The second program ends with this one. */
static void runOnHiddenDesktop (const juce::String& arguments)
{
    wchar_t name[] = L"MoodfieldTest";
    const auto desktop = CreateDesktopW (name, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    const auto job = CreateJobObjectW (nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits {};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (desktop == nullptr || job == nullptr || ! SetInformationJobObject (job, JobObjectExtendedLimitInformation, &limits, sizeof (limits)))
        return;

    STARTUPINFOW startup {};
    startup.cb = sizeof (startup);
    startup.lpDesktop = name;
    PROCESS_INFORMATION process {};
    const auto file = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName();
    auto command = (file.quoted() + " " + arguments);
    if (! CreateProcessW (file.toWideCharPointer(), const_cast<wchar_t*> (command.toWideCharPointer()), nullptr, nullptr, FALSE,
                          CREATE_SUSPENDED, nullptr, nullptr, &startup, &process))
        return;
    AssignProcessToJobObject (job, process.hProcess);
    ResumeThread (process.hThread);
    WaitForSingleObject (process.hProcess, INFINITE);
}

class MoodfieldApp final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override          { return getCommandLineParameters().contains ("--test-mode"); } // A test can run next to the open app.

    void initialise (const juce::String& arguments) override
    {
        if (arguments.contains ("--hidden-desktop"))
        {
            runOnHiddenDesktop (arguments.replace ("--hidden-desktop", ""));
            quit();
            return;
        }

        folders = AppFolders::find();
        folders.logFile().getParentDirectory().createDirectory();
        logger = std::make_unique<juce::FileLogger> (folders.logFile(), "Moodfield " + getApplicationVersion(), 1024 * 1024);
        juce::Logger::setCurrentLogger (logger.get());
        CrashRecord::start (folders.logFile().getParentDirectory());

        engine = std::make_unique<AudioEngine> (arguments.contains ("--test-mode"), folders.loadEnv().getInt ("MOODFIELD_SEVERAL_CORES", 1) != 0);
        midi = std::make_unique<MidiMonitor>();
        // A VST3 plugin can need a CLAP file. Let it find the copy in the data folder.
        if (const auto clap = folders.data.getChildFile ("clap"); clap.isDirectory() && GetEnvironmentVariableW (L"CLAP_PATH", nullptr, 0) == 0)
            SetEnvironmentVariableW (L"CLAP_PATH", clap.getFullPathName().toWideCharPointer());

        library = std::make_unique<PluginLibrary> (folders);
        session = std::make_unique<SessionStore> (*engine, *library, folders);
        controls = std::make_unique<ControlSurface> (*engine, *midi, folders, arguments.contains ("--test-mode"));
        links = std::make_unique<SpaceLinks> (*engine, folders);
        window = std::make_unique<Window> (*engine, *midi, *library, *session, *controls, *links, folders);
        session->openLastWithScreen();

        if (arguments.contains ("--inject-midi"))
        {
            midi->inject ("Test port", juce::MidiMessage::controllerEvent (1, 7, 64));
            midi->inject ("Test port", juce::MidiMessage::noteOn (2, 60, (juce::uint8) 100));
        }
    }

    void shutdown() override
    {
        window.reset();
        links.reset();
        controls.reset();
        if (session != nullptr)
            session->saveLast();
        session.reset();
        library.reset();
        midi.reset();
        engine.reset();
        if (logger != nullptr)
            CrashRecord::finish();
        juce::Logger::setCurrentLogger (nullptr);
        logger.reset();
    }

private:
    struct Window final : juce::DocumentWindow
    {
        Window (AudioEngine& engine, MidiMonitor& midi, PluginLibrary& library, SessionStore& session, ControlSurface& controls, SpaceLinks& links, const AppFolders& folders)
            : DocumentWindow ("Moodfield " JUCE_APPLICATION_VERSION_STRING, juce::Colour (0xff0b0d12), allButtons),
              positionFile (folders.windowFile())
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainView (engine, midi, library, session, controls, links, folders), false);
            setResizable (true, false);
            setResizeLimits (560, 520, 8000, 8000);
            if (! restoreWindowStateFromString (positionFile.loadFileAsString()))
                centreWithSize (900, 880);
            setVisible (true);
        }

        // The window opens again on the same monitor.
        ~Window() override { positionFile.replaceWithText (getWindowStateAsString()); }

        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

        const juce::File positionFile;
    };

    AppFolders folders;
    std::unique_ptr<juce::FileLogger> logger;
    std::unique_ptr<AudioEngine> engine;
    std::unique_ptr<MidiMonitor> midi;
    std::unique_ptr<PluginLibrary> library;
    std::unique_ptr<SessionStore> session;
    std::unique_ptr<ControlSurface> controls;
    std::unique_ptr<SpaceLinks> links;
    std::unique_ptr<Window> window;
};

START_JUCE_APPLICATION (MoodfieldApp)
