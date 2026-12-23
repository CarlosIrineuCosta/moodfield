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
    if (newSource == Source::plugins && startedByKey)
        setNotes (Notes::chord);
    startSource (newSource);
}

void AudioEngine::startSource (Source newSource)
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
    for (auto& key : keys)
        key = false;
}

void AudioEngine::setKey (int note, bool down)
{
    if (! isPositiveAndBelow (note, (int) keys.size()))
        return;
    if (down && ! wantSound)
    {
        if (noteMode.exchange (Notes::keysOnly) != Notes::keysOnly)
            startedByKey = true;
        startSource (Source::plugins);
        if (! wantSound)
            return;
    }
    keys[(size_t) note] = down;
}

bool AudioEngine::playSurgePreset (const File& file, float gainDb)
{
    fadeOutAndWait();
    if (! rack.loadSurgePreset (file))
        return false;
    pluginGain = Decibels::decibelsToGain (gainDb);
    if (noteMode == Notes::one) // That mode is for a plugin with its own sequencer.
        setNotes (Notes::chord);
    start (Source::plugins);
    return true;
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
    if (slot == PluginRack::instrument)
        pluginGain = 1.0f;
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
    root->setProperty ("notes", noteMode.load() == Notes::chord ? "chord" : noteMode.load() == Notes::one ? "one" : "keys");
    root->setProperty ("space", space.load());
    root->setProperty ("brightness", brightness.load());
    root->setProperty ("movement", movement.load());
    Array<var> held;
    for (int note = 0; note < 128; ++note)
        if ((sounding[(size_t) note / 64].load() >> (note % 64) & 1) != 0)
            held.add (note);
    root->setProperty ("sounding", held);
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
    chords.prepare (rate);
    motion.setBrightness (brightness.load());
    motion.setMovement (movement.load());
    motion.prepare (rate);
    for (auto& channel : mix)
        channel.assign ((size_t) device->getCurrentBufferSizeSamples(), 0.0f);
    reverb.setAmount (space.load());
    reverb.prepare (rate);
    tailIsEmpty = true;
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

bool AudioEngine::playPlugins (bool playing, int numSamples) noexcept
{
    notes.clear();
    const auto add = [this] (std::span<const moodfield::NoteWeaver::Event> events)
    {
        for (const auto& event : events)
            notes.addEvent (event.on ? MidiMessage::noteOn (1, event.note, (uint8) 84) : MidiMessage::noteOff (1, event.note), 0);
    };

    const auto clearing = panicking.load();
    if (playing && ! clearing)
    {
        chords.setMood (mood.load());
        chords.setSpeed (speed.load());
        if (chordWanted.exchange (false))
            chords.nextChord();
        chords.process (numSamples);

        const auto mode = noteMode.load();
        auto pitches = chords.notes();
        if (mode != Notes::chord)
            pitches = { mode == Notes::one ? 38 : -1, -1, -1, -1 }; // 38 is D2.
        add (weaver.update (pitches, (int) (rate / jmax (0.25f, speed.load())), numSamples));

        std::array<bool, 128> down {};
        for (size_t i = 0; i < down.size(); ++i)
            down[i] = keys[i].load();
        add (weaver.setKeys (down));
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

    std::array<uint64, 2> held {};
    for (int note = 0; note < 128; ++note)
        if (weaver.isSounding (note))
            held[(size_t) note / 64] |= (uint64) 1 << (note % 64);
    sounding[0] = held[0];
    sounding[1] = held[1];

    const auto* const* played = rack.process (notes, numSamples);
    if (played == nullptr || numSamples > (int) mix[0].size())
        return false;
    for (size_t c = 0; c < mix.size(); ++c)
        FloatVectorOperations::copyWithMultiply (mix[c].data(), played[c], pluginGain.load(), numSamples);
    return true;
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
    const auto played = playPlugins (wanted && active == Source::plugins, numSamples);
    if (played && active == Source::plugins && (wanted || ! fade.isSilent()))
    {
        motion.setBrightness (brightness.load());
        motion.setMovement (movement.load());
        motion.process (mix[0].data(), mix[1].data(), numSamples);
        reverb.setAmount (space.load());
        reverb.process (mix[0].data(), mix[1].data(), numSamples);
        tailIsEmpty = false;
    }
    else if (! tailIsEmpty)
    {
        motion.reset();
        reverb.reset(); // An old tail must not return with the next sound.
        tailIsEmpty = true;
    }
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
            else if (played)
            {
                left = mix[0][(size_t) i];
                right = mix[1][(size_t) i];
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
            chords.reset();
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
