#pragma once

#include <optional>
#include <string>
#include <vector>

namespace moodfield
{
/** Links the knobs and buttons of a MIDI controller to the controls of the app. The player teaches it by
    touching them, so it never assumes a CC number. It also decides what to send back to the LED rings.
    Use it on one thread. It is not for the audio thread. */
class ControlMap
{
public:
    /** A knob has a value from 0 to 1. A button turns something on and off. A trigger does one thing. */
    enum class Kind { knob, button, trigger };
    struct Target
    {
        std::string id;
        Kind kind = Kind::knob;
        int steps = 0;             // A knob with a few choices, or 0.
        bool hasCentre = false;    // The two middle values are exactly the centre.
    };
    struct Control
    {
        std::string port;
        int channel = 0, number = 0;
        bool operator== (const Control&) const = default;
    };
    struct Binding
    {
        Control control;
        bool momentary = false;    // The button also sends a message when the finger leaves it.
    };
    struct Event { std::size_t target; float value; };
    struct Message { Control control; int value; };

    static constexpr double quietMs = 250.0;   // No feedback so soon after a movement.
    static constexpr double releaseMs = 600.0; // A release after a learned press comes within this time.

    explicit ControlMap (std::vector<Target>);

    const std::vector<Target>& targets() const noexcept { return list; }
    const std::optional<Binding>& binding (std::size_t target) const { return slots[target].binding; }
    void bind (const std::string& id, Binding);
    void forget (std::size_t target);

    /** Waits for one control, or walks through all targets from this one to the end. */
    void learn (std::size_t target, bool thenTheRest);
    void skip();
    void stopLearning() noexcept { waiting.reset(); }
    std::optional<std::size_t> learning() const noexcept { return waiting; }

    /** Returns what the app must do. The value of a button or trigger has no meaning. */
    std::optional<Event> receive (const Control&, int value, double nowMs);

    /** Returns the message that brings the controller to this value, or nothing if it is already there. */
    std::optional<Message> feedback (std::size_t target, float value, double nowMs);
    void sendAllAgain() noexcept;

private:
    struct Slot
    {
        std::optional<Binding> binding;
        int last = -1;             // The last value that the controller sent or received.
        double movedAt = -1.0e9, learnedAt = -1.0e9;
        bool learnedNow = false;
    };
    static float valueOf (const Target&, int midi) noexcept;

    std::vector<Target> list;
    std::vector<Slot> slots;
    std::optional<std::size_t> waiting;
    bool walking = false;
};
}
