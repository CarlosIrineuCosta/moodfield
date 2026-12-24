#include "MainView.h"

#include <UiData.h>

using namespace juce;

static String mimeType (const String& name)
{
    if (name.endsWith (".html"))  return "text/html";
    if (name.endsWith (".js"))    return "text/javascript";
    if (name.endsWith (".css"))   return "text/css";
    if (name.endsWith (".woff2")) return "font/woff2";
    if (name.endsWith (".svg"))   return "image/svg+xml";
    return "application/octet-stream";
}

static std::optional<WebBrowserComponent::Resource> findResource (const String& url)
{
    const auto path = url.upToFirstOccurrenceOf ("?", false, false);
    const auto name = path == "/" ? String ("index.html") : path.fromLastOccurrenceOf ("/", false, false);

    for (int i = 0; i < UiData::namedResourceListSize; ++i)
    {
        if (name == UiData::originalFilenames[i])
        {
            int size = 0;
            const auto* data = reinterpret_cast<const std::byte*> (UiData::getNamedResource (UiData::namedResourceList[i], size));
            return WebBrowserComponent::Resource { { data, data + size }, mimeType (name) };
        }
    }
    return {};
}

MainView::MainView (AudioEngine& e, MidiMonitor& m, PluginLibrary& l, SessionStore& s, ControlSurface& c, SpaceLinks& k, const AppFolders& f)
    : engine (e),
      midi (m),
      library (l),
      session (s),
      controls (c),
      links (k),
      folders (f),
      browser (WebBrowserComponent::Options()
                   .withBackend (WebBrowserComponent::Options::Backend::webview2)
                   .withWinWebView2Options (WebBrowserComponent::Options::WinWebView2()
                                                .withUserDataFolder (f.webView())
                                                .withBackgroundColour (Colour (0xff0b0d12)))
                   .withNativeIntegrationEnabled()
                   .withResourceProvider ([] (const String& url) { return findResource (url); })
                   .withEventListener ("command", [this] (var command) { handleCommand (command); }))
{
    addAndMakeVisible (browser);
    session.onProgress = [this] (const String& loading, const String& problem)
    {
        rackError = problem;
        sendRack (loading);
    };
    links.onChange = [this] { sendRackNow(); };
    openSavedDevice();
    readBanks();
    browser.goToURL (WebBrowserComponent::getResourceProviderRoot());
    startTimerHz (20);
}

void MainView::openSavedDevice()
{
    const auto env = folders.loadEnv();
    const auto rate = env.getInt ("MOODFIELD_SAMPLE_RATE", 48000);
    const auto buffer = env.getInt ("MOODFIELD_BUFFER_SIZE", 512);

    if (const auto wanted = String (env.get ("MOODFIELD_AUDIO_DEVICE")); wanted.isNotEmpty())
    {
        const auto [type, device] = engine.findDevice (wanted);
        if (device.isNotEmpty())
            openDevice (type, device, rate, buffer);
        else
            error = "The device in .env is not available: " + wanted;
        return;
    }

    const auto saved = JSON::parse (folders.settingsFile());
    const auto name = saved["device"].toString();
    if (name.isNotEmpty() && engine.findDevice (name).second.isNotEmpty())
        openDevice (saved["type"].toString(), name, (double) saved["rate"], (int) saved["buffer"]);
}

void MainView::openDevice (const String& type, const String& device, double rate, int buffer)
{
    error = engine.open (type, device, rate > 0.0 ? rate : 48000.0, buffer > 0 ? buffer : 512);
    const auto state = engine.describe();
    Logger::writeToLog ("Open " + type + " / " + device + ": "
                        + (error.isEmpty() ? state["rate"].toString() + " Hz, " + state["buffer"].toString() + " samples, "
                                               + state["bits"].toString() + " bit"
                                           : error));
    if (error.isEmpty())
    {
        auto* saved = new DynamicObject();
        for (const auto* key : { "type", "device", "rate", "buffer" })
            saved->setProperty (key, state[key]);
        folders.settingsFile().replaceWithText (JSON::toString (var (saved)));
    }
}

void MainView::handleCommand (const var& command)
{
    const auto name = command["name"].toString();

    const auto source = command["source"].toString();
    const auto slot = (PluginRack::Slot) jlimit (0, PluginRack::numSlots - 1, (int) command["slot"]);
    const auto trackIndex = (int) command["track"];
    auto& track = engine.track (trackIndex);

    // A session replaces every plugin, so wait until it is complete.
    if (session.isLoading() && StringArray { "loadPlugin", "removePlugin", "sound", "openPlugin" }.contains (name))
        return;

    if (name == "start")
        engine.start (source == "plugins" ? AudioEngine::Source::plugins
                      : source == "drone" ? AudioEngine::Source::drone : AudioEngine::Source::tone);
    else if (name == "loadPlugin")
        loadPlugin (command["place"].toString(), trackIndex, command["id"].toString());
    else if (name == "removePlugin" && (bool) command["master"])
    {
        engine.removeMasterPlugin (slot);
        sendRack();
    }
    else if (name == "openPlugin" && (bool) command["master"])
        engine.masterRack().openWindow (slot, getTopLevelComponent()->getPosition().translated (60 + 60 * slot, 80 + 60 * slot));
    else if (name == "learnSpace")
        links.learn (trackIndex);
    else if (name == "selectTrack")
        engine.keyboardTrack = jlimit (0, AudioEngine::numTracks - 1, trackIndex);
    else if (name == "removePlugin")
    {
        engine.removePlugin (track, slot);
        if (slot == PluginRack::instrument)
        {
            track.sound.clear();
            track.soundId.clear();
        }
        sendRack();
    }
    else if (name == "openPlugin")
        track.rack.openWindow (slot, getTopLevelComponent()->getPosition().translated (60 + 60 * slot + 20 * trackIndex, 80 + 60 * slot + 20 * trackIndex));
    else if (name == "stop")
        engine.stop();
    else if (name == "mute")
        engine.setMuted ((bool) command["value"]);
    else if (name == "track")
        setTrack (track, command["key"].toString(), command["value"]);
    else if (name == "key")
        engine.setKey (trackIndex, (int) command["note"], (bool) command["down"]);
    else if (name == "saveSession" || name == "openSession")
    {
        const auto wanted = command["session"].toString();
        rackError = name == "saveSession" ? session.save (wanted) : session.open (wanted);
        sendRack (loadingNow);
    }
    else if (name == "nextChord")
        engine.nextChord();
    else if (name == "sound")
        playSound (trackIndex, command["sound"].toString());
    else if (name == "learn")
        controls.learn ((int) command["control"], (bool) command["all"]);
    else if (name == "skipLearn")
        controls.skip();
    else if (name == "stopLearn")
        controls.stopLearning();
    else if (name == "forgetControl")
        controls.forget ((int) command["control"]);
    else if (name == "testMidi" && (bool) engine.describe()["testMode"])
        midi.inject (ControlSurface::testPort, MidiMessage::controllerEvent (2, jlimit (0, 127, (int) command["number"]), jlimit (0, 127, (int) command["value"])));
    else if (name == "speed")
        engine.setSpeed ((float) (double) command["value"]);
    else if (name == "panic")
        engine.panic();
    else if (name == "volume")
        engine.setVolumeDb ((float) (double) command["db"]);
    else if (name == "mood")
        engine.setMood ((int) command["index"]);
    else if (name == "scanPlugins")
        library.scan();
    else if (name == "cancelScan")
        library.cancel();
    else if (name == "retryPlugin")
        library.retry (command["file"].toString());
    else if (name == "rescan")
    {
        engine.rescan();
        midi.rescan();
    }
    else if (name == "open")
        openDevice (command["type"].toString(), command["device"].toString(), (double) command["rate"], (int) command["buffer"]);

    // The state message lists all devices. Frequent commands do not need it.
    if (name == "state" || name == "open" || name == "rescan")
        sendState();
}

void MainView::setTrack (Track& track, const String& key, const var& value)
{
    const auto number = [&value] (float low, float high) { return jlimit (low, high, (float) (double) value); };
    if (key == "level")           track.levelDb = number (-60.0f, 6.0f);
    else if (key == "pan")        track.pan = number (-1.0f, 1.0f);
    else if (key == "space")      track.space = number (0.0f, 1.0f);
    else if (key == "movement")   track.movement = number (0.0f, 1.0f);
    else if (key == "brightness") track.brightness = number (0.0f, 1.0f);
    else if (key == "density")    track.density = number (0.0f, 1.0f);
    else if (key == "length")     track.length = number (0.0f, 1.0f);
    else if (key == "mute")       track.mute = (bool) value;
    else if (key == "solo")       track.solo = (bool) value;
    else if (key == "notes")      track.notes = Track::notesFrom (value.toString());
}

static bool isSurge (const PluginDescription& type) { return type.name == "Surge XT" && type.isInstrument; }

File MainView::surgeData() const
{
    for (const auto& type : library.plugins())
        if (isSurge (type))
            for (auto folder = File (type.fileOrIdentifier); folder.getParentDirectory() != folder; folder = folder.getParentDirectory())
                if (const auto data = folder.getSiblingFile ("SurgeXTData"); data.isDirectory())
                    return data;
    return {};
}

void MainView::readBanks()
{
    banks.read (surgeData());
}

void MainView::playSound (int trackIndex, const String& id)
{
    const auto* found = banks.find (id);
    if (found == nullptr)
        return;

    sendRack (found->name);
    Timer::callAfterDelay (50, [safe = SafePointer (this), trackIndex, wanted = *found]
    {
        if (safe == nullptr)
            return;
        auto& track = safe->engine.track (trackIndex);
        String problem;
        if (track.rack.name (PluginRack::instrument) != "Surge XT")
            for (const auto& type : safe->library.plugins())
                if (isSurge (type))
                    problem = safe->engine.loadPlugin (track, PluginRack::instrument, type);
        if (problem.isEmpty() && ! safe->engine.playSurgePreset (track, safe->banks.folder().getChildFile (wanted.file), wanted.gainDb))
            problem = "The preset did not load";
        safe->rackError = problem.isEmpty() ? String() : wanted.name + ": " + problem;
        track.sound = problem.isEmpty() ? wanted.name : String();
        track.soundId = problem.isEmpty() ? wanted.id : String();
        Logger::writeToLog ("Sound " + wanted.name + ": " + (problem.isEmpty() ? "ok, gain " + String (Decibels::gainToDecibels (track.soundGain.load()), 1) + " dB" : problem));
        safe->sendRack();
    });
}

/** The place is "track", "reverb" or "master". On a track, a reverb goes to the reverb slot by itself. */
static std::optional<PluginRack::Slot> findSlot (const PluginRack& rack, const String& place, const PluginDescription& type)
{
    if (place == "reverb")
        return PluginRack::reverb;
    if (type.isInstrument)
        return PluginRack::instrument;
    if (place != "master" && type.category.contains ("Reverb") && ! rack.has (PluginRack::reverb))
        return PluginRack::reverb;
    for (auto slot : { PluginRack::effect1, PluginRack::effect2, PluginRack::effect3 })
        if (! rack.has (slot) && (place == "master" || slot != PluginRack::reverb))
            return slot;
    return {};
}

void MainView::loadPlugin (const String& place, int trackIndex, const String& id)
{
    for (const auto& type : library.plugins())
    {
        if (type.createIdentifierString() != id)
            continue;

        // A large plugin blocks this thread for a moment. Show its name first.
        sendRack (type.name);
        Timer::callAfterDelay (100, [safe = SafePointer (this), place, trackIndex, type]
        {
            if (safe == nullptr)
                return;
            auto& track = safe->engine.track (trackIndex);
            const auto onMaster = place == "master";
            const auto slot = findSlot (onMaster ? safe->engine.masterRack() : track.rack, place, type);
            const auto problem = type.isInstrument && place != "track" ? String ("An instrument needs a track")
                                 : ! slot ? String ("The effect slots are full. Remove one first")
                                 : onMaster ? safe->engine.loadMasterPlugin (*slot, type)
                                            : safe->engine.loadPlugin (track, *slot, type);
            safe->rackError = problem.isEmpty() ? String() : type.name + ": " + problem;
            if (type.isInstrument && problem.isEmpty())
            {
                track.sound.clear();
                track.soundId.clear();
            }
            safe->sendRack();
        });
        return;
    }
}

void MainView::sendRack (const String& loading)
{
    loadingNow = loading;
    sendRackNow();
}

void MainView::sendRackNow()
{
    Array<var> list;
    for (int i = 0; i < AudioEngine::numTracks; ++i)
    {
        auto& track = engine.track (i);
        auto* item = new DynamicObject();
        item->setProperty ("sound", track.sound);
        item->setProperty ("soundId", track.soundId);
        Array<var> slots, missing;
        for (int slot = 0; slot < PluginRack::numSlots; ++slot)
        {
            slots.add (track.rack.name ((PluginRack::Slot) slot));
            missing.add (track.missing[(size_t) slot]["name"].toString());
        }
        item->setProperty ("slots", slots);
        item->setProperty ("missing", missing);
        item->setProperty ("spaceLink", links.nameOf (i));
        item->setProperty ("learningSpace", links.isLearning (i));
        list.add (var (item));
    }

    auto* state = new DynamicObject();
    state->setProperty ("tracks", list);
    Array<var> masterSlots, masterMissing;
    for (int slot = 0; slot < PluginRack::numSlots; ++slot)
    {
        masterSlots.add (engine.masterRack().name ((PluginRack::Slot) slot));
        masterMissing.add (engine.masterMissing[(size_t) slot]["name"].toString());
    }
    state->setProperty ("master", masterSlots);
    state->setProperty ("masterMissing", masterMissing);
    state->setProperty ("loading", loadingNow);
    state->setProperty ("session", session.current());
    Array<var> names;
    for (const auto& name : session.names())
        names.add (name);
    state->setProperty ("sessions", names);
    state->setProperty ("error", rackError);
    browser.emitEventIfBrowserIsVisible ("rack", var (state));
}

void MainView::sendState()
{
    sendRackNow();
    auto state = engine.describe();
    state.getDynamicObject()->setProperty ("error", error);
    browser.emitEventIfBrowserIsVisible ("state", state);
    browser.emitEventIfBrowserIsVisible ("banks", banks.describe());
    browser.emitEventIfBrowserIsVisible ("controls", controls.takeChanges (true));
    browser.emitEventIfBrowserIsVisible ("midi", midi.takeChanges (true));
    browser.emitEventIfBrowserIsVisible ("plugins", library.takeChanges (true));
}

void MainView::timerCallback()
{
    const auto meters = engine.meters();
    const bool playing = meters["playing"];
    if (playing != wasPlaying)
        Logger::writeToLog (playing ? "Sound started: " + meters["source"].toString() : "Sound stopped: " + engine.summary());
    wasPlaying = playing;
    browser.emitEventIfBrowserIsVisible ("meters", meters);
    if (const auto changes = midi.takeChanges(); ! changes.isVoid())
        browser.emitEventIfBrowserIsVisible ("midi", changes);
    if (const auto changes = controls.takeChanges(); ! changes.isVoid())
        browser.emitEventIfBrowserIsVisible ("controls", changes);
    if (const auto changes = library.takeChanges(); ! changes.isVoid())
    {
        browser.emitEventIfBrowserIsVisible ("plugins", changes);
        if (changes.hasProperty ("plugins") && surgeData() != banks.folder())
        {
            readBanks(); // A scan can find the synth for the sounds.
            browser.emitEventIfBrowserIsVisible ("banks", banks.describe());
        }
    }
}
