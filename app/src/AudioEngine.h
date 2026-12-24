#pragma once

#include <atomic>

#include <juce_audio_devices/juce_audio_devices.h>
#include <moodfield/ChordWalk.h>
#include <moodfield/DronePreview.h>
#include <moodfield/Fade.h>
#include <moodfield/MasterStage.h>
#include <moodfield/SafetyStage.h>
#include <moodfield/StepClock.h>
#include <moodfield/TestTone.h>

#include "Track.h"
#include "TrackWorkers.h"

/** Owns the audio device and the master path. Call every public method on the message thread. */
class AudioEngine final : private juce::AudioIODeviceCallback
{
public:
    /** A test engine runs the full path but sends silence to the device. */
    AudioEngine (bool isTest, bool useSeveralCores);
    ~AudioEngine() override;

    juce::String open (const juce::String& type, const juce::String& device, double sampleRate, int bufferSize);
    enum class Source { tone, drone, plugins };
    void start (Source);
    void setMood (int index) noexcept { mood = juce::jlimit (0, moodfield::DronePreview::numMoods - 1, index); }
    void stop();

    /** Silences the output in 5 ms. The sound keeps running behind the mute. */
    void setMuted (bool shouldBeMuted);
    void setSpeed (float newSpeed) noexcept { speed = newSpeed; }

    int getMood() const noexcept { return mood; }
    float getSpeed() const noexcept { return speed; }
    double getTempo() const noexcept { return moodfield::StepClock::tempoOf (speed); }
    bool isMuted() const noexcept { return muted; }
    bool tracksPlay() const noexcept { return wantSound && source == Source::plugins && ! onlyKeys; }
    void nextChord() noexcept { chordWanted = true; }

    static constexpr int numTracks = 4;
    Track& track (int index) { return tracks[(size_t) juce::jlimit (0, numTracks - 1, index)]; }

    /** A key starts the sound if it is silent. Then only the keys play, until start(). */
    void setKey (int trackIndex, int note, bool down);

    /** Loads a Surge XT preset, matches its level and plays it. */
    /** Without a gain, the app measures the preset. */
    bool playSurgePreset (Track&, PluginRack::Slot, const juce::File&, std::optional<float> gainDb);

    /** Silences and clears everything that sounds, then leaves the audio on. */
    void panic();

    /** The volume starts low each time the app starts. The app does not save it. */
    void setVolumeDb (float db) noexcept { volumeDb = juce::jlimit (moodfield::MasterStage::minDb, maxVolumeDb, db); }
    float getVolumeDb() const noexcept { return volumeDb; }
    static constexpr float maxVolumeDb = 10.0f; // Above 0 dB the limiter keeps the ceiling.
    bool isPlaying() const noexcept { return wantSound.load(); }

    /** Finds a device by name. ASIO devices come first. Returns {type, device}. */
    std::pair<juce::String, juce::String> findDevice (const juce::String& name);
    void rescan();

    /** The other tracks keep playing during a change. */
    juce::String loadPlugin (Track&, PluginRack::Slot, const juce::PluginDescription&, const juce::MemoryBlock& state = {});
    void removePlugin (Track&, PluginRack::Slot);

    /** Three effects for the whole mix, before the limiter and the master volume. */
    juce::String loadMasterPlugin (PluginRack::Slot, const juce::PluginDescription&, const juce::MemoryBlock& state = {});
    void removeMasterPlugin (PluginRack::Slot);
    PluginRack& masterRack() noexcept { return masterEffects; }
    std::array<juce::var, PluginRack::numSlots> masterMissing; // Like Track::missing.

    /** The notes and controls since the last start, for a MIDI file. */
    Take take;

    /** The track that a MIDI keyboard plays. */
    std::atomic<int> keyboardTrack { 0 };
    juce::var describe();

    /** Also resets the peak, so call it from one place only. */
    juce::var meters();
    juce::String summary();

    /** What each plugin and the whole app cost since the last call. Call it once each second. */
    juce::var costs();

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
    bool hasInstrument() const;
    void fadeOutAndWait();
    void closeMaster();
    int driverXRuns();
    int dropouts();
    double seconds() const;

    /** Tells every plugin the tempo and the place in the piece. */
    struct PlayHead final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override;
        std::atomic<double> tempo { 100.0 }, beats { 0.0 }, rate { 48000.0 };
        std::atomic<bool> playing { false };
    };
    PlayHead playHead; // It must outlive the plugins.
    void recordControls();

    PluginRack masterEffects;
    std::array<Track, numTracks> tracks; // They must outlive the device manager.
    const Track::Block* blockNow = nullptr; // For the helpers.
    TrackWorkers workers;
    Manager manager;
    const bool testMode;
    int xRunsAtStart = 0;
    int quietReadings = 0;
    int dropoutsLogged = 0;
    double costsAt = 0.0, cpuBefore = 0.0;
    void logDropouts();
    juce::uint32 startedAt = 0, stoppedAt = 0;

    // Shared between the threads.
    std::atomic<bool> wantSound { false }, running { false }, silent { true };
    std::atomic<Source> source { Source::tone };
    std::atomic<int> mood { 1 }; // Open is the calmest mood.
    std::atomic<bool> onlyKeys { false }; // A key started the sound.
    std::atomic<bool> chordWanted { false };
    std::atomic<bool> muted { false }, panicking { false };
    std::atomic<float> speed { 1.0f };
    std::atomic<float> volumeDb { moodfield::MasterStage::startDb };
    std::atomic<float> peak { 0.0f };
    std::array<std::atomic<float>, 2> mixPeak {};  // Before the limiter.
    std::atomic<float> limiterGain { 1.0f };
    std::atomic<bool> masterOpen { true }, masterClosed { false };
    std::atomic<int> lateCallbacks { 0 };
    std::atomic<double> longestGapMs { 0.0 };
    std::atomic<double> worstBlockMs { 0.0 }, slowestBlockMs { 0.0 }, recentGapMs { 0.0 }, budgetMs { 0.0 };
    std::atomic<juce::int64> samplesPlayed { 0 };
    std::atomic<juce::uint64> badSamples { 0 };
    std::atomic<bool> resetCounters { false };

    // Audio thread only.
    moodfield::Fade fade;
    moodfield::TestTone tone;
    moodfield::DronePreview drone;
    moodfield::ChordWalk chords;
    moodfield::StepClock clock;
    std::array<std::vector<float>, 2> mix;
    float masterGate = 1.0f;
    bool toneIsClear = true;
    bool panicSent = false;
    void playTracks (bool playing, int numSamples) noexcept; // Fills the mix.
    moodfield::SafetyStage safety;
    moodfield::MasterStage master;
    juce::int64 lastCallback = 0;
    double rate = 0.0;
};
