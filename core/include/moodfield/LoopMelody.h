#pragma once

#include <array>
#include <cstdint>
#include <span>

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

    /** One long note at a time, for bells and other spacious sounds. */
    void setSingle (bool shouldBeSingle) noexcept;

    /** The chord holds MIDI notes. The melody stays clear of the others, which can be -1. */
    void process (std::span<const int> chord, std::span<const int> others, float speed, int numSamples) noexcept;

    /** MIDI notes, or -1 for a silent loop. */
    const std::array<int, numLoops>& notes() const noexcept { return current; }

private:
    struct Loop
    {
        std::array<int, 2> hits {};
        int position = 0, stepsLeft = 0;
    };
    std::uint32_t random() noexcept;
    int choose (std::size_t loop, std::span<const int> chord, std::span<const int> others) noexcept;

    double rate = 48000.0, untilStep = 0.0;
    std::uint32_t firstSeed = 1, seed = 1;
    bool single = false;
    int last = 74;
    std::array<Loop, numLoops> loops {};
    std::array<int, numLoops> current { -1, -1, -1, -1 };
};
}
