#include "Take.h"

using namespace juce;

static constexpr size_t mostEvents = 2000000; // Many hours. It keeps the memory in bounds.

Take::Take() : queue ((size_t) fifo.getTotalSize())
{
    notes.reserve (65536);
    clear (0.0);
}

void Take::push (const Event& event) noexcept
{
    const auto scope = fifo.write (1);
    if (scope.blockSize1 > 0)
        queue[(size_t) scope.startIndex1] = event;
    else
        ++lost;
}

void Take::beginBlock (bool sounds, bool partsPlay, double clockSteps, double stepsInBlock, int numSamples) noexcept
{
    beat += blockBeats; // The end of the last block.
    blockBeats = sounds ? stepsInBlock : 0.0;
    beatsPerSample = blockBeats / jmax (1, numSamples);
    if (partsPlay != played)
    {
        played = partsPlay;
        if (partsPlay) // The bars of the file are the bars of the rhythm.
            beat = 4.0 * std::ceil (beat / 4.0) + std::fmod (clockSteps, 4.0);
        push ({ partsPlay ? Event::start : Event::stop, { beat, 0, 0, 0 } });
    }
    beatNow = beat;
}

void Take::addNote (int track, int note, int velocity, int sample) noexcept
{
    push ({ Event::note, { beat + sample * beatsPerSample, track, note, velocity } });
}

void Take::clear (double from)
{
    origin = from;
    notes.clear();
    controls.clear();
    tempos.clear();
    moodChanges.clear();
    for (auto& track : lastValues)
        track.fill (-1);
}

void Take::collect()
{
    auto ended = false;
    {
        const auto scope = fifo.read (fifo.getNumReady());
        scope.forEach ([&] (int i)
        {
            const auto& event = queue[(size_t) i];
            if (event.kind == Event::start)
                clear (4.0 * std::floor (event.data.beat / 4.0));
            else if (event.kind == Event::stop)
                ended = true;
            else if (notes.size() < mostEvents)
                notes.push_back (event.data);
        });
    }
    if (const auto missing = lost.exchange (0); missing > 0)
        Logger::writeToLog ("The MIDI take lost " + String (missing) + " notes");
    if (ended && onEnd)
        onEnd();
}

void Take::addControl (int track, int controller, float value)
{
    const auto midi = jlimit (0, 127, roundToInt (value * 127.0f));
    auto& last = lastValues[(size_t) track][(size_t) controller];
    const auto before = std::exchange (last, midi);
    if (before != midi && controls.size() < mostEvents)
        controls.push_back ({ before < 0 ? origin : beatNow.load(), track, controller, midi });
}

void Take::addTempo (double bpm)
{
    if (tempos.empty() || std::abs (tempos.back().bpm - bpm) > 0.01)
        tempos.push_back ({ tempos.empty() ? origin : beatNow.load(), bpm });
}

void Take::addMood (int mood)
{
    if (moodChanges.empty() || moodChanges.back().mood != mood)
        moodChanges.push_back ({ moodChanges.empty() ? origin : beatNow.load(), mood });
}

double Take::seconds() const
{
    if (notes.empty() || tempos.empty())
        return 0.0;
    double sum = 0.0;
    const auto end = notes.back().beat;
    for (size_t i = 0; i < tempos.size(); ++i)
    {
        const auto from = i == 0 ? origin : tempos[i].beat;
        const auto to = i + 1 < tempos.size() ? jmin (end, tempos[i + 1].beat) : end;
        sum += jmax (0.0, to - from) * 60.0 / tempos[i].bpm;
    }
    return sum;
}

bool Take::write (const File& file, const StringArray& trackNames, const StringArray& moods) const
{
    static constexpr int ticksPerBeat = 960;
    const auto tick = [this] (double beat) { return std::round (jmax (0.0, beat - origin) * ticksPerBeat); };
    const auto add = [&tick] (MidiMessageSequence& to, MidiMessage message, double beat) { to.addEvent (message.withTimeStamp (tick (beat))); };

    MidiFile midi;
    midi.setTicksPerQuarterNote (ticksPerBeat);
    MidiMessageSequence main;
    main.addEvent (MidiMessage::textMetaEvent (3, "Moodfield"));
    main.addEvent (MidiMessage::timeSignatureMetaEvent (4, 4));
    for (const auto& change : tempos)
        add (main, MidiMessage::tempoMetaEvent (roundToInt (60000000.0 / change.bpm)), change.beat);
    for (const auto& change : moodChanges)
        add (main, MidiMessage::textMetaEvent (6, moods[change.mood]), change.beat); // A marker.
    main.sort();
    midi.addTrack (main);

    for (int track = 0; track < numTracks; ++track)
    {
        MidiMessageSequence part;
        part.addEvent (MidiMessage::textMetaEvent (3, trackNames[track]));
        std::array<bool, 128> on {};
        double end = origin;
        for (const auto& change : controls)
            if (change.track == track)
                add (part, MidiMessage::controllerEvent (track + 1, change.controller, change.value), change.beat);
        for (const auto& note : notes)
        {
            end = note.beat;
            if (note.track != track || (note.velocity == 0 && ! on[(size_t) note.note]))
                continue; // The start of that note was before this take.
            on[(size_t) note.note] = note.velocity > 0;
            add (part, note.velocity > 0 ? MidiMessage::noteOn (track + 1, note.note, (uint8) note.velocity) : MidiMessage::noteOff (track + 1, note.note), note.beat);
        }
        for (int note = 0; note < 128; ++note)
            if (on[(size_t) note])
                add (part, MidiMessage::noteOff (track + 1, note), end);
        midi.addTrack (part);
    }

    file.getParentDirectory().createDirectory();
    TemporaryFile temporary (file);
    {
        FileOutputStream stream (temporary.getFile());
        if (! stream.openedOk() || ! midi.writeTo (stream, 1))
            return false;
    }
    return temporary.overwriteTargetFileWithTemporary();
}
