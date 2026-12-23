#include <moodfield/ControlMap.h>

#include <algorithm>
#include <cmath>

namespace moodfield
{
ControlMap::ControlMap (std::vector<Target> targets) : list (std::move (targets)), slots (list.size()) {}

void ControlMap::bind (const std::string& id, Binding binding)
{
    for (std::size_t i = 0; i < list.size(); ++i)
    {
        if (list[i].id == id)
        {
            slots[i] = {};
            slots[i].binding = std::move (binding);
        }
        else if (slots[i].binding && slots[i].binding->control == binding.control)
            slots[i] = {}; // One control does one thing.
    }
}

void ControlMap::forget (std::size_t target) { slots[target] = {}; }

void ControlMap::learn (std::size_t target, bool thenTheRest)
{
    for (auto& slot : slots)
        slot.learnedNow = false;
    walking = thenTheRest;
    waiting.reset();
    if (target < list.size())
        waiting = target;
}

void ControlMap::skip()
{
    if (waiting && walking && *waiting + 1 < list.size())
        ++*waiting;
    else
        waiting.reset();
}

float ControlMap::valueOf (const Target& target, int midi) noexcept
{
    if (target.hasCentre && (midi == 63 || midi == 64))
        return 0.5f;
    const auto value = static_cast<float> (midi) / 127.0f;
    return target.steps > 1 ? std::round (value * static_cast<float> (target.steps - 1)) / static_cast<float> (target.steps - 1) : value;
}

std::optional<ControlMap::Event> ControlMap::receive (const Control& control, int value, double nowMs)
{
    value = std::clamp (value, 0, 127);
    const auto known = std::find_if (slots.begin(), slots.end(), [&] (const Slot& s) { return s.binding && s.binding->control == control; });

    if (known != slots.end() && known->learnedNow && nowMs - known->learnedAt < releaseMs
        && list[static_cast<std::size_t> (known - slots.begin())].kind != Kind::knob)
    {
        known->binding->momentary = true;
        known->last = value;
        known->movedAt = nowMs;
        return {};
    }

    if (waiting)
    {
        // A knob that was learned a moment ago can still move.
        if (known != slots.end() && known->learnedNow)
        {
            known->last = value;
            known->movedAt = nowMs;
            return {};
        }
        const auto isEnd = value == 0 || value == 127;
        if (isEnd == (list[*waiting].kind == Kind::knob))
            return {}; // A button can not become a knob, and a knob can not become a button.

        const auto target = *waiting;
        bind (list[target].id, { control, false });
        auto& slot = slots[target];
        slot.last = value;
        slot.movedAt = slot.learnedAt = nowMs;
        slot.learnedNow = true;
        skip();
        return {};
    }

    if (known == slots.end())
        return {};
    known->last = value;
    known->movedAt = nowMs;
    const auto target = static_cast<std::size_t> (known - slots.begin());
    if (list[target].kind == Kind::knob)
        return Event { target, valueOf (list[target], value) };
    if (known->binding->momentary && value < 64)
        return {}; // The release does nothing.
    return Event { target, 1.0f };
}

std::optional<ControlMap::Message> ControlMap::feedback (std::size_t target, float value, double nowMs)
{
    auto& slot = slots[target];
    if (! slot.binding || ! std::isfinite (value) || nowMs - slot.movedAt < quietMs)
        return {};
    if (slot.last >= 0 && std::abs (valueOf (list[target], slot.last) - value) < 0.5f / 127.0f)
        return {};
    const auto wanted = static_cast<int> (std::lround (std::clamp (value, 0.0f, 1.0f) * 127.0f));
    if (wanted == slot.last)
        return {};
    slot.last = wanted;
    return Message { slot.binding->control, wanted };
}

void ControlMap::sendAllAgain() noexcept
{
    for (auto& slot : slots)
        slot.last = -1;
}
}
