#include <moodfield/StepClock.h>

#include <algorithm>
#include <cmath>

namespace moodfield
{
double StepClock::paceOf (float speed) noexcept
{
    return std::isfinite (speed) ? std::clamp (static_cast<double> (speed), 0.25, 8.0) : 1.0;
}

double StepClock::tempoOf (float speed) noexcept
{
    auto tempo = 100.0 * paceOf (speed);
    while (tempo >= 140.0) tempo *= 0.5;
    while (tempo < 70.0)   tempo *= 2.0;
    return tempo;
}

void StepClock::prepare (double sampleRate) noexcept
{
    rate = std::max (8000.0, sampleRate);
    reset();
}

void StepClock::process (float speed, int numSamples) noexcept
{
    pace = paceOf (speed);
    bpm = tempoOf (speed);
    samples = std::max (0, numSamples);
    from = to;
    to = from + samples / rate * pace / stepSeconds;
}

double StepClock::untilStep() const noexcept { return (std::ceil (from) - from) * stepSeconds; }

std::int64_t StepClock::firstTick (int ticksPerStep) const noexcept
{
    return static_cast<std::int64_t> (std::ceil (from * ticksPerStep));
}
}
