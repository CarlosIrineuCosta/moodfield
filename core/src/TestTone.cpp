#include <moodfield/TestTone.h>

#include <cmath>
#include <numbers>

namespace moodfield
{
void TestTone::prepare (double sampleRate) noexcept
{
    phase = 0.0;
    increment = sampleRate > 0.0 ? frequency / sampleRate : 0.0;
}

float TestTone::next() noexcept
{
    const auto value = amplitude * static_cast<float> (std::sin (phase * 2.0 * std::numbers::pi));
    phase += increment;
    if (phase >= 1.0)
        phase -= 1.0;
    return value;
}
}
