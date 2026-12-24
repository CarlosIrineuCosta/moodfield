#pragma once

#include <moodfield/ControlMap.h>

#include "AppFolders.h"
#include "AudioEngine.h"
#include "MidiMonitor.h"

/** Connects a MIDI controller, such as the BCR2000, to the tracks and to the main controls. The keys of a MIDI
    keyboard play the selected track. It sends only
    Control Change messages back, so it never changes what the controller stores. */
class ControlSurface final : private juce::Timer
{
public:
    /** In test mode it hears only the test port, and it sends nothing to a real device. */
    ControlSurface (AudioEngine&, MidiMonitor&, const AppFolders&, bool isTest);

    void learn (int target, bool thenTheRest);
    void skip();
    void stopLearning();
    void forget (int target);

    /** Returns the list of controls if it changed since the last call, else void. */
    juce::var takeChanges (bool evenIfUnchanged = false);

    /** Returns the name of the control that the player moved last, once for each movement, else void. */
    juce::var takeMoved();

    static constexpr const char* testPort = "Test port";

private:
    struct Function
    {
        moodfield::ControlMap::Target target;
        juce::String group, label;
        std::function<float()> get;
        std::function<void (float)> set;
    };
    static std::vector<Function> functionsFor (AudioEngine&);

    void timerCallback() override;
    void sendFeedback();
    void send (const moodfield::ControlMap::Message&);
    void load();
    void save();

    AudioEngine& engine;
    MidiMonitor& midi;
    const juce::File file;
    const bool testMode;
    const std::vector<Function> functions;
    moodfield::ControlMap map;
    std::map<juce::String, std::unique_ptr<juce::MidiOutput>> outputs; // By the name of the input port.
    juce::StringArray sentInTest;
    std::optional<std::size_t> lastLearning;
    std::array<int, 128> keyTracks; // Where each key of a MIDI keyboard went down, or -1.
    std::optional<std::size_t> moved;
    int ticks = 0;
    bool changed = true;
    juce::MidiDeviceListConnection connection;
};
