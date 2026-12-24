#include "MainView.h"
#include "CrashRecord.h"

#include <UiData.h>

using namespace juce;

/** Writes the screen into the data folder and returns its address. As a local file it opens at once. The browser asks
    a server of Microsoft about every https page, also about one that never leaves the computer. */
static String writePage (const File& folder)
{
    folder.createDirectory();
    for (int i = 0; i < UiData::namedResourceListSize; ++i)
    {
        int size = 0;
        const auto* data = UiData::getNamedResource (UiData::namedResourceList[i], size);
        if (! folder.getChildFile (UiData::originalFilenames[i]).replaceWithData (data, (size_t) size))
            Logger::writeToLog ("The screen could not be written: " + String (UiData::originalFilenames[i]));
    }
    return URL (folder.getChildFile ("index.html")).toString (false);
}

/** The browser shows this page and nothing else. */
bool MainView::Browser::pageAboutToLoad (const String& address)
{
    return address == "about:blank" || (address.startsWithIgnoreCase ("file:") && address.endsWith ("/page/index.html"));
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
                   .withEventListener ("command", [this] (var command) { handleCommand (command); }))
{
    addAndMakeVisible (browser);
    session.onProgress = [this] (const String& loading, const String& problem)
    {
        rackError = problem;
        sendRack (loading);
    };
    links.onChange = [this] { sendRackNow(); };
    engine.take.onEnd = [this] { saveTake (true); };
    openSavedDevice();
    readBanks();
    browser.goToURL (writePage (folders.page()));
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

static void forgetSound (Track& track, PluginRack::Slot slot)
{
    track.voice (slot).sound.clear();
    track.voice (slot).soundId.clear();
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
        loadPlugin ((bool) command["master"], trackIndex, slot, command["id"].toString());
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
        if (PluginRack::isInstrument (slot))
            forgetSound (track, slot);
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
    else if (name == "saveMidi")
    {
        const auto file = saveTake (false);
        rackError = file.isEmpty() ? "The MIDI file could not be saved" : "";
        notice = file.isEmpty() ? "" : "Saved " + file;
        sendRackNow();
    }
    else if (name == "nextChord")
        engine.nextChord();
    else if (name == "sound")
        playSound (trackIndex, slot, command["sound"].toString());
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
    else if (name == "testEnd" && (bool) engine.describe()["testMode"])
        CrashRecord::fail (command["how"].toString());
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
    if (name == "state")
        session.screenIsReady();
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
    else if (key == "blend")      track.blend = number (0.0f, 1.0f);
    else if (key == "mute")       track.mute = (bool) value;
    else if (key == "solo")       track.solo = (bool) value;
    else if (key == "notes")      track.setNotes (Track::notesFrom (value.toString()));
    else if (key == "style")      track.setStyle ((int) value);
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

/** A new second instrument must be heard, so the blend moves to the middle. */
static void showSecond (Track& track, PluginRack::Slot slot, bool wasEmpty)
{
    if (slot == PluginRack::instrument2 && wasEmpty && track.blend < 0.01f)
        track.blend = 0.5f;
}

void MainView::playSound (int trackIndex, PluginRack::Slot slot, const String& id)
{
    const auto* found = banks.find (id);
    if (found == nullptr || ! PluginRack::isInstrument (slot))
        return;

    sendRack (found->name);
    Timer::callAfterDelay (50, [safe = SafePointer (this), trackIndex, slot, wanted = *found]
    {
        if (safe == nullptr)
            return;
        auto& track = safe->engine.track (trackIndex);
        String problem;
        const auto wasEmpty = ! track.rack.has (slot);
        if (track.rack.name (slot) != "Surge XT")
            for (const auto& type : safe->library.plugins())
                if (isSurge (type))
                    problem = safe->engine.loadPlugin (track, slot, type);
        if (problem.isEmpty() && ! safe->engine.playSurgePreset (track, slot, safe->banks.folder().getChildFile (wanted.file), wanted.gainDb))
            problem = "The preset did not load";
        safe->rackError = problem.isEmpty() ? String() : wanted.name + ": " + problem;
        auto& voice = track.voice (slot);
        voice.sound = problem.isEmpty() ? wanted.name : String();
        voice.soundId = problem.isEmpty() ? wanted.id : String();
        if (problem.isEmpty())
            showSecond (track, slot, wasEmpty);
        Logger::writeToLog ("Sound " + wanted.name + ": " + (problem.isEmpty() ? "ok, gain " + String (Decibels::gainToDecibels (voice.gain.load()), 1) + " dB" : problem));
        safe->sendRack();
    });
}

void MainView::loadPlugin (bool onMaster, int trackIndex, PluginRack::Slot slot, const String& id)
{
    for (const auto& type : library.plugins())
    {
        if (type.createIdentifierString() != id || type.isInstrument != PluginRack::isInstrument (slot) || (onMaster && type.isInstrument))
            continue;

        // A large plugin blocks this thread for a moment. Show its name first.
        sendRack (type.name);
        Timer::callAfterDelay (100, [safe = SafePointer (this), onMaster, trackIndex, slot, type]
        {
            if (safe == nullptr)
                return;
            auto& track = safe->engine.track (trackIndex);
            const auto wasEmpty = ! track.rack.has (slot);
            const auto problem = onMaster ? safe->engine.loadMasterPlugin (slot, type) : safe->engine.loadPlugin (track, slot, type);
            safe->rackError = problem.isEmpty() ? String() : type.name + ": " + problem;
            if (type.isInstrument && problem.isEmpty())
            {
                forgetSound (track, slot);
                showSecond (track, slot, wasEmpty);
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
        Array<var> sounds, soundIds;
        for (const auto& voice : track.voices)
        {
            sounds.add (voice.sound);
            soundIds.add (voice.soundId);
        }
        item->setProperty ("sounds", sounds);
        item->setProperty ("soundIds", soundIds);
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
    state->setProperty ("notice", notice);
    browser.emitEventIfBrowserIsVisible ("rack", var (state));
}

void MainView::sendState()
{
    sendRackNow();
    sendSchemes();
    auto state = engine.describe();
    state.getDynamicObject()->setProperty ("modes", Track::describeModes());
    state.getDynamicObject()->setProperty ("error", error);
    browser.emitEventIfBrowserIsVisible ("state", state);
    browser.emitEventIfBrowserIsVisible ("banks", banks.describe());
    browser.emitEventIfBrowserIsVisible ("controls", controls.takeChanges (true));
    browser.emitEventIfBrowserIsVisible ("midi", midi.takeChanges (true));
    browser.emitEventIfBrowserIsVisible ("plugins", library.takeChanges (true));
}

/** The player can add colours in a file of the data folder. A change shows at once. */
void MainView::sendSchemes()
{
    const auto file = folders.schemesFile();
    schemesTime = file.getLastModificationTime();
    var own = Array<var>();
    if (file.existsAsFile())
        if (const auto problem = JSON::parse (file.loadFileAsString(), own); problem.failed())
            Logger::writeToLog ("The colour file has a mistake: " + problem.getErrorMessage());
    browser.emitEventIfBrowserIsVisible ("schemes", own);
}

static constexpr int mostAutomaticTakes = 20;

/** Writes what the tracks played. The app also keeps the last takes by itself. Returns the name of the file. */
String MainView::saveTake (bool automatic)
{
    if (! engine.take.hasNotes() || (automatic && engine.take.seconds() < 30.0))
        return {};
    StringArray names, moods { "Luminous", "Open", "Suspended", "Shadow", "Veiled" };
    for (int i = 0; i < AudioEngine::numTracks; ++i)
    {
        auto& track = engine.track (i);
        StringArray playing;
        for (const auto slot : { PluginRack::instrument, PluginRack::instrument2 })
            playing.add (track.voice (slot).sound.isNotEmpty() ? track.voice (slot).sound : track.rack.name (slot));
        playing.removeEmptyStrings();
        const auto sound = playing.joinIntoString (" and ");
        names.add ("Track " + String (i + 1) + " " + Track::modeOf (track.notes).text + (sound.isEmpty() ? "" : ", " + sound));
    }
    const auto title = File::createLegalFileName (session.current().isEmpty() ? String ("Moodfield") : session.current());
    const auto name = title.substring (0, 80) + Time::getCurrentTime().formatted (" %Y-%m-%d %H.%M.%S.mid");
    const auto folder = automatic ? folders.recordings().getChildFile ("auto") : folders.recordings();
    const auto ok = engine.take.write (folder.getChildFile (name), names, moods);
    Logger::writeToLog (ok ? "MIDI take saved" : "The MIDI take could not be saved");

    if (automatic) // Only the app writes in this folder.
    {
        auto old = folder.findChildFiles (File::findFiles, false, "*.mid");
        std::sort (old.begin(), old.end(), [] (const File& a, const File& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
        for (int i = mostAutomaticTakes; i < old.size(); ++i)
            old[i].deleteFile();
    }
    return ok ? folders.data.getFileName() + "/recordings/" + (automatic ? "auto/" : "") + name : String();
}

MainView::~MainView()
{
    if (engine.tracksPlay())
        saveTake (true);
    engine.take.onEnd = nullptr;
    session.onProgress = nullptr;
    links.onChange = nullptr;
}

void MainView::timerCallback()
{
    if (++ticks % 20 == 0)
        browser.emitEventIfBrowserIsVisible ("costs", engine.costs());
    if (ticks % 20 == 0 && folders.schemesFile().getLastModificationTime() != schemesTime)
        sendSchemes();
    const auto meters = engine.meters();
    const bool playing = meters["playing"];
    if (playing != wasPlaying)
        Logger::writeToLog (playing ? "Sound started: " + meters["source"].toString() : "Sound stopped: " + engine.summary());
    wasPlaying = playing;
    browser.emitEventIfBrowserIsVisible ("meters", meters);
    if (const auto changes = midi.takeChanges(); ! changes.isVoid())
        browser.emitEventIfBrowserIsVisible ("midi", changes);
    if (const auto moved = controls.takeMoved(); ! moved.isVoid())
        browser.emitEventIfBrowserIsVisible ("moved", moved);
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
