#pragma once

#include <juce_core/juce_core.h>
#include <moodfield/EnvConfig.h>

/** All files that the app writes stay in one data folder. The app never uses AppData. */
struct AppFolders
{
    static AppFolders find();
    moodfield::EnvConfig loadEnv() const;

    juce::File data;

    juce::File settingsFile() const { return data.getChildFile ("settings.json"); }
    juce::File controlsFile() const { return data.getChildFile ("controls.json"); } // The learned MIDI controls.
    juce::File linksFile() const    { return data.getChildFile ("plugin-links.json"); } // Which control of a plugin follows Space.
    juce::File windowFile() const   { return data.getChildFile ("window.txt"); }
    juce::File sessionFile() const  { return data.getChildFile ("session.json"); }
    juce::File autosaveFile() const { return data.getChildFile ("session-autosave.json"); }
    juce::File sessions() const     { return data.getChildFile ("sessions"); } // The sessions that the player names.
    juce::File recordings() const   { return data.getChildFile ("recordings"); } // The MIDI files.
    juce::File schemesFile() const  { return data.getChildFile ("schemes.json"); } // The player's own colours.
    juce::File loadingFile() const  { return data.getChildFile ("session-loading.txt"); }
    juce::File logFile() const      { return data.getChildFile ("logs/moodfield.log"); }
    juce::File page() const         { return data.getChildFile ("page"); } // The screen. The app writes it at each start.
    juce::File webView() const      { return data.getChildFile ("webview2"); }
};
