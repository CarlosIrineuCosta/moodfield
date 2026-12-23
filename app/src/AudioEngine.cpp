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
    if (newSource == Source::plugins && ! rack.has (PluginRack::instrument))
        return;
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

    // The audio thread sends the note-offs and shuts the gate. Then the plugins can restart.
    for (int i = 0; i < 100 && running && panicking; ++i)
        Thread::sleep (5);
    rack.restart();
}

String AudioEngine::loadPlugin (PluginRack::Slot slot, const PluginDescription& description)
{
    if (source == Source::plugins)
        fadeOutAndWait();
    const auto error = rack.load (slot, description);
    Logger::writeToLog ("Load " + description.name + ": " + (error.isEmpty() ? "ok" : error));
    return error;
}

void AudioEngine::removePlugin (PluginRack::Slot slot)
{
    if (source == Source::plugins)
        fadeOutAndWait();
    rack.remove (slot);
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
    root->setProperty ("source", source.load() == Source::drone ? "drone" : source.load() == Source::tone ? "tone" : "plugins");
    root->setProperty ("mood", mood.load());
    root->setProperty ("oneNote", oneNote.load());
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
    notes.ensureSize (8192);
    unused.assign ((size_t) device->getCurrentBufferSizeSamples(), 0.0f);
    rack.prepare (rate, device->getCurrentBufferSizeSamples());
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
    rack.deviceStopped();
    silent = true;
    peak = 0.0f;
    if (wantSound.exchange (false))
        stoppedAt = Time::getMillisecondCounter();
}

void AudioEngine::audioDeviceError (const String& message)
{
    MessageManager::callAsync ([message] { Logger::writeToLog ("Audio device error: " + message); });
}

const float* const* AudioEngine::playPlugins (bool playing, int numSamples) noexcept
{
    notes.clear();
    const auto add = [this] (std::span<const moodfield::NoteWeaver::Event> events)
    {
        for (const auto& event : events)
            notes.addEvent (event.on ? MidiMessage::noteOn (1, event.note, (uint8) 84) : MidiMessage::noteOff (1, event.note), 0);
    };

    const auto clearing = panicking.load();
    if (playing && ! clearing && numSamples <= (int) unused.size())
    {
        drone.process (unused.data(), unused.data(), numSamples);
        std::array<int, moodfield::DronePreview::numLayers> pitches {};
        for (int i = 0; i < (int) pitches.size(); ++i) // One voice from each layer. Pitch 0 is D1, note 26.
            pitches[(size_t) i] = i > 0 && oneNote.load() ? -1 : 26 + drone.voicePitch (i * moodfield::DronePreview::voicesPerLayer);
        add (weaver.update (pitches, (int) (rate * 3.0 / jmax (0.25f, speed.load())), numSamples));
    }
    else
    {
        add (weaver.releaseAll());
    }

    if (clearing && ! panicSent)
        for (int channel = 1; channel <= 16; ++channel)
            for (int controller : { 64, 120, 123 }) // Sustain off, all sound off, all notes off.
                notes.addEvent (MidiMessage::controllerEvent (channel, controller, 0), 0);
    panicSent = clearing;
    return rack.process (notes, numSamples);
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
    const auto active = source.load();
    drone.setMood (mood.load());
    drone.setSpeed (speed.load());
    drone.setFirstVoicesOnly (active == Source::plugins);
    const auto* const* played = playPlugins (wanted && active == Source::plugins, numSamples);
    for (int i = 0; i < numSamples; ++i)
    {
        const auto gain = fade.next();
        float left = 0.0f, right = 0.0f;
        if (gain > 0.0f)
        {
            if (active == Source::drone)
                drone.process (&left, &right, 1);
            else if (active == Source::tone)
                left = right = tone.next();
            else if (played != nullptr)
            {
                left = played[0][i];
                right = played[1][i];
            }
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
