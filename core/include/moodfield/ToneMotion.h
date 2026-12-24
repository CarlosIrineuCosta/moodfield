#pragma once

#include <array>
#include <cstdint>

namespace moodfield
{
/** A soft low-pass filter that moves by itself. It gives every instrument the same two controls.
    Full brightness without movement leaves the sound as it is.
    Movement lets the tone, the position and the level drift, each at its own slow pace.
    It never allocates and never locks. */
class ToneMotion
{
public:
    void prepare (double sampleRate) noexcept;
    void reset() noexcept;

    /** Both go from 0 to 1. */
    void setBrightness (float) noexcept;
    void setMovement (float) noexcept;
    void process (float* left, float* right, int numSamples) noexcept;

private:
    /** Glides between random points from -1 to 1. */
    struct Drift
    {
        float from = 0.0f, to = 0.0f, position = 0.0f, step = 0.0f;
    };
    float next (Drift&, float shortest, float longest) noexcept;
    float random() noexcept; // From 0 to 1.

    static constexpr int blockSize = 16;
    double rate = 48000.0;
    float brightness = 0.75f, movement = 0.4f, brightnessNow = 0.75f, movementNow = 0.4f;
    std::array<Drift, 3> drifts {};
    std::array<std::array<float, 2>, 2> state {};
    std::array<float, 2> gain { 1.0f, 1.0f };
    float untouched = 0.0f; // 1 lets the sound pass without the filter.
    std::uint32_t seed = 1;
};
}
