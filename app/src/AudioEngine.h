#pragma once

#include <atomic>

#include <juce_audio_devices/juce_audio_devices.h>
#include <moodfield/Fade.h>
#include <moodfield/SafetyStage.h>
#include <moodfield/TestTone.h>

/** Owns the audio device and the master path. Call every public method on the message thread. */
class AudioEngine final : private juce::AudioIODeviceCallback
{
public:
    /** A muted engine runs the full path but sends silence to the device. Tests use it. */
    explicit AudioEngine (bool isMuted);
    ~AudioEngine() override;

    juce::String open (const juce::String& type, const juce::String& device, double sampleRate, int bufferSize);
    void start();
    void stop();
    bool isPlaying() const noexcept { return wantTone.load(); }

    /** Finds a device by name. ASIO devices come first. Returns {type, device}. */
    std::pair<juce::String, juce::String> findDevice (const juce::String& name);
    void rescan();
    juce::var describe();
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

    void fadeOutAndWait();
    int driverXRuns();
    int dropouts();
    double seconds() const;

    Manager manager;
    const bool muted;
    int xRunsAtStart = 0;
    juce::uint32 startedAt = 0, stoppedAt = 0;

    // Shared between the threads.
    std::atomic<bool> wantTone { false }, running { false }, silent { true };
    std::atomic<float> peak { 0.0f };
    std::atomic<int> lateCallbacks { 0 };
    std::atomic<double> longestGapMs { 0.0 };
    std::atomic<juce::int64> samplesPlayed { 0 };
    std::atomic<juce::uint64> badSamples { 0 };
    std::atomic<bool> resetCounters { false };

    // Audio thread only.
    moodfield::Fade fade;
    moodfield::TestTone tone;
    moodfield::SafetyStage safety;
    juce::int64 lastCallback = 0;
    double rate = 0.0;
};
