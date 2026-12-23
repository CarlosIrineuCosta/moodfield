#include "AudioEngine.h"

#include <moodfield/AudioChoice.h>

using namespace juce;

void AudioEngine::Manager::createAudioDeviceTypes (OwnedArray<AudioIODeviceType>& types)
{
    for (auto* type : { AudioIODeviceType::createAudioIODeviceType_ASIO(),
                        AudioIODeviceType::createAudioIODeviceType_WASAPI (WASAPIDeviceMode::shared) })
        if (type != nullptr)
            types.add (type);
}

AudioEngine::AudioEngine (bool isTest) : testMode (isTest)
{
    manager.getAvailableDeviceTypes(); // Scans the names. It does not open a device.
    manager.addAudioCallback (this);
}

AudioEngine::~AudioEngine()
{
    fadeOutAndWait();
    manager.removeAudioCallback (this);
    manager.closeAudioDevice();
}

void AudioEngine::rescan()
{
    for (auto* type : manager.getAvailableDeviceTypes())
        type->scanForDevices();
}

std::pair<String, String> AudioEngine::findDevice (const String& name)
{
    if (name.isNotEmpty())
        for (auto* type : manager.getAvailableDeviceTypes())
            for (const auto& device : type->getDeviceNames (false))
                if (device.containsIgnoreCase (name))
                    return { type->getTypeName(), device };
    return {};
}

String AudioEngine::open (const String& type, const String& device, double sampleRate, int bufferSize)
{
    fadeOutAndWait();

    if (manager.getCurrentAudioDeviceType() != type)
        manager.setCurrentAudioDeviceType (type, true);

    auto setup = manager.getAudioDeviceSetup();
    setup.outputDeviceName = device;
    setup.inputDeviceName = {};
    setup.useDefaultInputChannels = false;
    setup.inputChannels.clear();
    setup.useDefaultOutputChannels = false;
    setup.outputChannels.clear();
    setup.outputChannels.setRange (0, 2, true);
    setup.sampleRate = sampleRate;
    setup.bufferSize = bufferSize;

    if (auto error = manager.setAudioDeviceSetup (setup, true); error.isNotEmpty())
        return error;

    auto* current = manager.getCurrentAudioDevice();
    if (current == nullptr)
        return "The device did not open.";

    // The driver tells its offers after it opens. Correct the choice if necessary.
    const auto rates = current->getAvailableSampleRates();
    const auto sizes = current->getAvailableBufferSizes();
    const auto bestRate = moodfield::chooseSampleRate ({ rates.begin(), (size_t) rates.size() }, sampleRate);
    const auto bestSize = moodfield::chooseBufferSize ({ sizes.begin(), (size_t) sizes.size() }, bufferSize);

    if (! approximatelyEqual (bestRate, current->getCurrentSampleRate()) || bestSize != current->getCurrentBufferSizeSamples())
    {
        setup = manager.getAudioDeviceSetup();
        setup.sampleRate = bestRate;
        setup.bufferSize = bestSize;
        return manager.setAudioDeviceSetup (setup, true);
    }
    return {};
}

void AudioEngine::start (Source newSource)
{
    // The old sound must fade out before the source can change.
    if (! running || panicking || wantSound || (! silent && newSource != source))
        return;

    source = newSource;
    xRunsAtStart = driverXRuns();
    startedAt = Time::getMillisecondCounter();
    stoppedAt = 0;
    resetCounters = true;
    silent = false;
    wantSound = true;
}

void AudioEngine::stop()
{
    if (wantSound.exchange (false))
        stoppedAt = Time::getMillisecondCounter();
}

void AudioEngine::setMuted (bool shouldBeMuted)
{
    if (muted.exchange (shouldBeMuted) != shouldBeMuted)
        Logger::writeToLog (shouldBeMuted ? "Mute on" : "Mute off");
}

void AudioEngine::panic()
{
    if (running)
        panicking = true;
    stop();
    Logger::writeToLog ("Panic");
}

void AudioEngine::fadeOutAndWait()
{
    stop();
    for (int i = 0; i < 100 && running && ! silent; ++i)
        Thread::sleep (5);
}

int AudioEngine::driverXRuns() { return jmax (0, manager.getXRunCount()); }
int AudioEngine::dropouts()    { return startedAt == 0 ? 0 : jmax (0, driverXRuns() - xRunsAtStart) + lateCallbacks.load(); }

double AudioEngine::seconds() const
{
    if (startedAt == 0)
        return 0.0;
    return ((stoppedAt != 0 ? stoppedAt : Time::getMillisecondCounter()) - startedAt) / 1000.0;
}

var AudioEngine::describe()
{
    auto* root = new DynamicObject();
    Array<var> types;
    for (auto* type : manager.getAvailableDeviceTypes())
    {
        auto* item = new DynamicObject();
        item->setProperty ("name", type->getTypeName());
        item->setProperty ("devices", type->getDeviceNames (false));
        types.add (var (item));
    }
    root->setProperty ("types", types);
    root->setProperty ("testMode", testMode);

    if (auto* device = manager.getCurrentAudioDevice())
    {
        root->setProperty ("type", device->getTypeName());
        root->setProperty ("device", device->getName());
        root->setProperty ("rate", device->getCurrentSampleRate());
        root->setProperty ("buffer", device->getCurrentBufferSizeSamples());
        root->setProperty ("bits", device->getCurrentBitDepth());

        Array<var> rates, sizes;
        for (auto r : device->getAvailableSampleRates())  rates.add (r);
        for (auto s : device->getAvailableBufferSizes())  sizes.add (s);
        root->setProperty ("rates", rates);
        root->setProperty ("buffers", sizes);
    }
    return var (root);
}

var AudioEngine::meters()
{
    auto* root = new DynamicObject();
    root->setProperty ("running", running.load());
    root->setProperty ("playing", wantSound.load());
    root->setProperty ("source", source.load() == Source::drone ? "drone" : "tone");
    root->setProperty ("mood", mood.load());
    root->setProperty ("muted", muted.load());
    root->setProperty ("speed", speed.load());
    root->setProperty ("volumeDb", volumeDb.load());
    root->setProperty ("peakDb", Decibels::gainToDecibels (peak.exchange (0.0f), -100.0f));
    root->setProperty ("load", manager.getCpuUsage() * 100.0);
    root->setProperty ("dropouts", dropouts());
    root->setProperty ("seconds", seconds());
    return var (root);
}

String AudioEngine::summary()
{
    return "seconds=" + String (seconds(), 1)
         + " samples=" + String (samplesPlayed.load())
         + " driver-xruns=" + String (jmax (0, driverXRuns() - xRunsAtStart))
         + " late-callbacks=" + String (lateCallbacks.load())
         + " longest-gap-ms=" + String (longestGapMs.load(), 1)
         + " bad-samples=" + String (badSamples.load())
         + (testMode ? " test-mode" : "");
}

void AudioEngine::audioDeviceAboutToStart (AudioIODevice* device)
{
    rate = device->getCurrentSampleRate();
    fade.prepare (rate);
    tone.prepare (rate);
    drone.prepare (rate);
    safety.prepare (rate);
    master.setVolumeDb (volumeDb.load());
    master.prepare (rate);
    panicking = false;
    lastCallback = 0;
    silent = true;
    running = true;
}

void AudioEngine::audioDeviceStopped()
{
    running = false;
    silent = true;
    peak = 0.0f;
    if (wantSound.exchange (false))
        stoppedAt = Time::getMillisecondCounter();
}

void AudioEngine::audioDeviceError (const String& message)
{
    MessageManager::callAsync ([message] { Logger::writeToLog ("Audio device error: " + message); });
}

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs,
                                                    int numSamples, const AudioIODeviceCallbackContext&)
{
    const ScopedNoDenormals noDenormals;
    const auto now = Time::getHighResolutionTicks();

    if (resetCounters.exchange (false))
    {
        lateCallbacks = 0;
        longestGapMs = 0.0;
        samplesPlayed = 0;
        lastCallback = 0;
    }

    const auto wanted = wantSound.load();

    // A gap longer than two buffers plus 5 ms means that the driver probably ran dry.
    if (lastCallback != 0 && wanted && rate > 0.0)
    {
        const auto gap = Time::highResolutionTicksToSeconds (now - lastCallback) * 1000.0;
        longestGapMs = jmax (longestGapMs.load(), gap);
        if (gap > 2000.0 * numSamples / rate + 5.0)
            ++lateCallbacks;
    }
    lastCallback = now;

    fade.setOpen (wanted);
    const auto useDrone = source.load() == Source::drone;
    drone.setMood (mood.load());
    drone.setSpeed (speed.load());
    for (int i = 0; i < numSamples; ++i)
    {
        const auto gain = fade.next();
        float left = 0.0f, right = 0.0f;
        if (gain > 0.0f)
        {
            if (useDrone)
                drone.process (&left, &right, 1);
            else
                left = right = tone.next();
        }
        for (int c = 0; c < numOutputs; ++c)
            outputs[c][i] = c == 0 ? left * gain : c == 1 ? right * gain : 0.0f;
    }

    safety.process (outputs, numOutputs, numSamples);

    const auto clearing = panicking.load();
    master.setVolumeDb (volumeDb.load());
    master.setMuted (muted.load() || clearing);
    master.process (outputs, numOutputs, numSamples);
    if (master.isClosed() && ! wanted)
    {
        // The gate is shut, so the source can stop without a click.
        fade.prepare (rate);
        if (clearing)
        {
            drone.reset();
            panicking = false;
        }
    }
    peak = jmax (peak.load(), master.lastPeak()); // The screen reads it and resets it.
    badSamples = safety.badSamples();
    if (wanted)
        samplesPlayed += numSamples;
    if (! wanted && fade.isSilent())
        silent = true;

    if (testMode)
        for (int c = 0; c < numOutputs; ++c)
            if (outputs[c] != nullptr)
                FloatVectorOperations::clear (outputs[c], numSamples);
}
