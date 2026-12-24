#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "ProcessCost.h"

/** One or two instruments, a blend between them, and three effects after it. The third one is the reverb of a track. The master uses only
    the three effects. Call every method on the message thread,
    except process(). The audio thread never waits for the message thread. */
class PluginRack
{
public:
    // The second instrument came later. It is the last one, so the older sessions stay correct.
    enum Slot { instrument, effect1, effect2, effect3, instrument2, numSlots };
    static constexpr bool isInstrument (Slot slot) { return slot == instrument || slot == instrument2; }
    static constexpr auto reverb = effect3;

    PluginRack();
    ~PluginRack();

    /** Returns the problem, or an empty string. The caller must fade out first.
        The state is what getState() returned, or empty. beforeChange runs when the new plugin is ready. */
    juce::String load (Slot, const juce::PluginDescription&, const juce::MemoryBlock& state = {}, const std::function<void()>& beforeChange = {});
    juce::MemoryBlock getState (Slot) const;
    juce::PluginDescription description (Slot) const;
    void remove (Slot);

    /** Gives a Surge XT preset file to the loaded Surge XT. The caller must fade out first.
        If wanted, it also measures how loud the preset plays a chord. */
    bool loadSurgePreset (Slot, const juce::File&, float* loudnessDb = nullptr);

    juce::AudioPluginInstance* plugin (Slot slot) const { return slots[slot].plugin.get(); }
    /** The loudest sample after this plugin since the last call. */
    float takePeak (Slot slot) noexcept { return slots[slot].peak.exchange (0.0f); }
    /** The longest time that this plugin needed for one block since the last call. */
    double takeSlowestMs (Slot slot) noexcept { return slots[slot].slowestMs.exchange (0.0); }
    /** The work of one plugin since the last call. */
    struct Cost { double meanMs, worstMs, cores, memoryMb; };
    Cost takeCost (Slot, double seconds);
    juce::uint32 revision (Slot slot) const { return slots[slot].revision; } // Changes with each plugin.
    bool isRestored (Slot slot) const { return slots[slot].restored; }       // It came with saved settings.

    /** Mixes the sound before and after the reverb, for a plugin without its own mix control. */
    void setReverbMix (float wet) noexcept { reverbMix = wet; }

    /** 0 is the first instrument, 1 the second one. The gain changes only the second one.
        An instrument without a partner always plays at its full level. */
    void setBlend (float amount, float gainOfSecond) noexcept { blend = amount; secondGain = gainOfSecond; }

    /** Every plugin asks it for the tempo. It must outlive the rack. */
    void setPlayHead (juce::AudioPlayHead* head) noexcept { playHead = head; }

    void openWindow (Slot, juce::Point<int> position);
    bool has (Slot slot) const { return slots[slot].plugin != nullptr; }
    bool hasPlayer() const noexcept { return slots[instrument].live.load() != nullptr || slots[instrument2].live.load() != nullptr; } // For the audio thread.
    juce::String name (Slot slot) const { return has (slot) ? slots[slot].plugin->getName() : juce::String(); }

    /** The device calls these before the first and after the last callback. */
    void prepare (double sampleRate, int blockSize);
    void deviceStopped() { running = false; }

    /** Stops the plugins and starts them again. This clears notes and reverb tails. */
    void restart();

    /** Audio thread. Returns two channels, or nullptr when nothing is loaded. */
    const float* const* process (juce::MidiBuffer&, int numSamples) noexcept;

    /** Audio thread. Sends two channels through the effects only. */
    void processEffects (float* left, float* right, int numSamples) noexcept;

private:
    struct Window;
    struct Item
    {
        std::unique_ptr<juce::AudioPluginInstance> plugin;
        std::unique_ptr<Window> window;
        juce::AudioBuffer<float> buffer;
        juce::uint32 revision = 0;
        bool restored = false;
        std::atomic<float> peak { 0.0f };
        std::atomic<double> slowestMs { 0.0 }, worstMs { 0.0 }, totalMs { 0.0 };
        std::atomic<int> runs { 0 };
        std::unique_ptr<ProcessCost::NewThreads> threads;
        double threadSeconds = 0.0, totalMsBefore = 0.0, memoryMb = 0.0;
        int runsBefore = 0;
        std::atomic<juce::AudioPluginInstance*> live { nullptr }; // The audio thread reads only this pointer.
    };

    void keepPeak (Slot, const juce::AudioBuffer<float>&, int numSamples) noexcept;
    bool play (Slot, juce::MidiBuffer&, int numSamples, float gain) noexcept;
    void runEffects (float* const* audio, int numSamples) noexcept;
    void run (Slot, juce::AudioPluginInstance&, juce::AudioBuffer<float>&, juce::MidiBuffer&) noexcept;
    bool detach (Slot);
    float measure (juce::AudioPluginInstance&);
    void warmUp (juce::AudioPluginInstance&);
    void attach (Slot);

    juce::AudioPluginFormatManager formats;
    std::array<Item, numSlots> slots;
    juce::AudioPlayHead* playHead = nullptr;
    double rate = 48000.0;
    int block = 512;
    std::atomic<bool> running { false };
    std::atomic<juce::uint32> passes { 0 };
    std::atomic<float> reverbMix { 1.0f };
    float reverbMixNow = 1.0f; // Audio thread only.
    std::atomic<float> blend { 0.0f }, secondGain { 1.0f };
    std::array<float, 2> blendNow { 1.0f, 0.0f }; // Audio thread only.
    juce::AudioBuffer<float> sum;
    juce::MidiBuffer noMidi, midiOfSecond;
    static constexpr std::array allSlots { instrument, effect1, effect2, effect3, instrument2 };
};
