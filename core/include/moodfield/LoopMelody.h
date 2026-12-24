#pragma once

#include <array>
#include <cstdint>
#include <span>

#include <moodfield/CounterMelody.h>

namespace moodfield
{
/** Sparse notes from loops of unequal length, so the melody almost never repeats. It plays the notes
    of the chord and keeps at least a third away from every other note.
    It never allocates and never locks. */
class LoopMelody
{
public:
    static constexpr int numLoops = 4;

    /** Each variation plays another line. */
    void prepare (double sampleRate, int variation = 0) noexcept;
    void reset() noexcept;
    void startAfter (double seconds) noexcept { untilStep = seconds; } // Joins the steps of the other parts.

    /** One long note at a time, for bells and other spacious sounds. */
    void setSingle (bool shouldBeSingle) noexcept;

    /** Density goes from a rare note at 0 to a busy line at 1. The middle is a calm melody. */
    void setDensity (float) noexcept;

    /** How long a note sounds. A held note ends when the next note of its loop starts. */
    void setSeconds (float seconds) noexcept { length = seconds; }

    /** The chord holds MIDI notes. The melody stays clear of the others, which can be -1. */
    void process (std::span<const int> chord, std::span<const int> others, float speed, int numSamples) noexcept;

    /** MIDI notes, or -1 for a silent loop. */
    const std::array<int, numLoops>& notes() const noexcept { return current; }
    Lead lead() const noexcept;

private:
    struct Loop
    {
        std::array<int, 6> hits {};
        int position = 0;
    };
    std::uint32_t random() noexcept;
    int choose (std::size_t loop, std::span<const int> chord, std::span<const int> others) noexcept;

    double rate = 48000.0, untilStep = 0.0;
    std::uint32_t firstSeed = 1, seed = 1, starts = 0;
    bool single = false;
    float length = 2.4f;
    std::size_t hitsUsed = 2;
    unsigned chance = 100; // Percent of the hits that sound.
    int last = 74;
    std::array<Loop, numLoops> loops {};
    std::array<int, numLoops> current { -1, -1, -1, -1 };
    std::array<double, numLoops> left {}; // Samples until each note ends.
};
}
