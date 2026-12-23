#include <moodfield/MasterStage.h>

#include <algorithm>
#include <cmath>

namespace moodfield
{
void MasterStage::prepare (double sampleRate) noexcept
{
    const auto rate = std::max (1.0, sampleRate);
    volumeStep = static_cast<float> (1.0 / (rate * 0.05));
    closeStep = static_cast<float> (1.0 / (rate * 0.005));
    volume = target;
    gate = 0.0f;
    peak = 0.0f;
}

void MasterStage::setVolumeDb (float db) noexcept
{
    // An invalid value means silence. A value above 0 dB is not possible.
    target = std::isfinite (db) && db > minDb ? std::pow (10.0f, std::min (db, 0.0f) / 20.0f) : 0.0f;
}

void MasterStage::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    peak = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        volume += std::clamp (target - volume, -volumeStep, volumeStep);
        gate = std::clamp (gate + (muted ? -closeStep : volumeStep), 0.0f, 1.0f);
        const auto gain = volume * gate;
        for (int c = 0; c < numChannels; ++c)
        {
            channels[c][i] *= gain;
            peak = std::max (peak, std::abs (channels[c][i]));
        }
    }
}
}
