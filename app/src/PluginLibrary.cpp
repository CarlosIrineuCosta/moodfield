#include "PluginLibrary.h"

using namespace juce;

static int64 modified (const String& file) { return File (file).getLastModificationTime().toMilliseconds(); }

/** A VST3 plugin can be a folder. Its description then names a file inside that folder. */
static bool isInside (const PluginDescription& type, const String& file)
{
    return type.fileOrIdentifier == file || File (type.fileOrIdentifier).isAChildOf (File (file));
}

PluginLibrary::PluginLibrary (const AppFolders& appFolders)
    : Thread ("Plugin scan"),
      cacheFile (appFolders.data.getChildFile ("plugins.xml")),
      resultFile (appFolders.data.getChildFile ("scan-result.xml")),
      scanner (File::getSpecialLocation (File::currentExecutableFile).getSiblingFile ("moodfield-scanner.exe"))
{
    const auto env = appFolders.loadEnv();
    limitSeconds = jmax (1, env.getInt ("MOODFIELD_SCAN_LIMIT_SECONDS", 20 * 60));
    folders = StringArray::fromTokens (String (env.get ("MOODFIELD_VST3_DIRS")), ";", "\"");
    folders.trim();
    folders.removeEmptyStrings();
    if (folders.isEmpty())
        folders.add (File::getSpecialLocation (File::globalApplicationsDirectory).getChildFile ("Common Files/VST3").getFullPathName());
    folders.add (appFolders.data.getChildFile ("vst3").getFullPathName()); // Plugins that stay inside the project.
    load();
}

PluginLibrary::~PluginLibrary()
{
    stopThread (10000);
}

void PluginLibrary::scan()
{
    if (isThreadRunning())
        return;

    const auto files = findFiles();
    StringArray wanted;
    {
        const ScopedLock sl (lock);

        // Forget the files that are gone.
        for (const auto& type : known.getTypes())
            if (std::none_of (files.begin(), files.end(), [&] (const String& file) { return isInside (type, file); }))
                known.removeType (type);
        std::erase_if (scannedFiles, [&] (const auto& entry) { return ! files.contains (entry.first); });
        std::erase_if (skipped, [&] (const auto& entry) { return ! files.contains (entry.first); });

        const auto types = known.getTypes();
        for (const auto& file : files)
        {
            const auto isKnown = std::any_of (types.begin(), types.end(), [&] (const auto& type) { return isInside (type, file); });
            const auto scanned = scannedFiles.find (file);
            if (skipped.count (file) == 0 && (! isKnown || scanned == scannedFiles.end() || scanned->second != modified (file)))
                wanted.add (file);
        }
    }
    save();
    start (wanted);
}

void PluginLibrary::retry (const String& file)
{
    if (isThreadRunning())
        return;
    {
        const ScopedLock sl (lock);
        if (skipped.erase (file) == 0) // Only a file from the skip list is allowed.
            return;
    }
    start ({ file });
}

void PluginLibrary::start (StringArray files)
{
    queue = std::move (files);
    {
        const ScopedLock sl (lock);
        done = 0;
        total = queue.size();
    }
    changed = true;
    if (! queue.isEmpty())
        startThread();
}

StringArray PluginLibrary::findFiles() const
{
    StringArray found;
    const std::function<void (const File&, int)> look = [&] (const File& item, int depth)
    {
        // A VST3 plugin is a file, or a folder with the same extension.
        if (item.hasFileExtension ("vst3"))
            found.addIfNotAlreadyThere (item.getFullPathName());
        else if (item.isDirectory() && depth < 8)
            for (const auto& child : item.findChildFiles (File::findFilesAndDirectories, false))
                look (child, depth + 1);
    };
    for (const auto& folder : folders)
        if (File::isAbsolutePath (folder) && File (folder).exists())
            look (File (folder), 0);
    found.sortNatural();
    return found;
}

void PluginLibrary::run()
{
    for (const auto& file : queue)
    {
        if (threadShouldExit())
            break;
        {
            const ScopedLock sl (lock);
            current = file;
            currentStart = Time::getMillisecondCounter();
        }
        changed = true;

        const auto problem = scanFile (file);
        if (threadShouldExit())
            break;
        Logger::writeToLog ("Scanned " + File (file).getFileName() + ": " + (problem.isEmpty() ? "ok" : problem));
        {
            const ScopedLock sl (lock);
            ++done;
            if (problem.isEmpty())
                scannedFiles[file] = modified (file);
            else
                skipped[file] = problem;
        }
        save();
    }
    {
        const ScopedLock sl (lock);
        current.clear();
        for (const auto& file : queue) // A cancelled retry stays on the skip list.
            if (threadShouldExit() && queue.size() == 1 && scannedFiles.count (file) == 0)
                skipped.try_emplace (file, "Cancelled");
    }
    resultFile.deleteFile();
    changed = true;
}

String PluginLibrary::scanFile (const String& file)
{
    resultFile.deleteFile();
    ChildProcess process;
    if (! process.start (StringArray { scanner.getFullPathName(), file, resultFile.getFullPathName() }, 0))
        return "The scanner did not start";

    const auto begin = Time::getMillisecondCounter();
    while (! process.waitForProcessToFinish (100))
    {
        const auto late = Time::getMillisecondCounter() - begin > (uint32) limitSeconds * 1000u;
        if (late || threadShouldExit())
        {
            process.kill();
            process.waitForProcessToFinish (2000);
            return late ? "Took too long" : "Cancelled";
        }
    }

    const auto result = parseXML (resultFile);
    if (process.getExitCode() != 0 || result == nullptr)
        return "Crashed during the scan";

    Array<PluginDescription> found;
    for (const auto* item : result->getChildIterator())
        if (PluginDescription description; description.loadFromXml (*item))
            found.add (description);
    if (found.isEmpty())
        return "No plugin found in the file";

    for (const auto& old : known.getTypes())
        if (isInside (old, file))
            known.removeType (old);
    for (const auto& description : found)
        known.addType (description);
    return {};
}

void PluginLibrary::load()
{
    const auto xml = parseXML (cacheFile);
    if (xml == nullptr || ! xml->hasTagName ("MOODFIELD_PLUGINS"))
        return;
    if (const auto* list = xml->getChildByName ("KNOWNPLUGINS"))
        known.recreateFromXml (*list);
    for (const auto* item : xml->getChildWithTagNameIterator ("SCANNED"))
        scannedFiles[item->getStringAttribute ("file")] = item->getStringAttribute ("modified").getLargeIntValue();
    for (const auto* item : xml->getChildWithTagNameIterator ("SKIPPED"))
        skipped[item->getStringAttribute ("file")] = item->getStringAttribute ("reason");
}

void PluginLibrary::save() const
{
    XmlElement xml ("MOODFIELD_PLUGINS");
    xml.addChildElement (known.createXml().release());
    {
        const ScopedLock sl (lock);
        for (const auto& [file, time] : scannedFiles)
        {
            auto* item = xml.createNewChildElement ("SCANNED");
            item->setAttribute ("file", file);
            item->setAttribute ("modified", String (time));
        }
        for (const auto& [file, reason] : skipped)
        {
            auto* item = xml.createNewChildElement ("SKIPPED");
            item->setAttribute ("file", file);
            item->setAttribute ("reason", reason);
        }
    }
    if (! xml.writeTo (cacheFile))
        Logger::writeToLog ("The plugin list could not be saved");
}

var PluginLibrary::takeChanges (bool always)
{
    const ScopedLock sl (lock);
    const auto seconds = current.isEmpty() ? -1 : (int) ((Time::getMillisecondCounter() - currentStart) / 1000);
    const auto listChanged = changed.exchange (false);
    if (! listChanged && ! always && seconds == lastSeconds)
        return {};
    lastSeconds = seconds;

    auto* state = new DynamicObject();
    state->setProperty ("scanning", current.isNotEmpty());
    state->setProperty ("current", File::isAbsolutePath (current) ? File (current).getFileNameWithoutExtension() : String());
    state->setProperty ("seconds", jmax (0, seconds));
    state->setProperty ("done", done);
    state->setProperty ("total", total);
    if (listChanged || always)
    {
        Array<var> list, problems;
        for (const auto& type : known.getTypes())
        {
            auto* item = new DynamicObject();
            item->setProperty ("id", type.createIdentifierString());
            item->setProperty ("name", type.name);
            item->setProperty ("maker", type.manufacturerName);
            item->setProperty ("instrument", type.isInstrument);
            item->setProperty ("kind", type.category);
            list.add (item);
        }
        for (const auto& [file, reason] : skipped)
        {
            auto* item = new DynamicObject();
            item->setProperty ("file", file);
            item->setProperty ("name", File (file).getFileNameWithoutExtension());
            item->setProperty ("reason", reason);
            problems.add (item);
        }
        state->setProperty ("plugins", list);
        state->setProperty ("skipped", problems);
    }
    return state;
}
