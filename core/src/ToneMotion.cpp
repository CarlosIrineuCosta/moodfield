#include <moodfield/ToneMotion.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace moodfield
{
static float limit (float value) noexcept { return std::isfinite (value) ? std::clamp (value, 0.0f, 1.0f) : 0.0f; }

void ToneMotion::setBrightness (float value) noexcept { brightness = limit (value); }
void ToneMotion::setMovement (float value) noexcept   { movement = limit (value); }

void ToneMotion::prepare (double sampleRate) noexcept
{
    rate = std::max (8000.0, sampleRate);
    brightnessNow = brightness;
    movementNow = movement;
    untouched = brightness > 0.995f && movement < 0.005f ? 1.0f : 0.0f;
    reset();
}

void ToneMotion::reset() noexcept
{
    seed = 1;
    drifts = {};
    state = {};
    gain = { 1.0f, 1.0f };
}

float ToneMotion::random() noexcept
{
    seed = seed * 1664525u + 1013904223u;
    return static_cast<float> (seed >> 16) / 65535.0f;
}

float ToneMotion::next (Drift& drift, float shortest, float longest) noexcept
{
    drift.position += drift.step;
    if (drift.position >= 1.0f || drift.step == 0.0f)
    {
        // The new point lies on the other side, so the drift never stands still.
        drift.from = drift.to;
        drift.to = (0.4f + 0.6f * random()) * (drift.from > 0.0f ? -1.0f : 1.0f);
        drift.position = 0.0f;
        drift.step = static_cast<float> (blockSize / (rate * (shortest + (longest - shortest) * random())));
    }
    const auto x = drift.position;
    return drift.from + (drift.to - drift.from) * x * x * (3.0f - 2.0f * x);
}

void ToneMotion::process (float* left, float* right, int numSamples) noexcept
{
    const auto follow = static_cast<float> (1.0 - std::exp (-blockSize / (rate * 0.05)));

    for (int start = 0; start < numSamples; start += blockSize)
    {
        const auto count = std::min (blockSize, numSamples - start);
        brightnessNow += (brightness - brightnessNow) * follow;
        movementNow += (movement - movementNow) * follow;

        untouched += ((brightness > 0.995f && movement < 0.005f ? 1.0f : 0.0f) - untouched) * follow;

        const auto tone = next (drifts[0], 4.0f, 9.0f);
        const auto place = next (drifts[1], 5.0f, 13.0f);
        const auto level = next (drifts[2], 3.0f, 8.0f);

        // 150 Hz to 18 kHz. The drift moves it up to two octaves each way.
        const auto cutoff = 150.0f * std::exp2 (6.9f * brightnessNow + 2.0f * movementNow * tone);
        const auto g = std::tan (std::numbers::pi_v<float> * std::clamp (cutoff / static_cast<float> (rate), 0.001f, 0.45f));
        const auto a1 = 1.0f / (1.0f + g * (g + 1.3f)), a2 = g * a1, a3 = g * a2;

        const auto loudness = std::exp2 (-movementNow * (0.5f + 0.5f * level)); // Down to -6 dB.
        const std::array<float, 2> wanted { loudness * (1.0f - std::max (0.0f, place) * 0.6f * movementNow),
                                            loudness * (1.0f + std::min (0.0f, place) * 0.6f * movementNow) };

        std::array<float*, 2> data { left + start, right + start };
        for (std::size_t side = 0; side < 2; ++side)
        {
            const auto gainStep = (wanted[side] - gain[side]) / static_cast<float> (blockSize);
            auto& [ic1, ic2] = state[side];
            for (int i = 0; i < count; ++i)
            {
                // One bad sample would stay in the filter, so stop it here.
                const auto input = std::isfinite (data[side][i]) ? std::clamp (data[side][i], -16.0f, 16.0f) : 0.0f;
                const auto v3 = input - ic2;
                const auto v1 = a1 * ic1 + a2 * v3;
                const auto v2 = ic2 + a2 * ic1 + a3 * v3;
                ic1 = 2.0f * v1 - ic1;
                ic2 = 2.0f * v2 - ic2;
                gain[side] += gainStep;
                data[side][i] = (v2 + untouched * (input - v2)) * gain[side];
            }
        }
    }
}
}
