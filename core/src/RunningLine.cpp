#include <moodfield/RunningLine.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace moodfield
{
static constexpr int barTicks = 16; // Four steps.

/** True if a note is less than a third away from another note, or a minor second in any octave.
    The same note is no problem. */
static bool isWrong (int note, std::span<const int> others) noexcept
{
    return std::any_of (others.begin(), others.end(), [note] (int other)
    {
        const auto distance = std::abs (note - other);
        return other >= 0 && distance != 0 && (distance < 3 || distance % 12 == 1 || distance % 12 == 11);
    });
}

/** Spreads some hits over a number of ticks as evenly as possible. */
static bool isHit (int tick, int hits, int ticks) noexcept { return (tick * hits) % ticks < hits; }

std::uint32_t RunningLine::random() noexcept
{
    seed = seed * 1664525u + 1013904223u;
    return seed >> 16;
}

void RunningLine::prepare (int variation) noexcept
{
    firstSeed = 11u + 7919u * static_cast<std::uint32_t> (variation);
    reset();
}

void RunningLine::reset() noexcept
{
    seed = firstSeed;
    current = -1;
    used = 0;
    for (auto& place : wandering)
        place = static_cast<int> (random() % 32);
}

void RunningLine::setKind (Kind wanted) noexcept
{
    if (kind != wanted)
    {
        kind = wanted;
        reset();
    }
}

void RunningLine::setDensity (float wanted) noexcept { density = std::isfinite (wanted) ? std::clamp (wanted, 0.0f, 1.0f) : 0.5f; }

void RunningLine::add (int note, bool on, int sample, int velocity) noexcept
{
    if (used < list.size())
        list[used++] = { note, on, sample, velocity };
}

void RunningLine::end (int sample) noexcept
{
    if (current >= 0)
        add (current, false, sample);
    current = -1;
}

int RunningLine::choose (std::int64_t tick, std::span<const int, 4> chord, std::span<const int> others) noexcept
{
    const auto root = chord[0];
    if (kind == Kind::rhythm)
    {
        const auto high = root + 12;
        const auto rises = style == octaves && tick % 2 != 0 && ! isWrong (high, chord) && ! isWrong (high, others);
        return rises ? high : root;
    }

    std::array<int, 16> pool {};
    std::size_t size = 0;
    for (int note = 50; note <= 81 && size < pool.size(); ++note)
        if (std::any_of (chord.begin(), chord.end(), [note] (int c) { return (note - c) % 12 == 0; })
            && ! isWrong (note, chord) && ! isWrong (note, others))
            pool[size++] = note;
    if (size == 0)
        return -1; // Silence is better than a wrong note.

    const auto count = static_cast<std::int64_t> (size);
    auto place = tick % count;
    if (style == down)
        place = count - 1 - place;
    else if (style == upAndDown && count > 1)
    {
        place = tick % (2 * count - 2);
        place = place < count ? place : 2 * count - 2 - place;
    }
    else if (style == wander)
    {
        const auto step = static_cast<std::size_t> (tick % 8);
        if (step == 0 && random() % 4 == 0) // The pattern repeats, but not forever.
            wandering[random() % 8] = static_cast<int> (random() % 32);
        place = wandering[step] % count;
    }
    return pool[static_cast<std::size_t> (place)];
}

void RunningLine::process (std::span<const int, 4> chord, std::span<const int> others, const StepClock& clock, double sampleRate, int numSamples) noexcept
{
    used = 0;
    if (current >= 0 && (isWrong (current, chord) || isWrong (current, others)))
        end (0); // The harmony moved on.

    static constexpr std::array rates { 1, 2, 4, 8 };
    const auto ticksPerStep = kind == Kind::rhythm ? 4 : rates[static_cast<std::size_t> (std::lround (3.0f * density))];
    int now = 0; // The sample that the note length already counts from.
    const auto pass = [&] (int until)
    {
        if (current >= 0 && left <= until - now)
            end (now + static_cast<int> (std::max (0.0, left)));
        else
            left -= until - now;
        now = until;
    };

    clock.eachTick (ticksPerStep, [&] (std::int64_t tick, int sample)
    {
        pass (sample);
        const auto place = static_cast<int> (tick % barTicks);
        auto accent = place % 4 == 0;
        auto count = tick;
        if (kind == Kind::rhythm)
        {
            const auto shifted = style == offBeat ? (place + barTicks - 2) % barTicks : place;
            auto ticks = barTicks, at = shifted;
            if (style == rolling) // The beat itself stays free for a drum.
            {
                if (place % 4 == 0)
                    return;
                ticks = 12;
                at = place - 1 - place / 4;
            }
            const auto hits = std::clamp (static_cast<int> (std::lround (2.0f + density * static_cast<float> (ticks - 2))), 2, ticks);
            if (! isHit (at, hits, ticks))
                return;
            accent = shifted == 0 || (style == rolling && place % 4 == 2);
            count = at * hits / ticks; // The number of this hit.
        }
        end (sample);
        if (const auto note = choose (count, chord, others); note >= 0)
        {
            add (note, true, sample, accent ? 100 : 76);
            current = note;
            left = static_cast<double> (length) * sampleRate;
        }
    });
    pass (numSamples);
}
}
