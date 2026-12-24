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
    boost = boostTarget;
    boostStep = static_cast<float> (1.0 / std::max (1.0, sampleRate * 0.05));
    constexpr double releaseSeconds = 0.1;
    release = static_cast<float> (1.0 - std::exp (-1.0 / std::max (1.0, sampleRate * releaseSeconds)));
}

void SafetyStage::setBoostDb (float db) noexcept
{
    boostTarget = std::isfinite (db) ? std::pow (10.0f, std::clamp (db, 0.0f, 10.0f) / 20.0f) : 1.0f;
}

void SafetyStage::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    peak = 0.0f;
    lowest = 1.0f;
    input = {};

    for (int i = 0; i < numSamples; ++i)
    {
        float loudest = 0.0f;
        boost += std::clamp (boostTarget - boost, -boostStep, boostStep);

        for (int c = 0; c < numChannels; ++c)
        {
            auto& sample = channels[c][i];
            sample *= boost;
            if (! std::isfinite (sample))
            {
                sample = 0.0f;
                ++bad;
            }
            loudest = std::max (loudest, std::abs (sample));
            if (c < 2)
                input[static_cast<std::size_t> (c)] = std::max (input[static_cast<std::size_t> (c)], std::abs (sample));
        }

        gain += (1.0f - gain) * release;
        if (loudest * gain > ceiling)
            gain = ceiling / loudest;
        lowest = std::min (lowest, gain);

        for (int c = 0; c < numChannels; ++c)
        {
            auto& sample = channels[c][i];
            sample = std::clamp (sample * gain, -ceiling, ceiling);
            peak = std::max (peak, std::abs (sample));
        }
    }
}
}
