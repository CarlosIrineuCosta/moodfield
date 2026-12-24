#pragma once

#include <cstdint>

namespace moodfield
{
/** The clock that all parts and all plugins share. One step is 0.6 seconds at normal speed.
    The tempo for the plugins stays between 70 and 140 BPM. It counts one, two or more beats for each step,
    so a delay that follows the tempo always fits the steps. It never allocates and never locks. */
class StepClock
{
public:
    static constexpr double stepSeconds = 0.6;

    void prepare (double sampleRate) noexcept;
    void reset() noexcept { from = to = 0.0; }

    /** Moves on by one audio block. The other functions then describe this block. */
    void process (float speed, int numSamples) noexcept;

    double steps() const noexcept { return from; }        // At the start of the block.
    double tempo() const noexcept { return bpm; }
    double beats() const noexcept { return from * bpm / (100.0 * pace); }
    double untilStep() const noexcept;                    // Seconds at normal speed.

    /** Calls the function with the number and the sample of each tick in this block. */
    template <typename Function>
    void eachTick (int ticksPerStep, Function&& function) const noexcept
    {
        const auto length = to - from;
        if (length <= 0.0)
            return;
        for (auto tick = firstTick (ticksPerStep); static_cast<double> (tick) / ticksPerStep < to; ++tick)
        {
            const auto place = (static_cast<double> (tick) / ticksPerStep - from) / length;
            const auto sample = static_cast<int> (place * samples);
            function (tick, sample < 0 ? 0 : sample >= samples ? samples - 1 : sample);
        }
    }

    static double paceOf (float speed) noexcept;
    static double tempoOf (float speed) noexcept;

private:
    std::int64_t firstTick (int ticksPerStep) const noexcept;

    double rate = 48000.0, from = 0.0, to = 0.0, pace = 1.0, bpm = 100.0;
    int samples = 0;
};
}
