#include <moodfield/CounterMelody.h>
#include <moodfield/StepClock.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace moodfield
{
static constexpr std::array loopSteps { 11, 19 }; // Other lengths than the first melody.

static bool isWrong (int note, std::span<const int> others) noexcept
{
    return std::any_of (others.begin(), others.end(), [note] (int other)
    {
        const auto distance = std::abs (note - other);
        return other >= 0 && (distance < 3 || distance % 12 == 1 || distance % 12 == 11);
    });
}

static bool clashes (int note, std::span<const int> others) noexcept
{
    return std::any_of (others.begin(), others.end(), [note] (int other)
    {
        const auto distance = std::abs (note - other) % 12;
        return other >= 0 && (distance == 1 || distance == 11);
    });
}

std::uint32_t CounterMelody::random() noexcept
{
    seed = seed * 1664525u + 1013904223u;
    return seed >> 16;
}

void CounterMelody::prepare (double sampleRate, int variation) noexcept
{
    rate = std::max (8000.0, sampleRate);
    firstSeed = 5u + 7919u * static_cast<std::uint32_t> (variation);
    reset();
}

void CounterMelody::reset() noexcept
{
    seed = firstSeed;
    untilStep = 0.0;
    current = leadBefore = wait = -1;
    last = 69;
    direction = 0;
    heard = 0;
    position = {};
    for (std::size_t i = 0; i < hit.size(); ++i)
        hit[i] = 1 + static_cast<int> (random() % static_cast<unsigned> (loopSteps[i] - 1));
}

void CounterMelody::setDensity (float wanted) noexcept { density = std::isfinite (wanted) ? std::clamp (wanted, 0.0f, 1.0f) : 0.5f; }

bool CounterMelody::keepsPlace (int note, const Lead& lead) const noexcept
{
    return (style != higher || note > lead.highest) && (style != lower || lead.lowest < 0 || note < lead.lowest);
}

/** Takes one of the three nearest notes that fit, so the line sings and does not jump. */
int CounterMelody::choose (std::span<const int> chord, std::span<const int> others, const Lead& lead) noexcept
{
    std::array<int, 3> nearest { -1, -1, -1 };
    const auto distance = [this] (int note) { return note < 0 ? 1000 : std::abs (note - last); };
    for (int note = 53; note <= 93; ++note)
    {
        const auto mayJump = style == higher || style == lower; // They must follow the first melody.
        if (note == last || ! keepsPlace (note, lead) || (! mayJump && std::abs (note - last) > 12)
            || (style == answer && direction != 0 && (note - last) * direction > 0) // The other way.
            || std::none_of (chord.begin(), chord.end(), [note] (int c) { return (note - c) % 12 == 0; })
            || clashes (note, chord) || isWrong (note, others))
            continue;
        auto candidate = note;
        for (auto& place : nearest)
            if (distance (candidate) < distance (place))
                std::swap (candidate, place);
    }
    const auto found = static_cast<unsigned> (std::count_if (nearest.begin(), nearest.end(), [] (int n) { return n >= 0; }));
    return found == 0 ? -1 : nearest[random() % found];
}

void CounterMelody::process (std::span<const int> chord, std::span<const int> others, const Lead& lead, float speed, int numSamples) noexcept
{
    if (lead.starts != heard)
    {
        heard = lead.starts;
        direction = leadBefore < 0 ? 0 : lead.note - leadBefore;
        leadBefore = lead.note;
        if (wait < 0 && random() % 100 < static_cast<unsigned> (20.0f + 80.0f * density))
            wait = 1 + static_cast<int> (random() % 2);
    }

    if (current >= 0 && ((left -= numSamples) <= 0.0 || clashes (current, chord) || clashes (current, others) || ! keepsPlace (current, lead)))
        current = -1;

    if (chord.empty() || (untilStep -= numSamples / rate * StepClock::paceOf (speed)) > 0.0)
        return;
    untilStep = std::max (0.0, untilStep + StepClock::stepSeconds);

    auto starts = false;
    if (style == answer && lead.starts > 0)
    {
        starts = wait >= 0 && --wait < 0;
    }
    else
    {
        // From a rare note, over a calm line, to a busy one.
        const auto chance = static_cast<unsigned> (15.0f + 85.0f * std::min (1.0f, 2.0f * density));
        for (std::size_t i = 0; i < position.size(); ++i)
        {
            position[i] = (position[i] + 1) % loopSteps[i];
            if (position[i] == 0 && random() % 10 < 3)
                hit[i] = static_cast<int> (random() % static_cast<unsigned> (loopSteps[i]));
            const auto again = density > 0.5f && position[i] == (hit[i] + 5) % loopSteps[i];
            starts |= (position[i] == hit[i] || again) && random() % 100 < chance;
        }
    }
    if (starts)
        if (const auto note = choose (chord, others, lead); note >= 0)
        {
            current = last = note;
            left = static_cast<double> (length) * rate;
        }
}
}
