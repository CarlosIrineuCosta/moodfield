#pragma once

#include <array>
#include <cstdint>

namespace moodfield
{
/** Sparse single notes from four loops of unequal length, so the melody almost never repeats.
    The loops slide against each other, as in tape music. It never allocates and never locks. */
class LoopMelody
{
public:
    static constexpr int numLoops = 4;

    void prepare (double sampleRate) noexcept;
    void reset() noexcept;

    /** The scale is in semitones above D. */
    void process (const std::array<int, 5>& scale, float speed, int numSamples) noexcept;

    /** MIDI notes, or -1 for a silent loop. */
    const std::array<int, numLoops>& notes() const noexcept { return current; }

private:
    struct Hit { int step = 0, degree = 0; };
    struct Loop
    {
        std::array<Hit, 2> hits {};
        int position = 0, stepsLeft = 0;
    };
    std::uint32_t random() noexcept;
    Hit newHit (int length) noexcept;

    double rate = 48000.0, untilStep = 0.0;
    std::uint32_t seed = 1;
    std::array<Loop, numLoops> loops {};
    std::array<int, numLoops> current { -1, -1, -1, -1 };
};
}
