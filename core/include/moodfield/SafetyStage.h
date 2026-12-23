#pragma once

#include <cstdint>

namespace moodfield
{
/** The last stage before the outputs. It replaces NaN and infinite samples with
    silence, then keeps every sample at or below -1 dBFS. The attack is instant,
    so the ceiling always holds. All channels share one gain.
    It never allocates and never locks. */
class SafetyStage
{
public:
    static constexpr float ceiling = 0.8912509f; // -1 dBFS

    void prepare (double sampleRate) noexcept;
    void process (float* const* channels, int numChannels, int numSamples) noexcept;

    float lastPeak() const noexcept { return peak; }
    float currentGain() const noexcept { return gain; }
    std::uint64_t badSamples() const noexcept { return bad; }

private:
    float gain = 1.0f;
    float release = 0.0f;
    float peak = 0.0f;
    std::uint64_t bad = 0;
};
}
