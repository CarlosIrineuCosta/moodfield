#pragma once

#include <array>
#include <cstdint>

namespace moodfield
{
/** Chooses the notes that an instrument plays: a bass and three upper voices. The chord changes
    every 24 seconds at normal speed, one voice at a time. Between changes an upper voice moves.
    Every mood uses a scale without semitones, so no two notes can clash.
    It never allocates and never locks. */
class ChordWalk
{
public:
    static constexpr int numMoods = 5;
    static constexpr int numVoices = 4;

    void prepare (double sampleRate) noexcept;

    /** Goes back to the first chord of the mood. */
    void reset() noexcept;
    void setMood (int index) noexcept;
    void setSpeed (float newSpeed) noexcept;

    /** Starts the next chord soon. */
    void nextChord() noexcept;
    void process (int numSamples) noexcept;

    /** MIDI notes. Voice 0 is the bass. */
    const std::array<int, numVoices>& notes() const noexcept { return current; }

    /** The scale of the mood, in semitones above D. */
    const std::array<int, 5>& scale() const noexcept;

private:
    void choose (int newChord, double secondsBetweenVoices) noexcept;
    void moveOneVoice() noexcept;
    std::uint32_t random() noexcept;

    double rate = 48000.0, speed = 1.0;
    double untilChord = 0.0, untilMove = 0.0, untilVoice = 0.0, voiceGap = 0.0; // Seconds at normal speed.
    int mood = 0, chord = 0;
    std::uint32_t seed = 1;
    std::array<int, numVoices> current {}, target {};
};
}
