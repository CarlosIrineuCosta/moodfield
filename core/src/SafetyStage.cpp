#include <moodfield/SafetyStage.h>

#include <algorithm>
#include <cmath>

namespace moodfield
{
void SafetyStage::prepare (double sampleRate) noexcept
{
    gain = 1.0f;
    peak = 0.0f;
    bad = 0;
    constexpr double releaseSeconds = 0.1;
    release = static_cast<float> (1.0 - std::exp (-1.0 / std::max (1.0, sampleRate * releaseSeconds)));
}

void SafetyStage::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    peak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        float loudest = 0.0f;

        for (int c = 0; c < numChannels; ++c)
        {
            auto& sample = channels[c][i];
            if (! std::isfinite (sample))
            {
                sample = 0.0f;
                ++bad;
            }
            loudest = std::max (loudest, std::abs (sample));
        }

        gain += (1.0f - gain) * release;
        if (loudest * gain > ceiling)
            gain = ceiling / loudest;

        for (int c = 0; c < numChannels; ++c)
        {
            auto& sample = channels[c][i];
            sample = std::clamp (sample * gain, -ceiling, ceiling);
            peak = std::max (peak, std::abs (sample));
        }
    }
}
}
