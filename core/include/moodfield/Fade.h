#pragma once

namespace moodfield
{
/** A linear gain ramp. The caller sets the target. The gain never jumps. */
class Fade
{
public:
    void prepare (double sampleRate, double seconds = 0.05) noexcept;
    void setOpen (bool shouldBeOpen) noexcept { open = shouldBeOpen; }
    bool isSilent() const noexcept { return ! open && gain <= 0.0f; }
    float next() noexcept;

private:
    float gain = 0.0f;
    float step = 1.0f;
    bool open = false;
};
}
