#include "Track.h"

using namespace juce;

static constexpr std::array noteNames { "chord", "bass", "melody", "single", "one", "keys" };

const char* Track::nameOf (Notes notes) { return noteNames[(size_t) notes]; }

Track::Notes Track::notesFrom (const String& name)
{
    for (size_t i = 0; i < noteNames.size(); ++i)
        if (name == noteNames[i])
            return (Notes) i;
    return Notes::keys;
}

void Track::releaseKeys() noexcept
{
    for (auto& key : keys)
        key = false;
}

bool Track::hasKeys() const noexcept
{
    return std::any_of (keys.begin(), keys.end(), [] (const auto& key) { return key.load(); });
}

void Track::playParts (const moodfield::ChordWalk& chords, std::span<const int> others, float speed, int numSamples) noexcept
{
    const auto mode = notes.load();
    const auto seconds = moodfield::noteSeconds (length.load());
    if (mode == Notes::melody || mode == Notes::single)
    {
        melody.setSingle (mode == Notes::single);
        melody.setDensity (density.load());
        melody.setSeconds (seconds);
        melody.process (chords.notes(), others, speed, numSamples);
    }
    else
    {
        melody.reset();
    }

    if (mode == Notes::bass)
    {
        bass.setDensity (density.load());
        bass.setSeconds (seconds);
        bass.process (chords.notes(), speed, numSamples);
    }
    else
    {
        bass.reset();
    }
    chordNotes = moodfield::chordPart (chords.notes(), mode == Notes::chord ? density.load() : 0.0f);
}

std::array<int, Track::notesForOthers> Track::partNotes() const noexcept
{
    std::array<int, notesForOthers> all;
    auto end = std::copy (melody.notes().begin(), melody.notes().end(), all.begin());
    *end++ = bass.note();
    std::copy (chordNotes.begin() + 4, chordNotes.end(), end);
    return all;
}

void Track::resetParts() noexcept
{
    melody.reset();
    bass.reset();
}

void Track::prepare (double rate, int blockSize, int index)
{
    melody.prepare (rate, index);
    bass.prepare (rate);
    midi.ensureSize (8192);
    for (auto& channel : mix)
        channel.assign ((size_t) blockSize, 0.0f);
    motion.setBrightness (brightness.load());
    motion.setMovement (movement.load());
    motion.prepare (rate);
    sideGain = {};
    gate = 0.0f;
    rack.prepare (rate, blockSize);
}

void Track::collectNotes (const Block& block) noexcept
{
    midi.clear();
    const auto add = [this] (std::span<const moodfield::NoteWeaver::Event> events)
    {
        for (const auto& event : events)
            midi.addEvent (event.on ? MidiMessage::noteOn (1, event.note, (uint8) 84) : MidiMessage::noteOff (1, event.note), 0);
    };

    if (block.playing && ! block.clearing && open && rack.hasPlayer())
    {
        const auto mode = block.automatic ? notes.load() : Notes::keys;
        std::array pitches { -1, -1, -1, -1, -1, -1 };
        auto overlap = block.rate / jmax (0.25f, block.speed);
        if (mode == Notes::chord)
            pitches = chordNotes;
        else if (mode == Notes::bass)
        {
            pitches[0] = bass.note();
            if (length < 0.995f)
                overlap = 0.0; // A short note must not ring on.
        }
        else if (mode == Notes::one)
            pitches[0] = 38; // D2
        else if (mode == Notes::melody || mode == Notes::single)
        {
            std::copy (melody.notes().begin(), melody.notes().end(), pitches.begin());
            overlap = 0.0;
        }
        add (weaver.update (pitches, (int) overlap, block.numSamples,
                            mode == Notes::one ? std::span<const int>() : std::span<const int> (block.chords.notes())));

        std::array<bool, 128> down {};
        for (size_t i = 0; i < down.size(); ++i)
            down[i] = keys[i].load();
        add (weaver.setKeys (down));
    }
    else
    {
        add (weaver.releaseAll());
    }

    if (block.clearingStarts)
        for (int channel = 1; channel <= 16; ++channel)
            for (int controller : { 64, 120, 123 }) // Sustain off, all sound off, all notes off.
                midi.addEvent (MidiMessage::controllerEvent (channel, controller, 0), 0);

    std::array<uint64, 2> held {};
    for (int note = 0; note < 128; ++note)
        if (weaver.isSounding (note))
            held[(size_t) note / 64] |= (uint64) 1 << (note % 64);
    sounding[0] = held[0];
    sounding[1] = held[1];
}

void Track::process (const Block& block, const std::array<float*, 2>& output) noexcept
{
    const auto n = block.numSamples;
    collectNotes (block);
    const auto* const* played = rack.process (midi, n);

    // The gate closes in 30 ms while a plugin changes.
    const auto wanted = open.load();
    const auto step = (float) (n / (block.rate * 0.03));
    gate = wanted ? jmin (1.0f, gate + step) : jmax (0.0f, gate - step);

    if (played != nullptr && n <= (int) mix[0].size())
    {
        for (size_t c = 0; c < 2; ++c)
            FloatVectorOperations::copyWithMultiply (mix[c].data(), played[c], soundGain.load(), n);
        motion.setBrightness (brightness.load());
        motion.setMovement (movement.load());
        motion.process (mix[0].data(), mix[1].data(), n);

        const auto audible = ! mute && (solo || ! block.anySolo);
        const auto level = audible ? gate * Decibels::decibelsToGain (levelDb.load(), -60.0f) : 0.0f;
        const auto place = pan.load();
        const std::array<float, 2> sides { level * jmin (1.0f, 1.0f - place), level * jmin (1.0f, 1.0f + place) };
        auto top = 0.0f;
        for (size_t c = 0; c < 2; ++c)
        {
            const auto gainStep = (sides[c] - sideGain[c]) / (float) n;
            for (int i = 0; i < n; ++i)
            {
                sideGain[c] += gainStep;
                const auto x = mix[c][(size_t) i] * sideGain[c];
                output[c][i] += x;
                top = jmax (top, std::abs (x));
            }
        }
        peak = jmax (peak.load(), top);
    }
    closed = ! wanted && gate <= 0.0f;
}
