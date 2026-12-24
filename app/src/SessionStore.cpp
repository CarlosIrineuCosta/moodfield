#include "SessionStore.h"
#include "CrashRecord.h"

using namespace juce;

static constexpr int version = 1;

SessionStore::SessionStore (AudioEngine& e, PluginLibrary& l, const AppFolders& f)
    : engine (e), library (l), folders (f)
{
    startTimer (60000);
}

using Missing = std::array<var, PluginRack::numSlots>;

static var describeSlot (const PluginRack& rack, const Missing& missing, PluginRack::Slot slot)
{
    if (! rack.has (slot))
        return missing[(size_t) slot]; // Keep a plugin that is not installed at the moment.

    auto* item = new DynamicObject();
    const auto type = rack.description (slot);
    item->setProperty ("name", type.name);
    item->setProperty ("plugin", type.createXml()->toString (XmlElement::TextFormat().singleLine().withoutHeader()));
    item->setProperty ("state", rack.getState (slot).toBase64Encoding());
    return var (item);
}

static var describeSlots (const PluginRack& rack, const Missing& missing)
{
    Array<var> slots;
    for (int slot = 0; slot < PluginRack::numSlots; ++slot)
        slots.add (describeSlot (rack, missing, (PluginRack::Slot) slot));
    return slots;
}

/** An older session has fewer slots, and no master. */
static var slotOf (const var& slots, int slot)
{
    return slots.isArray() && slot < slots.size() ? slots[slot] : var();
}

/** An older session has no reverb slot. A reverb at the end of its effects belongs there now. */
static int slotFor (const var& slots, int slot)
{
    const auto isLast = slot > 0 && slot == slots.size() - 1;
    const auto xml = slots.size() == 3 && isLast ? parseXML (slots[slot]["plugin"].toString()) : nullptr;
    return xml != nullptr && xml->getStringAttribute ("category").contains ("Reverb") ? (int) PluginRack::reverb : slot;
}

var SessionStore::describe()
{
    Array<var> list;
    for (int i = 0; i < AudioEngine::numTracks; ++i)
    {
        auto& track = engine.track (i);
        auto* item = new DynamicObject();
        for (size_t v = 0; v < 2; ++v)
        {
            const String end = v == 0 ? "" : "2"; // The first names are older than the second instrument.
            item->setProperty ("sound" + end, track.voices[v].sound);
            item->setProperty ("soundId" + end, track.voices[v].soundId);
            item->setProperty ("soundGain" + end, track.voices[v].gain.load());
        }
        item->setProperty ("blend", track.blend.load());
        item->setProperty ("notes", Track::nameOf (track.notes));
        item->setProperty ("style", track.style.load());
        item->setProperty ("mute", track.mute.load());
        item->setProperty ("solo", track.solo.load());
        item->setProperty ("level", track.levelDb.load());
        item->setProperty ("pan", track.pan.load());
        item->setProperty ("space", track.space.load());
        item->setProperty ("movement", track.movement.load());
        item->setProperty ("brightness", track.brightness.load());
        item->setProperty ("density", track.density.load());
        item->setProperty ("length", track.length.load());
        item->setProperty ("slots", describeSlots (track.rack, track.missing));
        list.add (var (item));
    }

    auto* root = new DynamicObject();
    root->setProperty ("version", version);
    root->setProperty ("name", currentName);
    root->setProperty ("mood", engine.getMood());
    root->setProperty ("speed", engine.getSpeed());
    root->setProperty ("tracks", list);
    root->setProperty ("master", describeSlots (engine.masterRack(), engine.masterMissing));
    return var (root);
}

/** A value outside its range could be loud, so a damaged file must not pass. */
static float number (const var& value, float low, float high, float normal)
{
    const auto x = value.isVoid() ? normal : (float) (double) value;
    return std::isfinite (x) ? jlimit (low, high, x) : normal;
}

void SessionStore::apply (const var& session)
{
    currentName = session["name"].toString();
    engine.setMood ((int) session["mood"]);
    engine.setSpeed (number (session["speed"], 0.25f, 8.0f, 1.0f));

    problems.clear();
    queue.clear();
    for (int i = 0; i < AudioEngine::numTracks; ++i)
    {
        auto& track = engine.track (i);
        const auto saved = slotOf (session["tracks"], i);
        track.releaseKeys();
        track.voices[0].sound = saved["sound"].toString();
        track.voices[0].soundId = saved.hasProperty ("soundId") ? saved["soundId"].toString() : track.voices[0].sound;
        track.voices[1].sound = saved["sound2"].toString();
        track.voices[1].soundId = saved["soundId2"].toString();
        track.blend = number (saved["blend"], 0.0f, 1.0f, 0.0f);
        track.setNotes (Track::notesFrom (saved["notes"].toString()));
        track.setStyle ((int) saved["style"]); // An older session has none.
        track.mute = (bool) saved["mute"];
        track.solo = (bool) saved["solo"];
        track.levelDb = number (saved["level"], -60.0f, 6.0f, 0.0f);
        track.pan = number (saved["pan"], -1.0f, 1.0f, 0.0f);
        track.space = number (saved["space"], 0.0f, 1.0f, 0.45f);
        track.movement = number (saved["movement"], 0.0f, 1.0f, 0.4f);
        track.brightness = number (saved["brightness"], 0.0f, 1.0f, 0.75f);
        track.density = number (saved["density"], 0.0f, 1.0f, 0.5f);
        track.length = number (saved["length"], 0.0f, 1.0f, track.notes == Track::Notes::bass ? 1.0f : Track::shortLength);
        for (int slot = 0; slot < PluginRack::numSlots; ++slot)
            engine.removePlugin (track, (PluginRack::Slot) slot);
        for (int slot = 0; slot < PluginRack::numSlots; ++slot)
            if (const auto item = slotOf (saved["slots"], slot); item.isObject())
            {
                const auto place = (PluginRack::Slot) slotFor (saved["slots"], slot);
                track.missing[(size_t) place] = item;
                queue.push_back ({ i, place, item });
            }
        track.voices[0].gain = number (saved["soundGain"], 0.0f, 4.0f, 1.0f);
        track.voices[1].gain = number (saved["soundGain2"], 0.0f, 4.0f, 1.0f);
    }
    for (int slot = PluginRack::effect1; slot <= PluginRack::effect3; ++slot)
    {
        engine.removeMasterPlugin ((PluginRack::Slot) slot);
        if (const auto item = slotOf (session["master"], slot); item.isObject())
        {
            engine.masterMissing[(size_t) slot] = item;
            queue.push_back ({ master, (PluginRack::Slot) slot, item });
        }
    }
    loadNext();
}

void SessionStore::loadNext()
{
    if (queue.empty())
    {
        folders.loadingFile().deleteFile();
        for (const auto& problem : problems)
            Logger::writeToLog ("Session: " + problem);
        report ({});
        return;
    }

    // If this plugin crashes the app, the next start finds its name here.
    const auto name = queue.front().saved["name"].toString();
    folders.loadingFile().replaceWithText (name);
    report (name);
    Timer::callAfterDelay (60, [safe = WeakReference<SessionStore> (this)]
    {
        if (safe == nullptr || safe->queue.empty())
            return;
        const auto job = safe->queue.front();
        auto& track = safe->engine.track (job.track);
        auto& gain = track.voice (job.slot).gain;
        const auto wantedGain = gain.load();

        PluginDescription type;
        String problem = "The entry is damaged";
        if (const auto xml = parseXML (job.saved["plugin"].toString()); xml != nullptr && type.loadFromXml (*xml))
        {
            // A plugin can move to another folder. The library knows the new place.
            for (const auto& known : safe->library.plugins())
                if (known.isDuplicateOf (type) || (known.uniqueId == type.uniqueId && known.name == type.name))
                    type = known;
            MemoryBlock state;
            state.fromBase64Encoding (job.saved["state"].toString());
            problem = job.track == master ? safe->engine.loadMasterPlugin (job.slot, type, state) : safe->engine.loadPlugin (track, job.slot, type, state);
        }
        if (problem.isEmpty())
        {
            if (job.track != master && PluginRack::isInstrument (job.slot))
                gain = wantedGain;
        }
        else
            safe->problems.add (job.saved["name"].toString() + (job.track == master ? String (" on the master") : " on track " + String (job.track + 1)) + " did not load: " + problem + ".");
        safe->queue.pop_front();
        safe->loadNext();
    });
}

File SessionStore::fileFor (const String& name) const
{
    return folders.sessions().getChildFile (File::createLegalFileName (name.trim()).substring (0, 80) + ".json");
}

String SessionStore::save (const String& name)
{
    if (File::createLegalFileName (name.trim()).isEmpty())
        return "Write a name for the session";
    if (isLoading())
        return "Wait until the plugins are loaded";

    currentName = name.trim();
    folders.sessions().createDirectory();
    const auto file = fileFor (currentName);
    if (file.existsAsFile())
        file.copyFileTo (file.withFileExtension ("backup"));
    const auto text = JSON::toString (describe(), true);
    if (! file.replaceWithText (text) || ! folders.sessionFile().replaceWithText (text))
        return "The session could not be saved";
    Logger::writeToLog ("Session saved");
    return {};
}

String SessionStore::open (const String& name)
{
    if (isLoading())
        return "Wait until the plugins are loaded";
    const auto session = JSON::parse (fileFor (name));
    if (! session["tracks"].isArray())
        return "The session could not be read";
    apply (session);
    currentName = name;
    Logger::writeToLog ("Session opened");
    return {};
}

StringArray SessionStore::names() const
{
    StringArray list;
    for (const auto& file : folders.sessions().findChildFiles (File::findFiles, false, "*.json"))
        list.add (file.getFileNameWithoutExtension());
    list.sortNatural();
    return list;
}

void SessionStore::openLastWithScreen()
{
    waiting = true;
    Timer::callAfterDelay (10000, [safe = WeakReference<SessionStore> (this)] { if (safe != nullptr) safe->openLast(); });
}

void SessionStore::screenIsReady()
{
    if (waiting) // The screen gets a moment to draw.
        Timer::callAfterDelay (100, [safe = WeakReference<SessionStore> (this)] { if (safe != nullptr) safe->openLast(); });
}

void SessionStore::openLast()
{
    if (! std::exchange (waiting, false))
        return;
    auto file = folders.sessionFile();
    if (const auto other = folders.autosaveFile(); other.existsAsFile() && other.getLastModificationTime() > file.getLastModificationTime())
        file = other;
    const auto session = JSON::parse (file);

    if (const auto marker = folders.loadingFile(); marker.existsAsFile())
    {
        // The last start ended while a plugin was loading. Do not try it again without the player.
        const auto plugin = marker.loadFileAsString();
        marker.deleteFile();
        if (session["tracks"].isArray())
        {
            const auto name = "Recovered " + Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M.%S");
            folders.sessions().createDirectory();
            file.copyFileTo (fileFor (name));
            problems = { "The last start stopped while " + plugin + " was loading. Your session is safe under the name " + name + "." };
            Logger::writeToLog ("Session: " + problems[0]);
            report ({});
        }
        return;
    }
    if (session["tracks"].isArray())
        apply (session);
}

void SessionStore::saveLast()
{
    // A session that is still loading is not complete.
    if (! isLoading())
        folders.sessionFile().replaceWithText (JSON::toString (describe(), true));
}

void SessionStore::timerCallback()
{
    CrashRecord::logMemory();
    if (! isLoading())
        folders.autosaveFile().replaceWithText (JSON::toString (describe(), true));
}
