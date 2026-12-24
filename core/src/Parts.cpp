#include <moodfield/Parts.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace moodfield
{
static constexpr double stepSeconds = 0.6; // The same step as the melody.
static float limit (float value) noexcept { return std::isfinite (value) ? std::clamp (value, 0.0f, 1.0f) : 0.5f; }

float noteSeconds (float length) noexcept
{
    const auto x = limit (length);
    return x > 0.995f ? heldForever : 0.1f * std::pow (120.0f, x);
}

/** True if a note is less than a third away from another note, or a minor second in any octave. */
static bool isWrong (int note, std::span<const int> others) noexcept
{
    return std::any_of (others.begin(), others.end(), [note] (int other)
    {
        const auto distance = std::abs (note - other);
        return other >= 0 && (distance < 3 || distance % 12 == 1 || distance % 12 == 11);
    });
}

std::array<int, 6> chordPart (std::span<const int, 4> chord, float density) noexcept
{
    const auto wanted = std::min (6, static_cast<int> (std::lround (1.0f + 6.0f * limit (density))));
    std::array part { -1, -1, -1, -1, -1, -1 };
    for (std::size_t i = 0; i < part.size() && static_cast<int> (i) < wanted; ++i)
    {
        const auto note = i < 4 ? chord[i] : chord[i - 3] + 12; // The extra notes double voices 1 and 2.
        if (i < 4 || ! isWrong (note, part))
            part[i] = note;
    }
    return part;
}

void BassPart::prepare (double sampleRate) noexcept
{
    rate = std::max (8000.0, sampleRate);
    reset();
}

void BassPart::reset() noexcept
{
    untilStep = left = 0.0;
    stepsLeft = count = 0;
    root = current = next = -1;
}

void BassPart::setDensity (float density) noexcept
{
    static constexpr std::array steps { 0, 32, 16, 8, 4, 2, 1 }; // 0 waits for the next chord.
    every = steps[static_cast<std::size_t> (std::lround (6.0f * limit (density)))];
}

void BassPart::process (std::span<const int, 4> chord, float speed, int numSamples) noexcept
{
    if (next >= 0) // The gap of one block that separates two equal notes is over.
    {
        current = next;
        next = -1;
    }
    else if (current >= 0 && (left -= numSamples) <= 0.0)
    {
        current = -1;
    }

    auto starts = false;
    if (chord[0] != root)
    {
        root = chord[0];
        stepsLeft = every;
        count = 0;
        starts = true;
    }
    const auto pace = std::isfinite (speed) ? std::clamp (static_cast<double> (speed), 0.25, 8.0) : 1.0;
    if ((untilStep -= numSamples / rate * pace) <= 0.0)
    {
        untilStep = std::max (0.0, untilStep + stepSeconds);
        stepsLeft = std::min (stepsLeft, every); // A higher density must not wait for the old one.
        if (every > 0 && --stepsLeft <= 0)
        {
            stepsLeft = every;
            ++count;
            starts = true;
        }
    }

    const auto high = root + 12;
    const auto highFits = ! isWrong (high, chord.subspan<1>());
    if (starts)
    {
        const auto wanted = every > 0 && every <= 4 && count % 4 == 3 && highFits ? high : root;
        left = static_cast<double> (length) * rate;
        if (wanted != current)
            current = wanted;
        else if (length != heldForever) // A held note does not start again.
        {
            next = wanted;
            current = -1;
        }
    }
    else if (current >= 0 && current != root && ! highFits)
    {
        current = root; // The chord moved around the high note.
    }
}
}
