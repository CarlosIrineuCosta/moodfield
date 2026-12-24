#pragma once

#include "AppFolders.h"
#include "AudioEngine.h"
#include "PluginLibrary.h"

/** Saves and opens everything that makes the sound: plugins with their settings, tracks, mood and speed.
    It also saves the effects of the master. It does not save the master volume, so a session never opens loud. */
class SessionStore final : private juce::Timer
{
public:
    SessionStore (AudioEngine&, PluginLibrary&, const AppFolders&);
    ~SessionStore() override { if (! queue.empty()) folders.loadingFile().deleteFile(); } // A normal exit is not a crash.

    /** Opens the newest of the last session and the autosave. */
    /** Waits for the screen, because a large plugin would hold it back. Without a screen it starts after ten seconds. */
    void openLastWithScreen();
    void screenIsReady();
    void saveLast();

    /** Returns the problem, or an empty string. An older session with this name becomes a backup. */
    juce::String save (const juce::String& name);
    juce::String open (const juce::String& name);
    juce::StringArray names() const;
    juce::String current() const { return currentName; }

    bool isLoading() const { return waiting || ! queue.empty(); }

    /** Called when a plugin starts to load, with its name, and at the end, with an empty name. */
    std::function<void (const juce::String& loading, const juce::String& problem)> onProgress;

private:
    void openLast();
    bool waiting = false; // The last session is not open yet, so nothing may be saved over it.
    static constexpr int master = AudioEngine::numTracks; // In the place of a track.
    struct Job { int track; PluginRack::Slot slot; juce::var saved; };

    juce::var describe();
    void apply (const juce::var&);
    void loadNext();
    void report (const juce::String& loading) { if (onProgress) onProgress (loading, problems.joinIntoString (" ")); }
    juce::File fileFor (const juce::String& name) const;
    void timerCallback() override;

    AudioEngine& engine;
    PluginLibrary& library;
    const AppFolders& folders;
    std::deque<Job> queue;
    juce::StringArray problems;
    juce::String currentName;

    JUCE_DECLARE_WEAK_REFERENCEABLE (SessionStore)
};
