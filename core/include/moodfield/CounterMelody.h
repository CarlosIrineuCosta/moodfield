#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace moodfield
{
/** What a second melody hears of the first one. */
struct Lead
{
    int note = -1;            // The newest note, or -1 before the first one.
    int lowest = -1, highest = -1; // Of all its notes that sound now, or -1.
    std::uint32_t starts = 0; // Counts the notes.
};

/** One calm voice that relates to another melody. It takes small steps between the notes of the chord.
    It never allocates and never locks. */
class CounterMelody
{
public:
    /** Higher and lower keep to one side of the first melody. Answer waits for it and moves the other way.
        Free ignores where it plays. */
    enum Relation { higher, lower, answer, free, numRelations };

    void prepare (double sampleRate, int variation = 0) noexcept;
    void reset() noexcept;
    void startAfter (double seconds) noexcept { untilStep = seconds; }

    void setRelation (int relation) noexcept { style = relation; }
    void setDensity (float) noexcept;
    void setSeconds (float seconds) noexcept { length = seconds; }

    /** The line stays clear of the others, which can be -1. */
    void process (std::span<const int> chord, std::span<const int> others, const Lead&, float speed, int numSamples) noexcept;

    int note() const noexcept { return current; }

private:
    std::uint32_t random() noexcept;
    int choose (std::span<const int> chord, std::span<const int> others, const Lead&) noexcept;
    bool keepsPlace (int note, const Lead&) const noexcept;

    double rate = 48000.0, untilStep = 0.0, left = 0.0;
    std::uint32_t firstSeed = 1, seed = 1, heard = 0;
    float density = 0.5f, length = 2.4f;
    int style = higher, current = -1, last = 69, leadBefore = -1, direction = 0;
    int wait = -1;                      // Steps until the answer, or -1.
    std::array<int, 2> position {}, hit {};
};
}
