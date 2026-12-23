#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace moodfield
{
/** A small built-in drone. It lets the owner hear the audio path without plugins.
    It is a preview only. The mood engine of milestone M3 will replace it.
    prepare() allocates. process() never allocates and never locks. */
class DronePreview
{
public:
    static constexpr int numMoods = 5;
    static constexpr int numLayers = 4;
    static constexpr int voicesPerLayer = 2;
    static constexpr int numVoices = numLayers * voicesPerLayer;

    void prepare (double sampleRate);

    /** Stops every voice and clears the reverb at once. Safe on the audio thread. */
    void reset() noexcept;
    void setMood (int index) noexcept;

    /** 1 is normal. It scales the cycles, the fades and the note changes. */
    void setSpeed (float newSpeed) noexcept;
    /** Plugins play only the first voice of each layer. The
        chord is open: root, fifth and two colours. Only the colours wander, and no two notes are a semitone apart.
        Change it only while this drone is silent. */
    void setFirstVoicesOnly (bool only) noexcept;
    void process (float* left, float* right, int numSamples) noexcept;

    /** The pitch of a voice in semitones above the lowest D. Tests use it. */
    int voicePitch (int voice) const noexcept { return voices[static_cast<std::size_t> (voice)].pitch; }

private:
    static constexpr int tableSize = 2048;

    struct Voice
    {
        int pitch = 0, target = 0;
        float gain = 0.0f;
        bool leaving = false;
        std::array<float, 2> phase {}, step {};
    };
    struct Line
    {
        std::vector<float> data;
        std::size_t position = 0;
        float damped = 0.0f;
    };

    void chooseTargets() noexcept;
    void startNextMove() noexcept;
    std::uint32_t random() noexcept;
    void setPitch (Voice&, int pitch) noexcept;
    float read (const std::array<float, tableSize + 1>& table, float phase) const noexcept;

    double rate = 48000.0;
    int mood = 0;
    int samplesToNextMove = 0;
    float gainStep = 0.0f;
    float speed = 1.0f;
    std::uint32_t seed = 1;
    bool firstVoicesOnly = false;
    std::array<float, tableSize + 1> soft {}, bright {};
    std::array<Voice, numVoices> voices {};
    std::array<float, numLayers> cycle {}, cycleStep {};
    std::array<Line, 4> lines {};
};
}
