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

AudioEngine::AudioEngine (bool isTest, bool useSeveralCores)
    : workers (useSeveralCores ? jmin (numTracks, SystemStats::getNumPhysicalCpus()) - 1 : 0, [this] (int i) { tracks[(size_t) i].render (*blockNow); }),
      testMode (isTest)
{
    masterEffects.setPlayHead (&playHead);
    for (auto& t : tracks)
        t.rack.setPlayHead (&playHead);

    // An empty session is ready for a small band.
    tracks[0].notes = Track::Notes::chord;
    tracks[1].notes = Track::Notes::bass;
    tracks[2].notes = Track::Notes::melody;
    tracks[3].notes = Track::Notes::keys;
    tracks[1].length = 1.0f; // The bass holds.

    manager.getAvailableDeviceTypes(); // Scans the names. It does not open a device.
    manager.addAudioCallback (this);
}

AudioEngine::~AudioEngine()
{
    fadeOutAndWait();
    manager.removeAudioCallback (this);
    manager.closeAudioDevice();
}

Optional<AudioPlayHead::PositionInfo> AudioEngine::PlayHead::getPosition() const
{
    PositionInfo info;
    const auto bpm = tempo.load(), place = beats.load();
    const auto seconds = place * 60.0 / bpm;
    info.setBpm (bpm);
    info.setTimeSignature (TimeSignature { 4, 4 });
    info.setPpqPosition (place);
    info.setPpqPositionOfLastBarStart (4.0 * std::floor (place / 4.0));
    info.setTimeInSeconds (seconds);
    info.setTimeInSamples ((int64) (seconds * rate.load()));
    info.setIsPlaying (playing);
    return info;
}

/** The take gets the values that a hand moved, as controllers of a MIDI file. */
void AudioEngine::recordControls()
{
    take.collect();
    for (int i = 0; i < numTracks; ++i)
    {
        auto& t = tracks[(size_t) i];
        take.addControl (i, 7, (t.levelDb + 60.0f) / 66.0f);
        take.addControl (i, 10, (t.pan + 1.0f) / 2.0f);
        take.addControl (i, 1, t.movement);
        take.addControl (i, 74, t.brightness);
        take.addControl (i, 91, t.space);
        take.addControl (i, 20, t.density);
        take.addControl (i, 21, t.length);
        take.addControl (i, 22, t.blend);
    }
    take.addTempo (100.0 * moodfield::StepClock::paceOf (speed));
    take.addMood (mood);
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

bool AudioEngine::hasInstrument() const
{
    return std::any_of (tracks.begin(), tracks.end(), [] (const Track& t) { return t.rack.has (PluginRack::instrument) || t.rack.has (PluginRack::instrument2); });
}

void AudioEngine::start (Source newSource)
{
    onlyKeys = false;
    startSource (newSource);
}

void AudioEngine::startSource (Source newSource)
{
    // The old sound must fade out before the source can change.
    if (newSource == Source::plugins && ! hasInstrument())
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
    for (auto& t : tracks)
        t.releaseKeys();
}

void AudioEngine::setKey (int trackIndex, int note, bool down)
{
    auto& t = track (trackIndex);
    if (! isPositiveAndBelow (note, (int) t.keys.size()))
        return;
    if (down && ! wantSound)
    {
        onlyKeys = true;
        startSource (Source::plugins);
        if (! wantSound)
            return;
    }
    t.keys[(size_t) note] = down;
}

static constexpr float soundLevelDb = -20.0f; // Every measured sound gets this level.

bool AudioEngine::playSurgePreset (Track& t, PluginRack::Slot slot, const File& file, std::optional<float> gainDb)
{
    if (wantSound && source != Source::plugins)
        fadeOutAndWait();
    auto loudness = -100.0f;
    if (! t.whileSilent (running, [&]
        {
            const auto loaded = t.rack.loadSurgePreset (slot, file, gainDb ? nullptr : &loudness);
            if (loaded)
                t.voice (slot).gain = Decibels::decibelsToGain (gainDb.value_or (jlimit (-24.0f, 6.0f, soundLevelDb - loudness)));
            return loaded;
        }))
        return false;
    if (t.notes == Track::Notes::one) // That mode is for a plugin with its own sequencer.
        t.notes = Track::Notes::chord;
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
    for (auto& t : tracks)
        t.rack.restart();
    masterEffects.restart();
}

String AudioEngine::loadPlugin (Track& t, PluginRack::Slot slot, const PluginDescription& description, const MemoryBlock& state)
{
    const auto error = t.whileSilent (running, [&] { return t.rack.load (slot, description, state); });
    if (error.isEmpty())
    {
        t.missing[(size_t) slot] = var();
        if (PluginRack::isInstrument (slot))
            t.voice (slot).gain = 1.0f;
    }
    Logger::writeToLog ("Load " + description.name + " on track " + String (&t - tracks.data() + 1) + ": " + (error.isEmpty() ? "ok" : error));
    return error;
}

void AudioEngine::removePlugin (Track& t, PluginRack::Slot slot)
{
    t.missing[(size_t) slot] = var();
    t.whileSilent (running, [&] { t.rack.remove (slot); return true; });
}

/** The mix fades out for a moment, so a change of an effect does not click. */
void AudioEngine::closeMaster()
{
    masterOpen = false;
    for (int i = 0; i < 40 && running && ! masterClosed; ++i)
        Thread::sleep (5);
}

String AudioEngine::loadMasterPlugin (PluginRack::Slot slot, const PluginDescription& description, const MemoryBlock& state)
{
    const auto error = masterEffects.load (slot, description, state, [this] { closeMaster(); });
    masterOpen = true;
    if (error.isEmpty())
        masterMissing[(size_t) slot] = var();
    Logger::writeToLog ("Load " + description.name + " on the master: " + (error.isEmpty() ? "ok" : error));
    return error;
}

void AudioEngine::removeMasterPlugin (PluginRack::Slot slot)
{
    masterMissing[(size_t) slot] = var();
    if (! masterEffects.has (slot))
        return;
    closeMaster();
    masterEffects.remove (slot);
    masterOpen = true;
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

/** Writes one line when the sound had a gap: what was slow in the last moment. */
void AudioEngine::logDropouts()
{
    const auto block = slowestBlockMs.exchange (0.0), gap = recentGapMs.exchange (0.0);
    String plugins;
    const auto add = [&plugins] (PluginRack& rack, const String& place)
    {
        for (int slot = 0; slot < PluginRack::numSlots; ++slot)
            if (const auto ms = rack.takeSlowestMs ((PluginRack::Slot) slot); ms >= 0.5)
                plugins << ", " << place << " " << rack.name ((PluginRack::Slot) slot) << " " << String (ms, 1);
    };
    for (int i = 0; i < numTracks; ++i)
        add (tracks[(size_t) i].rack, "track " + String (i + 1));
    add (masterEffects, "master");

    const auto now = dropouts();
    if (now > dropoutsLogged)
        Logger::writeToLog (Time::getCurrentTime().formatted ("%H:%M:%S") + " dropout " + String (now) + ": slowest block " + String (block, 1) + " of "
                            + String (budgetMs.load(), 1) + " ms, gap " + String (gap, 1) + plugins);
    dropoutsLogged = now;
}

var AudioEngine::meters()
{
    logDropouts();
    recordControls();
    auto* root = new DynamicObject();
    root->setProperty ("running", running.load());
    root->setProperty ("playing", wantSound.load());
    root->setProperty ("source", source.load() == Source::drone ? "drone" : source.load() == Source::tone ? "tone" : "plugins");
    root->setProperty ("mood", mood.load());
    root->setProperty ("onlyKeys", onlyKeys.load());

    Array<var> list;
    for (auto& t : tracks)
    {
        auto* item = new DynamicObject();
        item->setProperty ("notes", Track::nameOf (t.notes));
        item->setProperty ("style", t.style.load());
        item->setProperty ("mute", t.mute.load());
        item->setProperty ("solo", t.solo.load());
        item->setProperty ("level", t.levelDb.load());
        item->setProperty ("pan", t.pan.load());
        item->setProperty ("space", t.space.load());
        item->setProperty ("movement", t.movement.load());
        item->setProperty ("brightness", t.brightness.load());
        item->setProperty ("density", t.density.load());
        item->setProperty ("length", t.length.load());
        item->setProperty ("blend", t.blend.load());
        item->setProperty ("peakDb", Decibels::gainToDecibels (t.peak.exchange (0.0f), -100.0f));
        Array<var> stages; // After each plugin, before the fader. An overload can hide here.
        for (int slot = 0; slot < PluginRack::numSlots; ++slot)
            stages.add (Decibels::gainToDecibels (t.rack.takePeak ((PluginRack::Slot) slot), -100.0f));
        item->setProperty ("stagesDb", stages);
        Array<var> held;
        for (int note = 0; note < 128; ++note)
            if ((t.sounding[(size_t) note / 64].load() >> (note % 64) & 1) != 0)
                held.add (note);
        item->setProperty ("sounding", held);
        list.add (var (item));
    }
    root->setProperty ("tracks", list);
    root->setProperty ("muted", muted.load());
    root->setProperty ("speed", speed.load());
    root->setProperty ("tempo", getTempo());
    root->setProperty ("takeSeconds", take.seconds());
    root->setProperty ("volumeDb", volumeDb.load());
    const auto peakDb = Decibels::gainToDecibels (peak.exchange (0.0f), -100.0f);
    root->setProperty ("peakDb", peakDb);

    Array<var> mixDb;
    for (auto& side : mixPeak)
        mixDb.add (Decibels::gainToDecibels (side.exchange (0.0f), -100.0f));
    root->setProperty ("mixDb", mixDb);
    root->setProperty ("limitDb", Decibels::gainToDecibels (limiterGain.exchange (1.0f), -100.0f));

    // After the last key and its tail, the sound stops by itself.
    const auto quiet = onlyKeys && wantSound && peakDb < -70.0f && std::none_of (tracks.begin(), tracks.end(), [] (const Track& t) { return t.hasKeys(); });
    quietReadings = quiet ? quietReadings + 1 : 0;
    if (quietReadings > 60)
        stop();
    root->setProperty ("load", manager.getCpuUsage() * 100.0);
    root->setProperty ("dropouts", dropouts());
    root->setProperty ("seconds", seconds());
    return var (root);
}

var AudioEngine::costs()
{
    const auto now = ProcessCost::secondsNow(), cpu = ProcessCost::cpuSeconds(), passed = costsAt > 0.0 ? now - costsAt : 0.0;
    auto* root = new DynamicObject();
    root->setProperty ("budgetMs", budgetMs.load());
    root->setProperty ("worstBlockMs", worstBlockMs.exchange (0.0));
    root->setProperty ("cores", passed > 0.0 ? (cpu - cpuBefore) / passed : 0.0);
    root->setProperty ("allCores", ProcessCost::numThreadsOfCpu());
    root->setProperty ("memoryMb", ProcessCost::memoryMb());
    costsAt = now;
    cpuBefore = cpu;

    const auto describeRack = [passed] (PluginRack& rack)
    {
        Array<var> list;
        for (int slot = 0; slot < PluginRack::numSlots; ++slot)
        {
            const auto cost = rack.takeCost ((PluginRack::Slot) slot, passed);
            auto* item = new DynamicObject();
            item->setProperty ("meanMs", cost.meanMs);
            item->setProperty ("worstMs", cost.worstMs);
            item->setProperty ("cores", cost.cores);
            item->setProperty ("memoryMb", cost.memoryMb);
            list.add (var (item));
        }
        return list;
    };
    Array<var> list;
    for (auto& t : tracks)
        list.add (describeRack (t.rack));
    root->setProperty ("tracks", list);
    root->setProperty ("master", describeRack (masterEffects));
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
    const auto blockSize = device->getCurrentBufferSizeSamples();
    chords.prepare (rate);
    clock.prepare (rate);
    playHead.rate = rate;
    for (auto& channel : mix)
        channel.assign ((size_t) blockSize, 0.0f);
    masterEffects.prepare (rate, blockSize);
    toneIsClear = true;
    for (size_t i = 0; i < tracks.size(); ++i)
        tracks[i].prepare (rate, blockSize, (int) i);
    safety.setBoostDb (volumeDb.load());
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
    for (auto& t : tracks)
        t.rack.deviceStopped();
    masterEffects.deviceStopped();
    silent = true;
    peak = 0.0f;
    if (wantSound.exchange (false))
        stoppedAt = Time::getMillisecondCounter();
}

void AudioEngine::audioDeviceError (const String& message)
{
    MessageManager::callAsync ([message] { Logger::writeToLog ("Audio device error: " + message); });
}

void AudioEngine::playTracks (bool playing, int numSamples) noexcept
{
    const auto clearing = panicking.load();
    const auto runs = playing && ! clearing;
    playHead.playing = runs;
    if (runs)
        clock.process (speed.load(), numSamples);
    take.beginBlock (runs, runs && ! onlyKeys, clock.steps(), numSamples / rate * moodfield::StepClock::paceOf (speed.load()) / moodfield::StepClock::stepSeconds, numSamples);
    if (runs)
    {
        playHead.tempo = clock.tempo();
        playHead.beats = clock.beats();
        chords.setMood (mood.load());
        chords.setSpeed (speed.load());
        if (chordWanted.exchange (false))
            chords.nextChord();
        chords.process (numSamples);
        const auto leader = std::find_if (tracks.begin(), tracks.end(), [] (const Track& t) { return t.leads(); });
        const auto lead = leader != tracks.end() ? leader->lead() : moodfield::Lead();
        for (auto& t : tracks)
        {
            std::array<int, numTracks * Track::notesForOthers> others {};
            others.fill (-1);
            auto end = others.begin();
            for (const auto& other : tracks)
                if (&other != &t)
                {
                    const auto theirs = other.partNotes();
                    end = std::copy (theirs.begin(), theirs.end(), end);
                }
            t.playParts (chords, clock, others, lead, speed.load(), numSamples);
        }
    }

    for (auto& channel : mix)
        FloatVectorOperations::clear (channel.data(), numSamples);

    const auto anySolo = std::any_of (tracks.begin(), tracks.end(), [] (const Track& t) { return t.solo.load(); });
    const Track::Block block { chords, clock, take, playing, ! onlyKeys, clearing, clearing && ! panicSent, anySolo, rate, speed.load(), numSamples };
    for (auto& t : tracks)
        t.collectNotes (block);
    blockNow = &block;
    workers.run (numTracks);
    for (auto& t : tracks)
        t.addTo ({ mix[0].data(), mix[1].data() }, numSamples);
    panicSent = clearing;

    masterEffects.processEffects (mix[0].data(), mix[1].data(), numSamples);
    const auto wanted = masterOpen.load();
    const auto step = (float) (1.0 / (rate * 0.03)) * (wanted ? 1.0f : -1.0f);
    if (! wanted || masterGate < 1.0f)
        for (int i = 0; i < numSamples; ++i)
        {
            masterGate = jlimit (0.0f, 1.0f, masterGate + step);
            mix[0][(size_t) i] *= masterGate;
            mix[1][(size_t) i] *= masterGate;
        }
    masterClosed = ! wanted && masterGate <= 0.0f;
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
        recentGapMs = jmax (recentGapMs.load(), gap);
        if (gap > 2000.0 * numSamples / rate + 5.0)
            ++lateCallbacks;
    }
    lastCallback = now;

    fade.setOpen (wanted);
    const auto active = source.load();
    drone.setMood (mood.load());
    drone.setSpeed (speed.load());
    const auto fits = numSamples <= (int) mix[0].size();
    if (fits)
        playTracks (wanted && active == Source::plugins, numSamples);
    if (fits && active == Source::plugins && (wanted || ! fade.isSilent()))
    {
        toneIsClear = false;
    }
    else if (! toneIsClear)
    {
        for (auto& t : tracks)
            t.resetTone();
        toneIsClear = true;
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
            else if (fits)
            {
                left = mix[0][(size_t) i];
                right = mix[1][(size_t) i];
            }
        }
        for (int c = 0; c < numOutputs; ++c)
            outputs[c][i] = c == 0 ? left * gain : c == 1 ? right * gain : 0.0f;
    }

    safety.setBoostDb (volumeDb.load());
    safety.process (outputs, numOutputs, numSamples);
    for (size_t c = 0; c < mixPeak.size(); ++c)
        mixPeak[c] = jmax (mixPeak[c].load(), safety.inputPeak (c));
    limiterGain = jmin (limiterGain.load(), safety.lowestGain());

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
            clock.reset();
            for (auto& t : tracks)
                t.resetParts();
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

    budgetMs = 1000.0 * numSamples / rate;
    const auto blockMs = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - now) * 1000.0;
    slowestBlockMs = jmax (slowestBlockMs.load(), blockMs);
    worstBlockMs = jmax (worstBlockMs.load(), blockMs);
}
