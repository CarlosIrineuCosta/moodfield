#include "Track.h"

using namespace juce;

/** The order is the order of Track::Notes. The styles have the order of the core classes. */
static const std::array<Track::Mode, (size_t) Track::Notes::numNotes>& modes()
{
    static const std::array<Track::Mode, (size_t) Track::Notes::numNotes> table { {
        { "chord",    "Chord",         true,  false, "", {} },
        { "bass",     "Bass",          true,  true,  "", {} },
        { "melody",   "Melody",        true,  true,  "", {} },
        { "single",   "Single notes",  true,  true,  "", {} },
        { "one",      "One held note", false, false, "", {} },
        { "keys",     "Only my keys",  false, false, "", {} },
        { "melody2",  "Melody 2",      true,  true,  "Against Melody", { "Always higher", "Always lower", "Answers it", "Free" } },
        { "arpeggio", "Arpeggio",      true,  true,  "Direction", { "Up", "Down", "Up and down", "Wander" } },
        { "rhythm",   "Rhythm",        true,  true,  "Pattern", { "Steady", "Off the beat", "Rolling", "Octaves" } },
    } };
    return table;
}

const Track::Mode& Track::modeOf (Notes notes) { return modes()[(size_t) notes]; }

var Track::describeModes()
{
    // The menu order. The internal order must not change.
    Array<var> list;
    for (auto notes : { Notes::chord, Notes::bass, Notes::melody, Notes::melody2, Notes::single, Notes::arpeggio, Notes::rhythm, Notes::one, Notes::keys })
    {
        const auto& mode = modeOf (notes);
        auto* item = new DynamicObject();
        item->setProperty ("id", mode.id);
        item->setProperty ("text", mode.text);
        item->setProperty ("density", mode.density);
        item->setProperty ("length", mode.length);
        item->setProperty ("styleLabel", mode.styleLabel);
        Array<var> styles;
        for (const auto* style : mode.styles)
            styles.add (style);
        item->setProperty ("styles", styles);
        list.add (var (item));
    }
    return list;
}

Track::Notes Track::notesFrom (const String& name)
{
    for (size_t i = 0; i < modes().size(); ++i)
        if (name == modes()[i].id)
            return (Notes) i;
    return Notes::keys;
}

void Track::setNotes (Notes wanted) noexcept
{
    if (notes.exchange (wanted) != wanted)
        style = 0;
}

void Track::setStyle (int wanted) noexcept
{
    style = jlimit (0, jmax (0, (int) modeOf (notes).styles.size() - 1), wanted);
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

void Track::playParts (const moodfield::ChordWalk& chords, const moodfield::StepClock& clock, std::span<const int> others,
                       const moodfield::Lead& lead, float speed, int numSamples) noexcept
{
    const auto mode = notes.load();
    const auto isNew = std::exchange (modeBefore, mode) != mode; // A new part joins the steps of the others.
    const auto seconds = moodfield::noteSeconds (length.load());
    if (mode == Notes::melody || mode == Notes::single)
    {
        melody.setSingle (mode == Notes::single);
        if (isNew)
            melody.startAfter (clock.untilStep());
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
        if (isNew)
            bass.startAfter (clock.untilStep());
        bass.setDensity (density.load());
        bass.setSeconds (seconds);
        bass.process (chords.notes(), speed, numSamples);
    }
    else
    {
        bass.reset();
    }

    if (mode == Notes::melody2)
    {
        if (isNew)
            second.startAfter (clock.untilStep());
        second.setRelation (style.load());
        second.setDensity (density.load());
        second.setSeconds (seconds);
        second.process (chords.notes(), others, lead, speed, numSamples);
    }
    else
    {
        second.reset();
    }

    if (mode == Notes::arpeggio || mode == Notes::rhythm)
    {
        line.setKind (mode == Notes::arpeggio ? moodfield::RunningLine::Kind::arpeggio : moodfield::RunningLine::Kind::rhythm);
        line.setStyle (style.load());
        line.setDensity (density.load());
        line.setSeconds (seconds);
        line.process (chords.notes(), others, clock, sampleRate, numSamples);
    }
    else
    {
        line.reset();
    }
    chordNotes = moodfield::chordPart (chords.notes(), mode == Notes::chord ? density.load() : 0.0f);
}

std::array<int, Track::notesForOthers> Track::partNotes() const noexcept
{
    std::array<int, notesForOthers> all;
    auto end = std::copy (melody.notes().begin(), melody.notes().end(), all.begin());
    *end++ = bass.note();
    *end++ = second.note();
    *end++ = line.note();
    std::copy (chordNotes.begin() + 4, chordNotes.end(), end);
    return all;
}

void Track::resetParts() noexcept
{
    melody.reset();
    bass.reset();
    second.reset();
    line.reset();
    modeBefore = Notes::numNotes;
}

void Track::prepare (double rate, int blockSize, int index)
{
    melody.prepare (rate, index);
    bass.prepare (rate);
    second.prepare (rate, index);
    line.prepare (index);
    modeBefore = Notes::numNotes;
    trackIndex = index;
    sampleRate = rate;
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
    const auto add = [this, &block] (std::span<const moodfield::NoteWeaver::Event> events)
    {
        for (const auto& event : events)
        {
            midi.addEvent (event.on ? MidiMessage::noteOn (1, event.note, (uint8) event.velocity) : MidiMessage::noteOff (1, event.note), event.sample);
            block.take.addNote (trackIndex, event.note, event.on ? event.velocity : 0, event.sample);
        }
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
        else if (mode == Notes::melody2)
        {
            pitches[0] = second.note();
            overlap = 0.0;
        }
        add (weaver.update (pitches, (int) overlap, block.numSamples,
                            mode == Notes::one ? std::span<const int>() : std::span<const int> (block.chords.notes())));

        const auto runs = mode == Notes::arpeggio || mode == Notes::rhythm;
        if (std::exchange (lineBefore, mode) != mode)
            add (weaver.endLine());
        if (runs)
            add (weaver.play (line.events()));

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

void Track::render (const Block& block) noexcept
{
    const auto n = block.numSamples;
    rendered = false;
    const auto gain = jmax (0.0001f, voices[0].gain.load());
    rack.setBlend (blend.load(), voices[1].gain.load() / gain);
    const auto* const* played = rack.process (midi, n);

    // The gate closes in 30 ms while a plugin changes.
    const auto wanted = open.load();
    const auto step = (float) (n / (block.rate * 0.03));
    gate = wanted ? jmin (1.0f, gate + step) : jmax (0.0f, gate - step);

    if (played != nullptr && n <= (int) mix[0].size())
    {
        for (size_t c = 0; c < 2; ++c)
            FloatVectorOperations::copyWithMultiply (mix[c].data(), played[c], gain, n);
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
                auto& x = mix[c][(size_t) i];
                x *= sideGain[c];
                top = jmax (top, std::abs (x));
            }
        }
        peak = jmax (peak.load(), top);
        rendered = true;
    }
    closed = ! wanted && gate <= 0.0f;
}

void Track::addTo (const std::array<float*, 2>& output, int numSamples) noexcept
{
    if (rendered)
        for (size_t c = 0; c < 2; ++c)
            FloatVectorOperations::add (output[c], mix[c].data(), numSamples);
}
