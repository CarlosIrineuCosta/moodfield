#pragma once

#include <array>
#include <span>

namespace moodfield
{
/** Turns the changing pitches of a few voices into notes for an instrument. A new note starts
    before the old one ends, so any instrument can crossfade. It never allocates and never locks. */
class NoteWeaver
{
public:
    static constexpr int maxVoices = 8;
    struct Event { int note; bool on; int sample = 0; int velocity = 84; };

    /** Call it once for each audio block. The result is valid until the next call. An old note ends at
        once if it is a step away from a new note, or a minor second away from a note around it. */
    std::span<const Event> update (std::span<const int> notes, int overlapSamples, int numSamples,
                                   std::span<const int> around = {}) noexcept;

    /** Adds the keys that a person plays. A shared note sounds until both let go. */
    std::span<const Event> setKeys (const std::array<bool, 128>& down) noexcept;

    /** Adds the notes of a running line. Each event keeps its sample in the block. */
    std::span<const Event> play (std::span<const Event> line) noexcept;
    std::span<const Event> endLine() noexcept;

    bool isSounding (int note) const noexcept { return holders[static_cast<std::size_t> (note)] > 0; }

    /** Ends every note that sounds. */
    std::span<const Event> releaseAll() noexcept;

private:
    struct Voice { int note = -1, old = -1, samplesLeft = 0; };
    void begin (int note) noexcept;
    void end (int note) noexcept;

    std::array<Voice, maxVoices> voices {};
    std::array<bool, 128> keys {}, running {};
    std::array<int, 128> holders {}; // Two voices can share a note for a moment.
    std::array<Event, 300> events {};
    std::size_t numEvents = 0;
};
}
