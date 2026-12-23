#include <moodfield/LoopMelody.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace moodfield
{
static constexpr std::array lengths { 13, 17, 23, 29 }; // Steps.
static constexpr std::array lowest { 60, 64, 72, 76 };  // Each loop has its own octave.
static constexpr double stepSeconds = 0.6;

/** True if two notes are a minor second apart, in any octave. */
static bool clashesWith (int note, std::span<const int> others) noexcept
{
    return std::any_of (others.begin(), others.end(), [note] (int other)
    {
        const auto distance = std::abs (note - other) % 12;
        return other >= 0 && (distance == 1 || distance == 11);
    });
}

std::uint32_t LoopMelody::random() noexcept
{
    seed = seed * 1664525u + 1013904223u;
    return seed >> 16;
}

void LoopMelody::prepare (double sampleRate, int variation) noexcept
{
    rate = std::max (8000.0, sampleRate);
    firstSeed = 1u + 7919u * static_cast<std::uint32_t> (variation);
    reset();
}

void LoopMelody::reset() noexcept
{
    seed = firstSeed;
    untilStep = 0.0;
    last = 74;
    current.fill (-1);
    for (std::size_t i = 0; i < loops.size(); ++i)
    {
        loops[i] = {};
        for (auto& hit : loops[i].hits)
            hit = static_cast<int> (random() % static_cast<unsigned> (lengths[i]));
    }
    loops[0].hits[0] = 1; // The first note comes soon.
}

void LoopMelody::setSingle (bool shouldBeSingle) noexcept
{
    if (single != shouldBeSingle)
    {
        single = shouldBeSingle;
        reset();
    }
}

int LoopMelody::choose (std::size_t loop, std::span<const int> chord, std::span<const int> others) noexcept
{
    const auto low = single ? 62 : lowest[loop], high = single ? 86 : low + 11;
    const auto isClose = [] (int a, int b) { return b >= 0 && std::abs (a - b) < 3; };
    for (int attempt = 0; attempt < 24; ++attempt)
    {
        auto note = chord[random() % chord.size()];
        while (note < low)
            note += 12;
        if (single)
            note += 12 * static_cast<int> (random() % 2);
        if (note < 0 || note > high || note == last || (single && std::abs (note - last) > 12))
            continue;

        if (clashesWith (note, chord) || clashesWith (note, others) || clashesWith (note, current))
            continue;
        const auto taken = [&] (int other) { return isClose (note, other); };
        if (std::none_of (others.begin(), others.end(), taken)
            && (single || std::none_of (current.begin(), current.end(), taken)))
            return note;
    }
    return -1; // Silence is better than a wrong note.
}

void LoopMelody::process (std::span<const int> chord, std::span<const int> others, float speed, int numSamples) noexcept
{
    // A new chord or mood can make an old note wrong, so that note ends at once.
    for (std::size_t i = 0; i < loops.size(); ++i)
        if (current[i] >= 0 && (clashesWith (current[i], chord) || clashesWith (current[i], others)))
        {
            current[i] = -1;
            loops[i].stepsLeft = 0;
        }

    const auto pace = std::isfinite (speed) ? std::clamp (static_cast<double> (speed), 0.25, 8.0) : 1.0;
    if (chord.empty() || (untilStep -= numSamples / rate * pace) > 0.0)
        return;
    untilStep = std::max (0.0, untilStep + stepSeconds);

    const std::size_t used = single ? 2 : loops.size();
    for (std::size_t i = 0; i < used; ++i)
    {
        auto& loop = loops[i];
        const auto voice = single ? std::size_t { 0 } : i;
        if (loop.stepsLeft > 0 && --loop.stepsLeft == 0)
            current[voice] = -1;

        if (++loop.position >= lengths[i])
        {
            loop.position = 0;
            if (random() % 10 < 3) // Now and then a loop moves one note.
                loop.hits[random() % 2] = static_cast<int> (random() % static_cast<unsigned> (lengths[i]));
        }
        if (loop.stepsLeft > 0 || std::find (loop.hits.begin(), loop.hits.end(), loop.position) == loop.hits.end())
            continue;
        if (const auto note = choose (i, chord, others); note >= 0)
        {
            if (single)
                for (auto& other : loops)
                    other.stepsLeft = 0; // The new note ends the old one.
            current[voice] = note;
            loop.stepsLeft = single ? 7 : 4;
            last = note;
        }
    }
}
}
