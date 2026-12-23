#include <moodfield/LoopMelody.h>

#include <algorithm>
#include <cmath>

namespace moodfield
{
static constexpr std::array lengths { 13, 17, 23, 29 }; // Steps.
static constexpr std::array lowest { 62, 62, 74, 74 };  // D4 and D5.
static constexpr double stepSeconds = 0.6;
static constexpr int noteSteps = 4;

std::uint32_t LoopMelody::random() noexcept
{
    seed = seed * 1664525u + 1013904223u;
    return seed >> 16;
}

LoopMelody::Hit LoopMelody::newHit (int length) noexcept
{
    const auto step = static_cast<int> (random() % static_cast<unsigned> (length));
    return { step, static_cast<int> (random() % 5) };
}

void LoopMelody::prepare (double sampleRate) noexcept
{
    rate = std::max (8000.0, sampleRate);
    reset();
}

void LoopMelody::reset() noexcept
{
    seed = 1;
    untilStep = 0.0;
    current.fill (-1);
    for (std::size_t i = 0; i < loops.size(); ++i)
    {
        loops[i] = {};
        for (auto& hit : loops[i].hits)
            hit = newHit (lengths[i]);
    }
    loops[0].hits[0].step = 1; // The first note comes soon.
}

void LoopMelody::process (const std::array<int, 5>& scale, float speed, int numSamples) noexcept
{
    const auto pace = std::isfinite (speed) ? std::clamp (static_cast<double> (speed), 0.25, 8.0) : 1.0;
    if ((untilStep -= numSamples / rate * pace) > 0.0)
        return;
    untilStep = std::max (0.0, untilStep + stepSeconds);

    for (std::size_t i = 0; i < loops.size(); ++i)
    {
        auto& loop = loops[i];
        if (loop.stepsLeft > 0 && --loop.stepsLeft == 0)
            current[i] = -1;

        if (++loop.position >= lengths[i])
        {
            loop.position = 0;
            if (random() % 10 < 3) // Now and then a loop changes one note.
                loop.hits[random() % 2] = newHit (lengths[i]);
        }
        for (const auto& hit : loop.hits)
            if (hit.step == loop.position && loop.stepsLeft == 0)
            {
                const auto note = lowest[i] + scale[static_cast<std::size_t> (hit.degree)];
                if (std::find (current.begin(), current.end(), note) == current.end())
                {
                    current[i] = note;
                    loop.stepsLeft = noteSteps;
                }
            }
    }
}
}
