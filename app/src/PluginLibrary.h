#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "AppFolders.h"

/** The list of known plugins. It scans each file in the separate scanner process and
    keeps the result in the data folder, so a normal start does not scan. */
class PluginLibrary final : private juce::Thread
{
public:
    explicit PluginLibrary (const AppFolders&);
    ~PluginLibrary() override;

    /** Scans new and changed files. It leaves skipped files alone. */
    void scan();

    /** Scans one skipped file again. */
    void retry (const juce::String& file);
    void cancel() { signalThreadShouldExit(); }

    juce::Array<juce::PluginDescription> plugins() const { return known.getTypes(); }

    /** The state for the screen, or void when nothing changed. Call it on the message thread. */
    juce::var takeChanges (bool always = false);

private:
    void run() override;
    void start (juce::StringArray files);
    juce::StringArray findFiles() const;
    juce::String scanFile (const juce::String& file); // Returns the problem, or an empty string.
    void load();
    void save() const;

    const juce::File cacheFile, resultFile, scanner;
    juce::StringArray folders;
    int limitSeconds;

    juce::KnownPluginList known;
    juce::StringArray queue;

    juce::CriticalSection lock; // Protects the members below. The audio thread never uses this class.
    std::map<juce::String, juce::int64> scannedFiles; // File and modification time.
    std::map<juce::String, juce::String> skipped;     // File and reason.
    juce::String current;
    juce::uint32 currentStart = 0;
    int done = 0, total = 0;

    std::atomic<bool> changed { true };
    int lastSeconds = -1;
};
