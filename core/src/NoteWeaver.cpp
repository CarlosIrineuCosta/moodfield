#include <moodfield/NoteWeaver.h>

#include <algorithm>

namespace moodfield
{
void NoteWeaver::begin (int note) noexcept
{
    if (note >= 0 && note < 128 && holders[static_cast<std::size_t> (note)]++ == 0)
        events[numEvents++] = { note, true };
}

void NoteWeaver::end (int note) noexcept
{
    if (note >= 0 && note < 128 && --holders[static_cast<std::size_t> (note)] == 0)
        events[numEvents++] = { note, false };
}

std::span<const NoteWeaver::Event> NoteWeaver::update (std::span<const int> notes, int overlapSamples, int numSamples) noexcept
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
    return { events.data(), numEvents };
}
}
