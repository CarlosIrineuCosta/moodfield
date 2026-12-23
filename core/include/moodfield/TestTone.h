#pragma once

namespace moodfield
{
/** A quiet sine tone. */
class TestTone
{
public:
    static constexpr double frequency = 220.0;
    static constexpr float amplitude = 0.0158489f; // -36 dBFS

    void prepare (double sampleRate) noexcept;
    float next() noexcept;

private:
    double phase = 0.0;
    double increment = 0.0;
};
}
