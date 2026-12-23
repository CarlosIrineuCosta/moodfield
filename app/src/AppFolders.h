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
    juce::File windowFile() const   { return data.getChildFile ("window.txt"); }
    juce::File logFile() const      { return data.getChildFile ("logs/moodfield.log"); }
    juce::File webView() const      { return data.getChildFile ("webview2"); }
};
