#pragma once

#include <moodfield/ChordWalk.h>
#include <moodfield/CounterMelody.h>
#include <moodfield/LoopMelody.h>
#include <moodfield/NoteWeaver.h>
#include <moodfield/Parts.h>
#include <moodfield/RunningLine.h>
#include <moodfield/StepClock.h>
#include <moodfield/ToneMotion.h>

#include "PluginRack.h"
#include "Take.h"

/** One instrument with its effects, notes and mixer controls.
    The message thread changes the atomic values. The audio thread reads them. */
class Track
{
public:
    /** What the app plays on this track. The player's own keys always sound too. */
    enum class Notes { chord, bass, melody, single, one, keys, melody2, arpeggio, rhythm, numNotes };

    /** One table describes every mode for the engine, the sessions and the screen. */
    struct Mode
    {
        const char* id;
        const char* text;
        bool density, length;            // The controls that work in this mode.
        const char* styleLabel;
        std::vector<const char*> styles; // The choices of this mode, or none.
    };
    static const Mode& modeOf (Notes);
    static juce::var describeModes();
    static const char* nameOf (Notes notes) { return modeOf (notes).id; }
    static Notes notesFrom (const juce::String& name);
    void setNotes (Notes) noexcept;
    void setStyle (int) noexcept;

    /** What all tracks share during one audio block. */
    struct Block
    {
        const moodfield::ChordWalk& chords;
        const moodfield::StepClock& clock;
        Take& take;
        bool playing, automatic, clearing, clearingStarts, anySolo;
        double rate;
        float speed;
        int numSamples;
    };

    PluginRack rack;
    /** One of the two instruments. Its gain brings the sounds to the same level. */
    struct Voice
    {
        juce::String sound, soundId; // The chosen sound, for the screen.
        std::atomic<float> gain { 1.0f };
    };
    std::array<Voice, 2> voices;
    Voice& voice (PluginRack::Slot slot) { return voices[slot == PluginRack::instrument2 ? 1 : 0]; }
    std::atomic<float> blend { 0.0f }; // From the first instrument to the second one.
    std::array<juce::var, PluginRack::numSlots> missing; // Saved plugins that did not load. The app saves them again.

    std::atomic<Notes> notes { Notes::keys };
    std::atomic<int> style { 0 }; // One of the styles of the mode.
    std::atomic<bool> mute { false }, solo { false };
    std::atomic<float> levelDb { 0.0f }, pan { 0.0f };
    // A new track adds nothing of its own to the instrument.
    std::atomic<float> space { 0.3f }, movement { 0.0f }, brightness { 1.0f };
    std::atomic<float> density { 0.5f }, length { shortLength };
    static constexpr float shortLength = 0.664f; // 2.4 seconds.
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

    /** Audio thread. Plays the part of this track. It listens to the chord, to the other tracks and to the first melody. */
    void playParts (const moodfield::ChordWalk&, const moodfield::StepClock&, std::span<const int> others, const moodfield::Lead&, float speed, int numSamples) noexcept;
    static constexpr int notesForOthers = moodfield::LoopMelody::numLoops + 5;
    /** The melodies, the bass, the running line and the extra notes of a dense chord. -1 is a silent note. */
    std::array<int, notesForOthers> partNotes() const noexcept;
    void resetParts() noexcept;
    bool leads() const noexcept { return notes == Notes::melody || notes == Notes::single; }
    moodfield::Lead lead() const noexcept { return melody.lead(); }

    /** Audio thread. Call it for one track after the other. */
    void collectNotes (const Block&) noexcept;
    /** Audio thread or a helper. The tracks can do this at the same time. */
    void render (const Block&) noexcept;
    /** Audio thread, after render(). */
    void addTo (const std::array<float*, 2>& output, int numSamples) noexcept;

private:
    std::atomic<bool> open { true }, closed { false };

    // Audio thread only.
    moodfield::NoteWeaver weaver;
    moodfield::LoopMelody melody;
    moodfield::BassPart bass;
    moodfield::CounterMelody second;
    moodfield::RunningLine line;
    Notes modeBefore = Notes::numNotes, lineBefore = Notes::numNotes;
    int trackIndex = 0;
    double sampleRate = 48000.0;
    std::array<int, 6> chordNotes { -1, -1, -1, -1, -1, -1 };
    moodfield::ToneMotion motion;
    juce::MidiBuffer midi;
    std::array<std::vector<float>, 2> mix;
    std::array<float, 2> sideGain {};
    float gate = 0.0f;
    bool rendered = false;
};
