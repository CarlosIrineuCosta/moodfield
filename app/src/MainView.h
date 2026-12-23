#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "AppFolders.h"
#include "AudioEngine.h"
#include "MidiMonitor.h"
#include "PluginLibrary.h"

/** The WebView and its messages. The audio engine lives outside it. */
class MainView final : public juce::Component, private juce::Timer
{
public:
    MainView (AudioEngine&, MidiMonitor&, PluginLibrary&, const AppFolders&);
    void resized() override { browser.setBounds (getLocalBounds()); }

private:
    void handleCommand (const juce::var&);
    void openDevice (const juce::String& type, const juce::String& device, double rate, int buffer);
    void openSavedDevice();
    void sendState();
    void sendRack (const juce::String& loading = {});
    void loadPlugin (const juce::String& id);
    void playSound (const juce::String& name);
    juce::File surgeData() const;
    void timerCallback() override;

    AudioEngine& engine;
    MidiMonitor& midi;
    PluginLibrary& library;
    const AppFolders& folders;
    juce::String error, rackError, sound;
    bool wasPlaying = false;
    juce::WebBrowserComponent browser;
};
