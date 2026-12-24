#include <moodfield/NoteWeaver.h>

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace moodfield
{
void NoteWeaver::begin (int note) noexcept
{
    if (note >= 0 && note < 128 && holders[static_cast<std::size_t> (note)]++ == 0)
        events[numEvents++] = { note, true, 0, 84 };
}

void NoteWeaver::end (int note) noexcept
{
    if (note >= 0 && note < 128 && --holders[static_cast<std::size_t> (note)] == 0)
        events[numEvents++] = { note, false, 0, 0 };
}

std::span<const NoteWeaver::Event> NoteWeaver::update (std::span<const int> notes, int overlapSamples, int numSamples,
                                                      std::span<const int> around) noexcept
{
    numEvents = 0;
    for (std::size_t i = 0; i < std::min (notes.size(), voices.size()); ++i)
    {
        auto& voice = voices[i];
        if (voice.old >= 0 && (voice.samplesLeft -= numSamples) <= 0)
        {
            end (voice.old);
            voice.old = -1;
        }
        if (notes[i] != voice.note)
        {
            begin (notes[i]);
            end (voice.old); // A voice never holds more than two notes.
            voice.old = voice.note;
            voice.note = notes[i];
            voice.samplesLeft = overlapSamples;
        }
    }

    for (auto& voice : voices)
    {
        const auto isWrong = [&voice] (int other)
        {
            const auto distance = std::abs (voice.old - other);
            return other >= 0 && voice.old != other && (distance < 3 || distance % 12 == 1 || distance % 12 == 11);
        };
        if (voice.old >= 0 && (voice.samplesLeft <= 0 || std::any_of (notes.begin(), notes.end(), isWrong) || std::any_of (around.begin(), around.end(), isWrong)))
        {
            end (voice.old);
            voice.old = -1;
        }
    }
    return { events.data(), numEvents };
}

std::span<const NoteWeaver::Event> NoteWeaver::setKeys (const std::array<bool, 128>& down) noexcept
{
    numEvents = 0;
    for (std::size_t i = 0; i < keys.size(); ++i)
        if (keys[i] != down[i])
        {
            keys[i] = down[i];
            down[i] ? begin (static_cast<int> (i)) : end (static_cast<int> (i));
        }
    return { events.data(), numEvents };
}

std::span<const NoteWeaver::Event> NoteWeaver::play (std::span<const Event> line) noexcept
{
    numEvents = 0;
    for (const auto& event : line)
    {
        if (event.note < 0 || event.note >= 128 || numEvents >= events.size() || std::exchange (running[static_cast<std::size_t> (event.note)], event.on) == event.on)
            continue;
        const auto before = numEvents;
        event.on ? begin (event.note) : end (event.note);
        if (numEvents > before)
            events[before] = event;
    }
    return { events.data(), numEvents };
}

std::span<const NoteWeaver::Event> NoteWeaver::endLine() noexcept
{
    numEvents = 0;
    for (std::size_t i = 0; i < running.size(); ++i)
        if (std::exchange (running[i], false))
            end (static_cast<int> (i));
    return { events.data(), numEvents };
}

std::span<const NoteWeaver::Event> NoteWeaver::releaseAll() noexcept
{
    numEvents = 0;
    for (auto& voice : voices)
    {
        end (voice.note);
        end (voice.old);
        voice = {};
    }
    for (std::size_t i = 0; i < keys.size(); ++i)
    {
        if (std::exchange (keys[i], false))
            end (static_cast<int> (i));
        if (std::exchange (running[i], false))
            end (static_cast<int> (i));
    }
    return { events.data(), numEvents };
}
}
