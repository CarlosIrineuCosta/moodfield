#pragma once

#include <array>
#include <cstddef>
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

    /** Adds up to 10 dB before the limiter, so the ceiling still holds. */
    void setBoostDb (float db) noexcept;

    float lastPeak() const noexcept { return peak; }
    float currentGain() const noexcept { return gain; }
    /** The loudest sample of the last block before the limiter, for the first two channels. */
    float inputPeak (std::size_t channel) const noexcept { return input[channel]; }
    /** The strongest reduction of the last block. 1 means that the limiter did nothing. */
    float lowestGain() const noexcept { return lowest; }
    std::uint64_t badSamples() const noexcept { return bad; }

private:
    float gain = 1.0f;
    float boost = 1.0f, boostTarget = 1.0f, boostStep = 1.0f;
    float release = 0.0f;
    float peak = 0.0f, lowest = 1.0f;
    std::array<float, 2> input {};
    std::uint64_t bad = 0;
};
}
