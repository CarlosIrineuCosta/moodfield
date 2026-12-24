#include "SpaceLinks.h"

using namespace juce;

static constexpr auto slot = PluginRack::reverb;

SpaceLinks::SpaceLinks (AudioEngine& e, const AppFolders& folders) : engine (e), file (folders.linksFile())
{
    if (const auto saved = JSON::parse (file); auto* object = saved.getDynamicObject())
        for (const auto& item : object->getProperties())
            taught[item.name.toString()] = item.value.toString();
    startTimerHz (30);
}

static String nameOfPlugin (Track& track)
{
    const auto type = track.rack.description (slot);
    return type.manufacturerName + " " + type.name;
}

/** Most plugins call this control Mix, Dry/Wet or Wet-Dry. */
static AudioProcessorParameter* findMix (AudioProcessor& plugin)
{
    for (const auto* names : { "drywet wetdry drywetmix wetdrymix", "mix wetmix", "wet" })
        for (auto* p : plugin.getParameters())
            if (StringArray::fromTokens (names, false).contains (p->getName (64).toLowerCase().retainCharacters ("abcdefghijklmnopqrstuvwxyz")))
                return p;
    return nullptr;
}

String SpaceLinks::nameOf (int track) const
{
    // The plugin can be gone since the last look.
    const auto& link = links[(size_t) track];
    return link.control != nullptr && link.revision == engine.track (track).rack.revision (slot) ? link.control->getName (64) : String();
}

void SpaceLinks::connect (int index)
{
    auto& track = engine.track (index);
    auto& link = links[(size_t) index];
    link = { track.rack.revision (slot) };
    if (learning == index)
        learning = -1;

    if (auto* plugin = track.rack.plugin (slot))
    {
        if (const auto known = taught.find (nameOfPlugin (track)); known != taught.end())
            for (auto* p : plugin->getParameters())
                if (link.control == nullptr && p->getName (64) == known->second)
                    link.control = p;
        if (link.control == nullptr)
            link.control = findMix (*plugin);

        // A plugin from a session knows its own mix. A new one starts with the value of the knob.
        if (link.control != nullptr && track.rack.isRestored (slot))
        {
            link.value = link.control->getValue();
            link.space = link.value;
            track.space = link.value;
        }
    }
    changed();
}

void SpaceLinks::follow (int index)
{
    auto& track = engine.track (index);
    auto& link = links[(size_t) index];
    if (link.control == nullptr)
    {
        track.rack.setReverbMix (track.space);
        return;
    }
    track.rack.setReverbMix (1.0f);

    const auto now = Time::getMillisecondCounter();
    if (const auto space = track.space.load(); ! approximatelyEqual (space, link.space))
    {
        link.control->setValueNotifyingHost (space);
        link.space = space;
        link.value = link.control->getValue();
        link.sentAt = now;
        return;
    }
    // The plugin can answer late or round the value. Its own window can also move the control.
    const auto value = link.control->getValue();
    if (now - link.sentAt < 300)
        link.value = value;
    else if (std::abs (value - link.value) > 0.004f)
    {
        link.value = link.space = value;
        track.space = value;
    }
}

void SpaceLinks::learn (int index)
{
    auto* plugin = isPositiveAndBelow (index, AudioEngine::numTracks) ? engine.track (index).rack.plugin (slot) : nullptr;
    learning = plugin == nullptr || learning == index ? -1 : index;
    before.clear();
    if (learning >= 0)
        for (auto* p : plugin->getParameters())
            before.push_back (p->getValue());
    changed();
}

void SpaceLinks::checkLearning()
{
    auto& track = engine.track (learning);
    auto* plugin = track.rack.plugin (slot);
    if (plugin == nullptr || (size_t) plugin->getParameters().size() != before.size())
    {
        learning = -1;
        changed();
        return;
    }
    AudioProcessorParameter* moved = nullptr;
    auto most = 0.02f;
    for (size_t i = 0; i < before.size(); ++i)
    {
        auto* p = plugin->getParameters()[(int) i];
        if (const auto distance = std::abs (p->getValue() - before[i]); distance > most)
        {
            most = distance;
            moved = p;
        }
    }
    if (moved == nullptr)
        return;

    auto& link = links[(size_t) learning];
    link.control = moved;
    link.value = link.space = moved->getValue();
    track.space = link.value;
    learning = -1;

    taught[nameOfPlugin (track)] = moved->getName (64);
    auto* object = new DynamicObject();
    for (const auto& [plugin_, control] : taught)
        object->setProperty (plugin_, control);
    file.replaceWithText (JSON::toString (var (object)));
    changed();
}

void SpaceLinks::timerCallback()
{
    for (int i = 0; i < AudioEngine::numTracks; ++i)
    {
        if (links[(size_t) i].revision != engine.track (i).rack.revision (slot))
            connect (i);
        if (learning != i)
            follow (i);
    }
    if (learning >= 0)
        checkLearning();
}
