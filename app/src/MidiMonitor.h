#pragma once

#include <deque>

#include <juce_audio_devices/juce_audio_devices.h>

/** Listens to every MIDI input and keeps the latest messages for the screen. It never sends. */
class MidiMonitor final : private juce::MidiInputCallback
{
public:
    MidiMonitor();
    ~MidiMonitor() override;

    void rescan();

    /** Adds a message as if it came from a port. The app test uses it. */
    void inject (const juce::String& portName, const juce::MidiMessage&);

    /** Returns the controller messages since the last call. */
    struct Controller { juce::String port; int channel, number, value; };
    std::vector<Controller> takeControllers();

    /** Returns the keys that went down or up since the last call. */
    struct Note { juce::String port; int note; bool down; };
    std::vector<Note> takeNotes();

    /** Returns the ports and messages if something changed since the last call, else void. */
    juce::var takeChanges (bool evenIfUnchanged = false);

private:
    struct Port
    {
        juce::String name, identifier;
        std::unique_ptr<juce::MidiInput> input;
        int count = 0;
    };
    struct Entry { juce::String port, text, raw; };

    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void add (const juce::String& identifier, const juce::MidiMessage&);

    juce::CriticalSection lock; // The MIDI threads and the message thread use it. The audio thread does not.
    juce::OwnedArray<Port> ports;
    std::deque<Entry> recent;
    std::vector<Controller> controllers;
    std::vector<Note> notes;
    bool changed = true;
    juce::MidiDeviceListConnection connection;
};
