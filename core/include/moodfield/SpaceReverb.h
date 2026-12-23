#pragma once

#include <array>
#include <vector>

namespace moodfield
{
/** A long, soft reverb for pads: eight crossed delay lines that move slowly.
    prepare() allocates. process() never allocates and never locks. */
class SpaceReverb
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;

    /** 0 is dry and 1 is mostly reverb. */
    void setAmount (float newAmount) noexcept;
    void process (float* left, float* right, int numSamples) noexcept;

private:
    static constexpr int numLines = 8;
    struct Line
    {
        std::vector<float> data;
        int length = 0;
        float damped = 0.0f, feedback = 0.0f, phase = 0.0f, step = 0.0f;
    };
    struct Diffuser
    {
        std::vector<float> data;
        std::size_t position = 0;
        float process (float input) noexcept;
    };

    std::array<Line, numLines> lines {};
    std::array<std::array<Diffuser, 3>, 2> diffusers {};
    std::array<float, 2> lowCut {};
    int position = 0;
    float amount = 0.0f, target = 0.0f, amountStep = 1.0f;
    float damping = 0.5f, lowCutStep = 0.01f, depth = 0.0f;
};
}
