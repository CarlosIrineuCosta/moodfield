#pragma once

#include <array>
#include <cstdint>
#include <span>

#include <moodfield/NoteWeaver.h>
#include <moodfield/StepClock.h>

namespace moodfield
{
/** A line of short notes on the shared clock, one at a time. Each note has an exact sample in the block.
    It plays only notes of the chord, so it follows the harmony and never leads it.
    It never allocates and never locks. */
class RunningLine
{
public:
    /** The arpeggio walks through the notes of the chord. The rhythm repeats its bass. */
    enum class Kind { arpeggio, rhythm };
    enum Walk { up, down, upAndDown, wander, numWalks };
    enum Pattern { steady, offBeat, rolling, octaves, numPatterns };

    void prepare (int variation) noexcept;
    void reset() noexcept;

    void setKind (Kind) noexcept;
    void setStyle (int walkOrPattern) noexcept { style = walkOrPattern; }
    void setDensity (float) noexcept;
    void setSeconds (float seconds) noexcept { length = seconds; }

    /** The line stays clear of the chord and of the others, which can be -1. */
    void process (std::span<const int, 4> chord, std::span<const int> others, const StepClock&, double sampleRate, int numSamples) noexcept;

    std::span<const NoteWeaver::Event> events() const noexcept { return { list.data(), used }; }
    int note() const noexcept { return current; }

private:
    void add (int note, bool on, int sample, int velocity = 0) noexcept;
    void end (int sample) noexcept;
    int choose (std::int64_t tick, std::span<const int, 4> chord, std::span<const int> others) noexcept;
    std::uint32_t random() noexcept;

    Kind kind = Kind::arpeggio;
    int style = 0;
    float density = 0.5f, length = 0.2f;
    double left = 0.0; // Samples until the note ends.
    int current = -1;
    std::uint32_t firstSeed = 1, seed = 1;
    std::array<int, 8> wandering {};
    std::array<NoteWeaver::Event, 64> list {};
    std::size_t used = 0;
};
}
