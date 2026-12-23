#include <moodfield/ChordWalk.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <span>

namespace moodfield
{
using Chord = std::array<int, ChordWalk::numVoices>;
struct Mood { std::array<int, 5> scale; std::array<Chord, 4> chords; };

// The scales are semitones above D. The chords are MIDI notes, and 38 is D2.
// Every voicing is open: the upper voices are at least a third apart, so a ninth never becomes a second.
static constexpr std::array<Mood, ChordWalk::numMoods> moods { {
    { { 0, 2, 4, 7, 9 },  { { { 38, 57, 66, 76 }, { 35, 54, 62, 69 }, { 45, 57, 64, 71 }, { 40, 59, 66, 74 } } } }, // Luminous
    { { 0, 2, 5, 7, 9 },  { { { 38, 57, 64, 71 }, { 43, 59, 62, 69 }, { 40, 59, 67, 74 }, { 45, 57, 64, 67 } } } }, // Open
    { { 0, 2, 5, 7, 10 }, { { { 38, 57, 67, 72 }, { 36, 55, 64, 74 }, { 43, 55, 62, 72 }, { 45, 52, 60, 67 } } } }, // Suspended
    { { 0, 3, 5, 7, 10 }, { { { 38, 57, 65, 72 }, { 41, 57, 60, 67 }, { 36, 55, 62, 69 }, { 43, 55, 62, 65 } } } }, // Shadow
    { { 0, 3, 5, 8, 10 }, { { { 38, 55, 58, 65 }, { 34, 53, 62, 67 }, { 43, 55, 62, 70 }, { 36, 53, 58, 67 } } } }, // Veiled
} };

const std::array<int, 5>& ChordWalk::scale() const noexcept { return moods[static_cast<std::size_t> (mood)].scale; }

static constexpr double chordSeconds = 24.0, moveSeconds = 7.0;

void ChordWalk::prepare (double sampleRate) noexcept
{
    rate = std::max (8000.0, sampleRate);
    reset();
}

void ChordWalk::reset() noexcept
{
    seed = 1;
    chord = 0;
    current = target = moods[static_cast<std::size_t> (mood)].chords[0];
    untilChord = chordSeconds;
    untilMove = moveSeconds;
    untilVoice = 0.0;
}

void ChordWalk::setMood (int index) noexcept
{
    index = std::clamp (index, 0, numMoods - 1);
    if (index != mood)
    {
        mood = index;
        choose (0, 0.4);
    }
}

void ChordWalk::setSpeed (float newSpeed) noexcept
{
    speed = std::isfinite (newSpeed) ? std::clamp (static_cast<double> (newSpeed), 0.25, 8.0) : 1.0;
}

void ChordWalk::nextChord() noexcept { choose ((chord + 1 + static_cast<int> (random() % 3)) % 4, 0.4); }

std::uint32_t ChordWalk::random() noexcept
{
    seed = seed * 1664525u + 1013904223u;
    return seed >> 16;
}

void ChordWalk::choose (int newChord, double secondsBetweenVoices) noexcept
{
    chord = newChord;
    target = moods[static_cast<std::size_t> (mood)].chords[static_cast<std::size_t> (chord)];
    voiceGap = secondsBetweenVoices;
    untilVoice = 0.0;
    untilChord = chordSeconds;
    untilMove = moveSeconds;
}

/** True if the note is at least a third away from the other voices. */
static bool isOpen (const Chord& chord, std::size_t voice, int note) noexcept
{
    for (std::size_t i = 0; i < chord.size(); ++i)
        if (i != voice && std::abs (chord[i] - note) < 3)
            return false;
    return true;
}

void ChordWalk::moveOneVoice() noexcept
{
    const auto& scale = moods[static_cast<std::size_t> (mood)].scale;
    for (int attempt = 0; attempt < 16; ++attempt)
    {
        const auto voice = 1 + random() % (numVoices - 1);
        const auto step = static_cast<int> (random() % 15) - 7;
        const auto note = target[voice] + step;
        const auto inScale = std::find (scale.begin(), scale.end(), ((note - 38) % 12 + 12) % 12) != scale.end();
        if (inScale && step != 0 && note >= 50 && note <= 76 && isOpen (target, voice, note))
        {
            target[voice] = note;
            return;
        }
    }
}

void ChordWalk::process (int numSamples) noexcept
{
    const auto seconds = numSamples / rate * speed;

    if ((untilVoice -= seconds) <= 0.0)
    {
        // First move a voice that keeps the chord open while the others wait.
        auto next = current.size();
        for (std::size_t i = current.size(); i-- > 0;)
            if (current[i] != target[i] && (next == current.size() || isOpen (current, i, target[i])))
                next = i;
        if (next < current.size())
        {
            current[next] = target[next];
            untilVoice = voiceGap;

            // After a mood change, a note of the old mood can be a minor second away. It moves at once too.
            for (bool moved = true; moved;)
            {
                moved = false;
                for (std::size_t a = 0; a < current.size(); ++a)
                    for (std::size_t b = 0; b < current.size(); ++b)
                        if (const auto distance = std::abs (current[a] - current[b]) % 12;
                            (distance == 1 || distance == 11) && current[a] != target[a])
                        {
                            current[a] = target[a];
                            moved = true;
                        }
            }
        }
    }

    if ((untilChord -= seconds) <= 0.0)
        choose ((chord + 1 + static_cast<int> (random() % 3)) % 4, 1.5);
    else if ((untilMove -= seconds) <= 0.0)
    {
        untilMove = moveSeconds;
        moveOneVoice();
    }
}
}
