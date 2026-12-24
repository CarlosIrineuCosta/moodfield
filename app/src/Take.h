#pragma once

#include <atomic>

#include <juce_audio_basics/juce_audio_basics.h>

/** Keeps what the tracks play, all the time, so a good moment is never lost. The audio thread adds the notes.
    The message thread adds the controls and writes a MIDI file. One step of the app is one beat of the file. */
class Take
{
public:
    Take();

    // Audio thread.
    /** A take begins when the parts start. Keys that a person plays alone go to the end of the last take. */
    void beginBlock (bool sounds, bool partsPlay, double clockSteps, double stepsInBlock, int numSamples) noexcept;
    /** Velocity 0 ends the note. */
    void addNote (int track, int note, int velocity, int sample) noexcept;

    // Message thread.
    /** Moves the new notes out of the queue. Call it often. */
    void collect();
    void addControl (int track, int controller, float value);
    void addTempo (double bpm);
    void addMood (int mood);

    double seconds() const;
    bool hasNotes() const noexcept { return ! notes.empty(); }

    /** Called with a finished take before the next one replaces it, and when the parts stop. */
    std::function<void()> onEnd;

    bool write (const juce::File&, const juce::StringArray& trackNames, const juce::StringArray& moods) const;

private:
    struct Note { double beat; int track, note, velocity; };
    struct Event { enum { start, stop, note } kind; Note data; };
    struct Control { double beat; int track, controller, value; };
    struct Tempo { double beat, bpm; };
    struct Mood { double beat; int mood; };
    static constexpr int numTracks = 4;

    void push (const Event&) noexcept;
    void clear (double beat);

    juce::AbstractFifo fifo { 16384 };
    std::vector<Event> queue;
    std::atomic<int> lost { 0 };
    std::atomic<double> beatNow { 0.0 };

    // Audio thread only.
    double beat = 0.0, blockBeats = 0.0, beatsPerSample = 0.0;
    bool played = false;

    // Message thread only.
    double origin = 0.0;
    std::vector<Note> notes;
    std::vector<Control> controls;
    std::vector<Tempo> tempos;
    std::vector<Mood> moodChanges;
    std::array<std::array<int, 128>, numTracks> lastValues {};
};
