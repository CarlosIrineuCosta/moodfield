#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "AppFolders.h"
#include "AudioEngine.h"
#include "ControlSurface.h"
#include "MidiMonitor.h"
#include "PluginLibrary.h"
#include "SessionStore.h"
#include "SoundBanks.h"
#include "SpaceLinks.h"

/** The WebView and its messages. The audio engine lives outside it. */
class MainView final : public juce::Component, private juce::Timer
{
public:
    MainView (AudioEngine&, MidiMonitor&, PluginLibrary&, SessionStore&, ControlSurface&, SpaceLinks&, const AppFolders&);
    ~MainView() override;
    void resized() override { browser.setBounds (getLocalBounds()); }

private:
    void handleCommand (const juce::var&);
    void openDevice (const juce::String& type, const juce::String& device, double rate, int buffer);
    void openSavedDevice();
    void sendState();
    void sendRack (const juce::String& loading = {});
    void sendRackNow();
    void sendSchemes();
    juce::String saveTake (bool automatic);
    void setTrack (Track&, const juce::String& key, const juce::var& value);
    void loadPlugin (bool onMaster, int trackIndex, PluginRack::Slot, const juce::String& id);
    void playSound (int trackIndex, PluginRack::Slot, const juce::String& id);
    void readBanks();
    juce::File surgeData() const;
    void timerCallback() override;

    AudioEngine& engine;
    MidiMonitor& midi;
    PluginLibrary& library;
    SessionStore& session;
    ControlSurface& controls;
    SpaceLinks& links;
    SoundBanks banks;
    const AppFolders& folders;
    juce::String error, rackError, notice, loadingNow;
    juce::Time schemesTime;
    int ticks = 0;
    bool wasPlaying = false;
    struct Browser final : juce::WebBrowserComponent
    {
        using WebBrowserComponent::WebBrowserComponent;
        bool pageAboutToLoad (const juce::String&) override;
    };
    Browser browser;
};
