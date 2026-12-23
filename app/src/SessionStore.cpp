#include "SessionStore.h"

using namespace juce;

static constexpr int version = 1;

SessionStore::SessionStore (AudioEngine& e, PluginLibrary& l, const AppFolders& f)
    : engine (e), library (l), folders (f)
{
    startTimer (60000);
}

static var describeSlot (Track& track, PluginRack::Slot slot)
{
    if (! track.rack.has (slot))
        return track.missing[(size_t) slot]; // Keep a plugin that is not installed at the moment.

    auto* item = new DynamicObject();
    const auto type = track.rack.description (slot);
    item->setProperty ("name", type.name);
    item->setProperty ("plugin", type.createXml()->toString (XmlElement::TextFormat().singleLine().withoutHeader()));
    item->setProperty ("state", track.rack.getState (slot).toBase64Encoding());
    return var (item);
}

var SessionStore::describe()
{
    Array<var> list;
    for (int i = 0; i < AudioEngine::numTracks; ++i)
    {
        auto& track = engine.track (i);
        auto* item = new DynamicObject();
        item->setProperty ("sound", track.sound);
        item->setProperty ("soundId", track.soundId);
        item->setProperty ("soundGain", track.soundGain.load());
        item->setProperty ("notes", Track::nameOf (track.notes));
        item->setProperty ("mute", track.mute.load());
        item->setProperty ("solo", track.solo.load());
        item->setProperty ("level", track.levelDb.load());
        item->setProperty ("pan", track.pan.load());
        item->setProperty ("space", track.space.load());
        item->setProperty ("movement", track.movement.load());
        item->setProperty ("brightness", track.brightness.load());
        Array<var> slots;
        for (int slot = 0; slot < PluginRack::numSlots; ++slot)
            slots.add (describeSlot (track, (PluginRack::Slot) slot));
        item->setProperty ("slots", slots);
        list.add (var (item));
    }

    auto* root = new DynamicObject();
    root->setProperty ("version", version);
    root->setProperty ("name", currentName);
    root->setProperty ("mood", engine.getMood());
    root->setProperty ("speed", engine.getSpeed());
    root->setProperty ("tracks", list);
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
        const auto saved = session["tracks"][i];
        track.releaseKeys();
        track.sound = saved["sound"].toString();
        track.soundId = saved.hasProperty ("soundId") ? saved["soundId"].toString() : track.sound;
        track.notes = Track::notesFrom (saved["notes"].toString());
        track.mute = (bool) saved["mute"];
        track.solo = (bool) saved["solo"];
        track.levelDb = number (saved["level"], -60.0f, 6.0f, 0.0f);
        track.pan = number (saved["pan"], -1.0f, 1.0f, 0.0f);
        track.space = number (saved["space"], 0.0f, 1.0f, 0.45f);
        track.movement = number (saved["movement"], 0.0f, 1.0f, 0.4f);
        track.brightness = number (saved["brightness"], 0.0f, 1.0f, 0.75f);
        for (int slot = 0; slot < PluginRack::numSlots; ++slot)
        {
            engine.removePlugin (track, (PluginRack::Slot) slot);
            if (const auto item = saved["slots"][slot]; item.isObject())
            {
                track.missing[(size_t) slot] = item;
                queue.push_back ({ i, (PluginRack::Slot) slot, item });
            }
        }
        track.soundGain = number (saved["soundGain"], 0.0f, 4.0f, 1.0f);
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
        const auto wantedGain = track.soundGain.load();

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
            problem = safe->engine.loadPlugin (track, job.slot, type, state);
        }
        if (problem.isEmpty())
            track.soundGain = wantedGain;
        else
            safe->problems.add (job.saved["name"].toString() + " on track " + String (job.track + 1) + " did not load: " + problem + ".");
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

void SessionStore::openLast()
{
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
    if (! isLoading())
        folders.autosaveFile().replaceWithText (JSON::toString (describe(), true));
}
