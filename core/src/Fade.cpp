#include <moodfield/Fade.h>

#include <algorithm>

namespace moodfield
{
void Fade::prepare (double sampleRate, double seconds) noexcept
{
    gain = 0.0f;
    step = static_cast<float> (1.0 / std::max (1.0, sampleRate * seconds));
}

float Fade::next() noexcept
{
    gain = open ? std::min (1.0f, gain + step) : std::max (0.0f, gain - step);
    return gain;
}
}
