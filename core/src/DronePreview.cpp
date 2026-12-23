#include <moodfield/DronePreview.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <numbers>
#include <span>

namespace moodfield
{
static constexpr double lowestD = 36.7081; // D1 in Hz
static constexpr std::array layerOctave { 12, 24, 36, 36 };

static std::span<const int> moodIntervals (int mood) noexcept
{
    static constexpr std::array luminous { 0, 2, 4, 6, 7 };
    static constexpr std::array open { 0, 2, 7 };
    static constexpr std::array suspended { 0, 5, 7, 10 };
    static constexpr std::array shadow { 0, 2, 3, 7, 10 };
    static constexpr std::array veiled { 0, 1, 5, 7 };
    switch (mood)
    {
        case 1:  return open;
        case 2:  return suspended;
        case 3:  return shadow;
        case 4:  return veiled;
        default: return luminous;
    }
}

void DronePreview::prepare (double sampleRate)
{
    rate = std::max (8000.0, sampleRate);
    setSpeed (speed);

    for (int i = 0; i <= tableSize; ++i)
    {
        const auto x = 2.0 * std::numbers::pi * i / tableSize;
        double a = 0.0, b = 0.0;
        for (int h = 1; h <= 10; ++h)
        {
            a += h <= 3 ? std::sin (h * x) / (h * h * h) : 0.0;
            b += std::sin (h * x + h) / std::pow (h, 1.4);
        }
        soft[static_cast<std::size_t> (i)] = static_cast<float> (a);
        bright[static_cast<std::size_t> (i)] = static_cast<float> (b * 0.5);
    }

    // The specification names these cycle lengths.
    constexpr std::array<double, numLayers> seconds { 17.0, 23.0, 29.0, 37.0 };
    for (std::size_t i = 0; i < cycle.size(); ++i)
    {
        cycle[i] = static_cast<float> (i) * 0.21f;
        cycleStep[i] = static_cast<float> (1.0 / (seconds[i] * rate));
    }

    constexpr std::array<double, 4> delays { 0.0743, 0.0971, 0.1213, 0.1499 };
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        lines[i].data.assign (static_cast<std::size_t> (rate * delays[i]), 0.0f);
        lines[i].position = 0;
    }
    reset();
}

void DronePreview::reset() noexcept
{
    for (auto& line : lines)
    {
        std::fill (line.data.begin(), line.data.end(), 0.0f);
        line.damped = 0.0f;
    }

    seed = 1;
    samplesToNextMove = 0;
    chooseTargets();
    for (std::size_t i = 0; i < voices.size(); ++i)
    {
        auto& v = voices[i];
        v.gain = 0.0f;
        v.leaving = false;
        v.phase = { static_cast<float> (i) * 0.11f, static_cast<float> (i) * 0.07f + 0.3f };
        setPitch (v, v.target);
    }
}

void DronePreview::setMood (int index) noexcept
{
    index = std::clamp (index, 0, numMoods - 1);
    if (index != mood)
    {
        mood = index;
        chooseTargets();
    }
}

void DronePreview::setSpeed (float newSpeed) noexcept
{
    speed = std::isfinite (newSpeed) ? std::clamp (newSpeed, 0.25f, 8.0f) : 1.0f;
    gainStep = static_cast<float> (speed / (rate * 3.0)); // A voice fades over 3 seconds at normal speed.
}

std::uint32_t DronePreview::random() noexcept
{
    seed = seed * 1664525u + 1013904223u;
    return seed >> 16;
}

void DronePreview::startNextMove() noexcept
{
    const auto moving = std::any_of (voices.begin(), voices.end(), [] (const Voice& v) { return v.leaving; });
    const auto waiting = std::find_if (voices.begin(), voices.end(), [] (const Voice& v) { return ! v.leaving && v.target != v.pitch; });

    // First finish a change of mood. Then let one voice wander to another note of the mood.
    if (waiting != voices.end())
    {
        waiting->leaving = true;
        samplesToNextMove = static_cast<int> (rate * 1.5 / speed);
        return;
    }

    samplesToNextMove = static_cast<int> (rate * 5.0 / speed);
    if (moving)
        return;

    const auto notes = moodIntervals (mood);
    for (int attempt = 0; attempt < 16; ++attempt)
    {
        // Voice 0 keeps the root. A plugin chord also keeps its fifth.
        const auto index = firstVoicesOnly ? voicesPerLayer * (2 + random() % (numLayers - 2)) : 1 + random() % (numVoices - 1);
        const auto target = layerOctave[index / voicesPerLayer] + notes[random() % notes.size()];
        const auto clashes = [this, target, index] (const Voice& v)
        {
            if (v.target == target)
                return true;
            const auto other = static_cast<std::size_t> (&v - voices.data());
            const auto distance = std::abs (v.target - target) % 12;
            return firstVoicesOnly && other != index && other % voicesPerLayer == 0 && (distance == 1 || distance == 11);
        };
        if (std::none_of (voices.begin(), voices.end(), clashes))
        {
            voices[index].target = target;
            voices[index].leaving = true;
            return;
        }
    }
}

void DronePreview::setFirstVoicesOnly (bool only) noexcept
{
    if (std::exchange (firstVoicesOnly, only) == only)
        return;

    // The caller changes this in silence, so the new chord can start at once.
    chooseTargets();
    for (auto& voice : voices)
    {
        voice.leaving = false;
        voice.gain = 0.0f;
        setPitch (voice, voice.target);
    }
}

void DronePreview::chooseTargets() noexcept
{
    if (firstVoicesOnly)
    {
        // Root, fifth, and two notes that give the mood its colour.
        constexpr std::array<std::array<int, numLayers>, numMoods> chords { {
            { 12, 31, 40, 38 }, { 12, 31, 38, 36 }, { 12, 31, 41, 46 }, { 12, 31, 39, 46 }, { 12, 31, 41, 37 } } };
        for (std::size_t layer = 0; layer < numLayers; ++layer)
        {
            const auto target = chords[static_cast<std::size_t> (mood)][layer];
            voices[layer * voicesPerLayer].target = target;
            voices[layer * voicesPerLayer + 1].target = target + 12; // Not heard. It must differ from all others.
        }
        return;
    }

    const auto notes = moodIntervals (mood);
    const auto size = static_cast<int> (notes.size());

    // The first voice of each layer picks low chord notes and the second voice picks high ones.
    for (int layer = 0; layer < numLayers; ++layer)
    {
        const auto base = layerOctave[static_cast<std::size_t> (layer)];
        const auto first = layer == 0 ? 0 : layer % size;
        const auto second = layer == 0 ? size - (size > 3 && notes[static_cast<std::size_t> (size - 1)] == 10 ? 2 : 1) : (layer + 2) % size;
        voices[static_cast<std::size_t> (layer * 2)].target = base + notes[static_cast<std::size_t> (first)];
        voices[static_cast<std::size_t> (layer * 2 + 1)].target = base + notes[static_cast<std::size_t> (second)];
    }
}

void DronePreview::setPitch (Voice& v, int pitch) noexcept
{
    v.pitch = pitch;
    const auto hz = lowestD * std::pow (2.0, pitch / 12.0);
    v.step = { static_cast<float> ((hz - 0.11) / rate), static_cast<float> ((hz * 1.0011 + 0.13) / rate) };
}

float DronePreview::read (const std::array<float, tableSize + 1>& table, float phase) const noexcept
{
    const auto x = phase * static_cast<float> (tableSize);
    const auto i = std::min (static_cast<int> (x), tableSize - 1);
    const auto a = table[static_cast<std::size_t> (i)];
    return a + (table[static_cast<std::size_t> (i + 1)] - a) * (x - static_cast<float> (i));
}

void DronePreview::process (float* left, float* right, int numSamples) noexcept
{
    constexpr std::array<float, numLayers> level { 0.050f, 0.036f, 0.026f, 0.020f };
    constexpr std::array<float, numLayers> pan { 0.50f, 0.28f, 0.74f, 0.42f };

    for (int n = 0; n < numSamples; ++n)
    {
        // Start one move at a time, so that the harmony drifts.
        if (--samplesToNextMove <= 0)
            startNextMove();

        float dryL = 0.0f, dryR = 0.0f;
        for (std::size_t layer = 0; layer < numLayers; ++layer)
        {
            cycle[layer] += cycleStep[layer] * speed;
            if (cycle[layer] >= 1.0f)
                cycle[layer] -= 1.0f;

            // A triangle with rounded ends is a cheap slow wave from 0 to 1.
            const auto t = std::abs (2.0f * cycle[layer] - 1.0f);
            const auto wave = t * t * (3.0f - 2.0f * t);

            float sum = 0.0f;
            for (std::size_t k = 0; k < voicesPerLayer; ++k)
            {
                auto& v = voices[layer * voicesPerLayer + k];
                v.gain = v.leaving ? std::max (0.0f, v.gain - gainStep) : std::min (1.0f, v.gain + gainStep);
                if (v.leaving && v.gain <= 0.0f)
                {
                    v.leaving = false;
                    setPitch (v, v.target);
                }

                for (std::size_t o = 0; o < 2; ++o)
                {
                    v.phase[o] += v.step[o];
                    if (v.phase[o] >= 1.0f)
                        v.phase[o] -= 1.0f;
                    const auto dark = read (soft, v.phase[o]);
                    sum += (dark + (read (bright, v.phase[o]) - dark) * wave * 0.55f) * v.gain * v.gain;
                }
            }

            const auto out = sum * level[layer] * (0.45f + 0.55f * wave);
            dryL += out * (1.0f - pan[layer]);
            dryR += out * pan[layer];
        }

        // Four crossed delay lines make a simple long reverb.
        std::array<float, 4> tap {};
        for (std::size_t i = 0; i < lines.size(); ++i)
        {
            auto& line = lines[i];
            line.damped += (line.data[line.position] - line.damped) * 0.35f;
            tap[i] = line.damped;
        }
        const auto half = 0.5f * (tap[0] + tap[1] + tap[2] + tap[3]);
        for (std::size_t i = 0; i < lines.size(); ++i)
        {
            auto& line = lines[i];
            line.data[line.position] = (i % 2 == 0 ? dryL : dryR) + (tap[i] - half) * 0.88f;
            if (++line.position >= line.data.size())
                line.position = 0;
        }

        left[n] = dryL * 0.8f + (tap[0] + tap[2]) * 0.45f;
        right[n] = dryR * 0.8f + (tap[1] + tap[3]) * 0.45f;
    }
}
}
