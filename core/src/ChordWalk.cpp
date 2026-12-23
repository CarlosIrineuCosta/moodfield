#include <moodfield/ChordWalk.h>

#include <algorithm>
#include <cmath>
#include <span>

namespace moodfield
{
using Chord = std::array<int, ChordWalk::numVoices>;
struct Mood { std::array<int, 5> scale; std::array<Chord, 4> chords; };

// The scales are semitones above D. The chords are MIDI notes, and 38 is D2.
static constexpr std::array<Mood, ChordWalk::numMoods> moods { {
    { { 0, 2, 4, 7, 9 },  { { { 38, 57, 64, 66 }, { 35, 54, 62, 69 }, { 45, 52, 59, 66 }, { 40, 59, 62, 66 } } } }, // Luminous
    { { 0, 2, 5, 7, 9 },  { { { 38, 57, 62, 64 }, { 43, 50, 59, 64 }, { 45, 52, 62, 67 }, { 40, 55, 62, 67 } } } }, // Open
    { { 0, 2, 5, 7, 10 }, { { { 38, 57, 60, 67 }, { 43, 50, 57, 60 }, { 36, 55, 62, 64 }, { 45, 52, 60, 67 } } } }, // Suspended
    { { 0, 3, 5, 7, 10 }, { { { 38, 57, 60, 65 }, { 41, 48, 57, 67 }, { 36, 55, 62, 65 }, { 43, 50, 60, 65 } } } }, // Shadow
    { { 0, 3, 5, 8, 10 }, { { { 38, 55, 58, 65 }, { 34, 53, 60, 67 }, { 43, 50, 58, 60 }, { 36, 55, 58, 65 } } } }, // Veiled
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

void ChordWalk::moveOneVoice() noexcept
{
    const auto& scale = moods[static_cast<std::size_t> (mood)].scale;
    for (int attempt = 0; attempt < 16; ++attempt)
    {
        const auto voice = 1 + random() % (numVoices - 1);
        const auto step = static_cast<int> (random() % 11) - 5;
        const auto note = target[voice] + step;
        const auto inScale = std::find (scale.begin(), scale.end(), ((note - 38) % 12 + 12) % 12) != scale.end();
        if (inScale && note >= 50 && note <= 72 && std::find (target.begin(), target.end(), note) == target.end())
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
        for (std::size_t i = 0; i < current.size(); ++i)
            if (current[i] != target[i])
            {
                current[i] = target[i];
                untilVoice = voiceGap;
                break;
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
