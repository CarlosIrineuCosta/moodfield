#pragma once

#include <atomic>

#include <juce_audio_devices/juce_audio_devices.h>
#include <moodfield/ChordWalk.h>
#include <moodfield/DronePreview.h>
#include <moodfield/Fade.h>
#include <moodfield/MasterStage.h>
#include <moodfield/NoteWeaver.h>
#include <moodfield/SafetyStage.h>
#include <moodfield/SpaceReverb.h>
#include <moodfield/TestTone.h>
#include <moodfield/ToneMotion.h>

#include "PluginRack.h"

/** Owns the audio device and the master path. Call every public method on the message thread. */
class AudioEngine final : private juce::AudioIODeviceCallback
{
public:
    /** A test engine runs the full path but sends silence to the device. */
    explicit AudioEngine (bool isTest);
    ~AudioEngine() override;

    juce::String open (const juce::String& type, const juce::String& device, double sampleRate, int bufferSize);
    enum class Source { tone, drone, plugins };
    void start (Source);
    void setMood (int index) noexcept { mood = juce::jlimit (0, moodfield::DronePreview::numMoods - 1, index); }
    void stop();

    /** Silences the output in 5 ms. The sound keeps running behind the mute. */
    void setMuted (bool shouldBeMuted);
    void setSpeed (float newSpeed) noexcept { speed = newSpeed; }

    /** What the app plays on the plugins. One held note suits a plugin with its own sequencer. */
    enum class Notes { chord, one, keysOnly };
    void setNotes (Notes newNotes) noexcept { noteMode = newNotes; startedByKey = false; }

    /** The keyboard on the screen. A key starts the plugins if they are silent. */
    void setKey (int note, bool down);
    void nextChord() noexcept { chordWanted = true; }
    void setSpace (float amount) noexcept { space = amount; }
    void setBrightness (float amount) noexcept { brightness = amount; }
    void setMovement (float amount) noexcept { movement = amount; }

    /** Loads a Surge XT preset, matches its level and plays it. */
    bool playSurgePreset (const juce::File&, float gainDb);

    /** Silences and clears everything that sounds, then leaves the audio on. */
    void panic();

    /** The volume starts low each time the app starts. The app does not save it. */
    void setVolumeDb (float db) noexcept { volumeDb = db; }
    bool isPlaying() const noexcept { return wantSound.load(); }

    /** Finds a device by name. ASIO devices come first. Returns {type, device}. */
    std::pair<juce::String, juce::String> findDevice (const juce::String& name);
    void rescan();

    juce::String loadPlugin (PluginRack::Slot, const juce::PluginDescription&);
    void removePlugin (PluginRack::Slot);
    PluginRack& plugins() { return rack; }
    juce::var describe();

    /** Also resets the peak, so call it from one place only. */
    juce::var meters();
    juce::String summary();

private:
    struct Manager final : juce::AudioDeviceManager
    {
        void createAudioDeviceTypes (juce::OwnedArray<juce::AudioIODeviceType>& types) override;
    };

    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceError (const juce::String&) override;

    void startSource (Source);
    void fadeOutAndWait();
    int driverXRuns();
    int dropouts();
    double seconds() const;

    PluginRack rack; // It must outlive the device manager.
    Manager manager;
    const bool testMode;
    int xRunsAtStart = 0;
    bool startedByKey = false; // The next start then returns to the chord.
    juce::uint32 startedAt = 0, stoppedAt = 0;

    // Shared between the threads.
    std::atomic<bool> wantSound { false }, running { false }, silent { true };
    std::atomic<Source> source { Source::tone };
    std::atomic<int> mood { 1 }; // Open is the calmest mood.
    std::atomic<Notes> noteMode { Notes::chord };
    std::array<std::atomic<bool>, 128> keys {};
    std::array<std::atomic<juce::uint64>, 2> sounding {}; // One bit for each note that the plugins hold.
    std::atomic<float> space { 0.45f }, brightness { 0.75f }, movement { 0.4f }, pluginGain { 1.0f };
    std::atomic<bool> chordWanted { false };
    std::atomic<bool> muted { false }, panicking { false };
    std::atomic<float> speed { 1.0f };
    std::atomic<float> volumeDb { moodfield::MasterStage::startDb };
    std::atomic<float> peak { 0.0f };
    std::atomic<int> lateCallbacks { 0 };
    std::atomic<double> longestGapMs { 0.0 };
    std::atomic<juce::int64> samplesPlayed { 0 };
    std::atomic<juce::uint64> badSamples { 0 };
    std::atomic<bool> resetCounters { false };

    // Audio thread only.
    moodfield::Fade fade;
    moodfield::TestTone tone;
    moodfield::DronePreview drone;
    moodfield::NoteWeaver weaver;
    juce::MidiBuffer notes;
    moodfield::ChordWalk chords;
    moodfield::ToneMotion motion;
    std::array<std::vector<float>, 2> mix;
    moodfield::SpaceReverb reverb;
    bool tailIsEmpty = true;
    bool panicSent = false;
    bool playPlugins (bool playing, int numSamples) noexcept; // Fills mix.
    moodfield::SafetyStage safety;
    moodfield::MasterStage master;
    juce::int64 lastCallback = 0;
    double rate = 0.0;
};
