#pragma once

#include <moodfield/ChordWalk.h>
#include <moodfield/LoopMelody.h>
#include <moodfield/NoteWeaver.h>
#include <moodfield/ToneMotion.h>

#include "PluginRack.h"

/** One instrument with its effects, notes and mixer controls.
    The message thread changes the atomic values. The audio thread reads them. */
class Track
{
public:
    /** What the app plays on this track. The player's own keys always sound too. */
    enum class Notes { chord, bass, melody, single, one, keys, numNotes };
    static const char* nameOf (Notes);
    static Notes notesFrom (const juce::String& name);

    /** What all tracks share during one audio block. */
    struct Block
    {
        const moodfield::ChordWalk& chords;
        bool playing, automatic, clearing, clearingStarts, anySolo;
        double rate;
        float speed;
        int numSamples;
    };

    PluginRack rack;
    juce::String sound, soundId; // The chosen sound, for the screen.
    std::array<juce::var, PluginRack::numSlots> missing; // Saved plugins that did not load. The app saves them again.

    std::atomic<Notes> notes { Notes::keys };
    std::atomic<bool> mute { false }, solo { false };
    std::atomic<float> levelDb { 0.0f }, pan { 0.0f }, space { 0.45f }, movement { 0.4f }, brightness { 0.75f };
    std::atomic<float> soundGain { 1.0f }; // Brings the sounds to the same level.
    std::array<std::atomic<bool>, 128> keys {};

    // The screen reads these.
    std::array<std::atomic<juce::uint64>, 2> sounding {}; // One bit for each note.
    std::atomic<float> peak { 0.0f };

    void releaseKeys() noexcept;
    bool hasKeys() const noexcept;

    /** Fades this track out, calls the function, and fades the track in. The other tracks keep playing. */
    template <typename Function>
    auto whileSilent (bool deviceRuns, Function&& change)
    {
        open = false;
        for (int i = 0; i < 100 && deviceRuns && ! closed; ++i)
            juce::Thread::sleep (5);
        auto result = change();
        open = true;
        return result;
    }

    /** Each index gets another melody. */
    void prepare (double rate, int blockSize, int index);
    void resetTone() noexcept { motion.reset(); }

    /** Audio thread. The melody listens to the chord and to the melodies of the other tracks. */
    void playMelody (std::span<const int> chord, std::span<const int> others, float speed, int numSamples) noexcept;
    std::span<const int> melodyNotes() const noexcept { return melody.notes(); }
    void resetMelody() noexcept { melody.reset(); }

    /** Audio thread. Adds the track to the dry output and to the shared reverb. */
    void process (const Block&, const std::array<float*, 2>& dry, const std::array<float*, 2>& send) noexcept;

private:
    void collectNotes (const Block&) noexcept;

    std::atomic<bool> open { true }, closed { false };

    // Audio thread only.
    moodfield::NoteWeaver weaver;
    moodfield::LoopMelody melody;
    moodfield::ToneMotion motion;
    juce::MidiBuffer midi;
    std::array<std::vector<float>, 2> mix;
    std::array<float, 2> dryGain {}, sendGain {};
    float gate = 0.0f;
};
