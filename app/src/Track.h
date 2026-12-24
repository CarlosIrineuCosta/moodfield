#pragma once

#include <moodfield/ChordWalk.h>
#include <moodfield/LoopMelody.h>
#include <moodfield/NoteWeaver.h>
#include <moodfield/Parts.h>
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
    std::atomic<float> levelDb { 0.0f }, pan { 0.0f };
    // A new track adds nothing of its own to the instrument.
    std::atomic<float> space { 0.3f }, movement { 0.0f }, brightness { 1.0f };
    std::atomic<float> density { 0.5f }, length { shortLength };
    static constexpr float shortLength = 0.664f; // 2.4 seconds.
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

    /** Audio thread. Plays the bass and the melody. The melody listens to the chord and to the other tracks. */
    void playParts (const moodfield::ChordWalk&, std::span<const int> others, float speed, int numSamples) noexcept;
    static constexpr int notesForOthers = moodfield::LoopMelody::numLoops + 3;
    /** The melody, the bass and the extra notes of a dense chord. -1 is a silent note. */
    std::array<int, notesForOthers> partNotes() const noexcept;
    void resetParts() noexcept;

    /** Audio thread. Adds the track to the mix. */
    void process (const Block&, const std::array<float*, 2>& output) noexcept;

private:
    void collectNotes (const Block&) noexcept;

    std::atomic<bool> open { true }, closed { false };

    // Audio thread only.
    moodfield::NoteWeaver weaver;
    moodfield::LoopMelody melody;
    moodfield::BassPart bass;
    std::array<int, 6> chordNotes { -1, -1, -1, -1, -1, -1 };
    moodfield::ToneMotion motion;
    juce::MidiBuffer midi;
    std::array<std::vector<float>, 2> mix;
    std::array<float, 2> sideGain {};
    float gate = 0.0f;
};
