#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

/** One instrument and two effects after it. Call every method on the message thread,
    except process(). The audio thread never waits for the message thread. */
class PluginRack
{
public:
    enum Slot { instrument, effect1, effect2, numSlots };

    PluginRack();
    ~PluginRack();

    /** Returns the problem, or an empty string. The caller must fade out first.
        The state is what getState() returned, or empty. */
    juce::String load (Slot, const juce::PluginDescription&, const juce::MemoryBlock& state = {});
    juce::MemoryBlock getState (Slot) const;
    juce::PluginDescription description (Slot) const;
    void remove (Slot);

    /** Gives a Surge XT preset file to the loaded Surge XT. The caller must fade out first.
        If wanted, it also measures how loud the preset plays a chord. */
    bool loadSurgePreset (const juce::File&, float* loudnessDb = nullptr);

    void openWindow (Slot, juce::Point<int> position);
    bool has (Slot slot) const { return slots[slot].plugin != nullptr; }
    bool hasPlayer() const noexcept { return slots[instrument].live.load() != nullptr; } // For the audio thread.
    juce::String name (Slot slot) const { return has (slot) ? slots[slot].plugin->getName() : juce::String(); }

    /** The device calls these before the first and after the last callback. */
    void prepare (double sampleRate, int blockSize);
    void deviceStopped() { running = false; }

    /** Stops the plugins and starts them again. This clears notes and reverb tails. */
    void restart();

    /** Audio thread. Returns two channels, or nullptr when nothing is loaded. */
    const float* const* process (juce::MidiBuffer&, int numSamples) noexcept;

private:
    struct Window;
    struct Item
    {
        std::unique_ptr<juce::AudioPluginInstance> plugin;
        std::unique_ptr<Window> window;
        juce::AudioBuffer<float> buffer;
        std::atomic<juce::AudioPluginInstance*> live { nullptr }; // The audio thread reads only this pointer.
    };

    bool detach (Slot);
    float measure (juce::AudioPluginInstance&);
    void attach (Slot);

    juce::AudioPluginFormatManager formats;
    std::array<Item, numSlots> slots;
    double rate = 48000.0;
    int block = 512;
    std::atomic<bool> running { false };
    std::atomic<juce::uint32> passes { 0 };
    juce::MidiBuffer noMidi;
    static constexpr std::array allSlots { instrument, effect1, effect2 };
};
