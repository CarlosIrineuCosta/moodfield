#pragma once

namespace moodfield
{
/** Master volume and the Audio Off gate. It runs after the limiter, so a low volume
    also holds down a source that has run away. It can only reduce the level.
    It never allocates and never locks. */
class MasterStage
{
public:
    static constexpr float minDb = -60.0f; // This position is silent.
    static constexpr float startDb = -20.0f;

    void prepare (double sampleRate) noexcept;
    void setVolumeDb (float db) noexcept;

    /** Closes the gate in 5 ms. */
    void setOff (bool shouldBeOff) noexcept { off = shouldBeOff; }
    bool isClosed() const noexcept { return off && gate <= 0.0f; }

    void process (float* const* channels, int numChannels, int numSamples) noexcept;
    float lastPeak() const noexcept { return peak; }

private:
    float volume = 0.0f, target = 0.0f, volumeStep = 1.0f;
    float gate = 0.0f, gateStep = 1.0f;
    float peak = 0.0f;
    bool off = false;
};
}
