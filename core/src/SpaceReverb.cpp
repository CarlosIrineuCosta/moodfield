#include <moodfield/SpaceReverb.h>

#include <algorithm>
#include <cmath>

namespace moodfield
{
static constexpr double pi = 3.14159265358979323846;

void SpaceReverb::prepare (double sampleRate)
{
    const auto rate = std::max (8000.0, sampleRate);
    constexpr std::array<double, numLines> seconds { 0.0437, 0.0531, 0.0613, 0.0711, 0.0797, 0.0893, 0.0977, 0.1069 };
    constexpr std::array<double, 3> diffusion { 0.0047, 0.0113, 0.0229 };
    constexpr double decay = 9.0; // Seconds until the tail falls by 60 dB.

    depth = static_cast<float> (rate * 0.0004);
    std::size_t size = 1;
    while (static_cast<double> (size) < rate * 0.12)
        size *= 2;

    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        auto& line = lines[i];
        line.data.assign (size, 0.0f);
        line.length = static_cast<int> (rate * seconds[i]);
        line.feedback = static_cast<float> (std::pow (10.0, -3.0 * seconds[i] / decay));
        line.step = static_cast<float> ((0.07 + 0.031 * static_cast<double> (i)) / rate);
    }
    for (std::size_t side = 0; side < 2; ++side)
        for (std::size_t i = 0; i < 3; ++i)
            diffusers[side][i].data.assign (static_cast<std::size_t> (rate * (diffusion[i] + 0.0011 * static_cast<double> (side))) + 1, 0.0f);

    damping = static_cast<float> (1.0 - std::exp (-2.0 * pi * 5200.0 / rate));
    lowCutStep = static_cast<float> (1.0 - std::exp (-2.0 * pi * 180.0 / rate));
    amountStep = static_cast<float> (1.0 / (rate * 0.1));
    amount = target;
    reset();
}

void SpaceReverb::reset() noexcept
{
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        std::fill (lines[i].data.begin(), lines[i].data.end(), 0.0f);
        lines[i].damped = 0.0f;
        lines[i].phase = static_cast<float> (i) / numLines;
    }
    for (auto& side : diffusers)
        for (auto& diffuser : side)
        {
            std::fill (diffuser.data.begin(), diffuser.data.end(), 0.0f);
            diffuser.position = 0;
        }
    lowCut = {};
    position = 0;
}

void SpaceReverb::setAmount (float newAmount) noexcept
{
    target = std::isfinite (newAmount) ? std::clamp (newAmount, 0.0f, 1.0f) : 0.0f;
}

float SpaceReverb::Diffuser::process (float input) noexcept
{
    const auto delayed = data[position];
    const auto fed = input + delayed * 0.6f;
    data[position] = fed;
    if (++position >= data.size())
        position = 0;
    return delayed - fed * 0.6f;
}

void SpaceReverb::process (float* left, float* right, int numSamples) noexcept
{
    if (lines[0].data.empty())
        return;
    const auto mask = static_cast<int> (lines[0].data.size()) - 1;

    for (int n = 0; n < numSamples; ++n)
    {
        amount += std::clamp (target - amount, -amountStep, amountStep);

        // One bad sample would stay in the lines, so stop it here.
        std::array<float, 2> input { std::isfinite (left[n]) ? left[n] : 0.0f, std::isfinite (right[n]) ? right[n] : 0.0f };
        for (std::size_t side = 0; side < 2; ++side)
        {
            // Low notes stay dry. This keeps a long tail clear.
            lowCut[side] += (input[side] - lowCut[side]) * lowCutStep;
            input[side] = std::clamp (input[side] - lowCut[side], -4.0f, 4.0f);
            for (auto& diffuser : diffusers[side])
                input[side] = diffuser.process (input[side]);
        }

        std::array<float, numLines> tap {};
        float sum = 0.0f;
        for (std::size_t i = 0; i < lines.size(); ++i)
        {
            auto& line = lines[i];
            line.phase += line.step;
            if (line.phase >= 1.0f)
                line.phase -= 1.0f;
            const auto ramp = std::abs (2.0f * line.phase - 1.0f);
            const auto delay = static_cast<float> (line.length) + depth * ramp * ramp * (3.0f - 2.0f * ramp);
            const auto whole = static_cast<int> (delay);
            const auto part = delay - static_cast<float> (whole);
            const auto a = line.data[static_cast<std::size_t> ((position - whole) & mask)];
            const auto b = line.data[static_cast<std::size_t> ((position - whole - 1) & mask)];
            line.damped += (a + (b - a) * part - line.damped) * damping;
            tap[i] = line.damped * line.feedback;
            sum += tap[i];
        }

        // Each line gets itself minus a quarter of the sum. This mix keeps the energy equal.
        for (std::size_t i = 0; i < lines.size(); ++i)
            lines[i].data[static_cast<std::size_t> (position)] = input[i % 2] * 0.5f + tap[i] - sum * 0.25f;
        position = (position + 1) & mask;

        const auto wet = amount * 0.7f, dry = 1.0f - amount * 0.6f;
        left[n] = (std::isfinite (left[n]) ? left[n] : 0.0f) * dry + (tap[0] - tap[2] + tap[4] - tap[6]) * wet;
        right[n] = (std::isfinite (right[n]) ? right[n] : 0.0f) * dry + (tap[1] - tap[3] + tap[5] - tap[7]) * wet;
    }
}
}
