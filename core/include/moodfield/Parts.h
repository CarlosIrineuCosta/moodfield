#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <span>

namespace moodfield
{
/** A note length for a control from 0 to 1: 0.1 to 12 seconds. The end of the range holds each note. */
float noteSeconds (float length) noexcept;
inline constexpr float heldForever = std::numeric_limits<float>::infinity();

/** The part of a chord that one instrument plays. Density goes from the bass alone, over the four voices
    at the middle, to six notes. A voice keeps its place, and -1 is a silent voice. */
std::array<int, 6> chordPart (std::span<const int, 4> chord, float density) noexcept;

/** Plays the bass of the chord. Low density gives one note for each chord. High density repeats it often,
    sometimes one octave higher. It never allocates and never locks. */
class BassPart
{
public:
    void prepare (double sampleRate) noexcept;
    void reset() noexcept;
    void startAfter (double seconds) noexcept { untilStep = seconds; } // Joins the steps of the other parts.
    void setDensity (float) noexcept;
    void setSeconds (float seconds) noexcept { length = seconds; }
    void process (std::span<const int, 4> chord, float speed, int numSamples) noexcept;

    /** A MIDI note, or -1 for silence. */
    int note() const noexcept { return current; }

private:
    double rate = 48000.0, untilStep = 0.0, left = 0.0;
    float length = heldForever;
    int every = 8, stepsLeft = 0, count = 0;
    int root = -1, current = -1, next = -1;
};
}
