#include "ControlSurface.h"

using namespace juce;
using moodfield::ControlMap;
using Kind = ControlMap::Kind;

std::vector<ControlSurface::Function> ControlSurface::functionsFor (AudioEngine& engine)
{
    std::vector<Function> list;
    const auto knob = [&] (const String& id, const String& group, const String& label, std::atomic<float>& value, float low, float high, bool centre = false)
    {
        list.push_back ({ { id.toStdString(), Kind::knob, 0, centre }, group, label,
                          [&value, low, high] { return (value.load() - low) / (high - low); },
                          [&value, low, high] (float x) { value = low + x * (high - low); } });
    };
    const auto button = [&] (const String& id, const String& group, const String& label, std::atomic<bool>& value)
    {
        list.push_back ({ { id.toStdString(), Kind::button }, group, label,
                          [&value] { return value ? 1.0f : 0.0f; }, [&value] (float) { value = ! value; } });
    };

    // The order follows the BCR2000 from the top left to the bottom right, row by row.
    const auto eachTrack = [&] (auto&& add)
    {
        for (int i = 0; i < AudioEngine::numTracks; ++i)
            add (engine.track (i), String (i + 1));
    };
    eachTrack ([&] (Track& t, const String& n) { knob ("level" + n, "Level", "Track " + n, t.levelDb, -60.0f, 6.0f); });
    eachTrack ([&] (Track& t, const String& n) { knob ("pan" + n, "Pan", "Track " + n, t.pan, -1.0f, 1.0f, true); });
    eachTrack ([&] (Track& t, const String& n) { button ("mute" + n, "Mute", "Track " + n, t.mute); });
    eachTrack ([&] (Track& t, const String& n) { button ("solo" + n, "Solo", "Track " + n, t.solo); });
    list.push_back ({ { "muteAll", Kind::button }, "Main buttons", "Mute everything",
                      [&engine] { return engine.isMuted() ? 1.0f : 0.0f; }, [&engine] (float) { engine.setMuted (! engine.isMuted()); } });
    list.push_back ({ { "play", Kind::button }, "Main buttons", "Start and stop",
                      [&engine] { return engine.tracksPlay() ? 1.0f : 0.0f; },
                      [&engine] (float) { if (engine.tracksPlay()) engine.stop(); else engine.start (AudioEngine::Source::plugins); } });
    list.push_back ({ { "nextChord", Kind::trigger }, "Main buttons", "Next chord",
                      [] { return 0.0f; }, [&engine] (float) { engine.nextChord(); } });
    list.push_back ({ { "panic", Kind::trigger }, "Main buttons", "Panic",
                      [] { return 0.0f; }, [&engine] (float) { engine.panic(); } });
    eachTrack ([&] (Track& t, const String& n) { knob ("brightness" + n, "Brightness", "Track " + n, t.brightness, 0.0f, 1.0f); });
    constexpr auto low = moodfield::MasterStage::minDb, high = AudioEngine::maxVolumeDb;
    list.push_back ({ { "master", Kind::knob }, "Main knobs", "Master volume",
                      [&engine] { return (engine.getVolumeDb() - low) / (high - low); },
                      [&engine] (float x) { engine.setVolumeDb (low + x * (high - low)); } });
    list.push_back ({ { "speed", Kind::knob }, "Main knobs", "Speed",
                      [&engine] { return (std::log2 (engine.getSpeed()) + 2.0f) / 5.0f; },
                      [&engine] (float x) { engine.setSpeed (std::exp2 (x * 5.0f - 2.0f)); } });
    constexpr auto lastMood = moodfield::DronePreview::numMoods - 1;
    list.push_back ({ { "mood", Kind::knob, lastMood + 1 }, "Main knobs", "Mood",
                      [&engine] { return (float) engine.getMood() / (float) lastMood; },
                      [&engine] (float x) { engine.setMood (roundToInt (x * (float) lastMood)); } });
    eachTrack ([&] (Track& t, const String& n) { knob ("movement" + n, "Movement", "Track " + n, t.movement, 0.0f, 1.0f); });
    eachTrack ([&] (Track& t, const String& n) { knob ("space" + n, "Space", "Track " + n, t.space, 0.0f, 1.0f); });
    // These came later. They stay at the end, so the set-up can continue where it stopped.
    eachTrack ([&] (Track& t, const String& n) { knob ("density" + n, "Density", "Track " + n, t.density, 0.0f, 1.0f); });
    eachTrack ([&] (Track& t, const String& n) { knob ("length" + n, "Note length", "Track " + n, t.length, 0.0f, 1.0f); });
    eachTrack ([&] (Track& t, const String& n) { knob ("blend" + n, "Blend", "Track " + n, t.blend, 0.0f, 1.0f); });

    return list;
}

template <typename Functions>
static std::vector<ControlMap::Target> targetsOf (const Functions& functions)
{
    std::vector<ControlMap::Target> targets;
    for (const auto& f : functions)
        targets.push_back (f.target);
    return targets;
}

ControlSurface::ControlSurface (AudioEngine& e, MidiMonitor& m, const AppFolders& folders, bool isTest)
    : engine (e), midi (m), file (folders.controlsFile()), testMode (isTest), functions (functionsFor (e)), map (targetsOf (functions))
{
    keyTracks.fill (-1);
    load();
    connection = MidiDeviceListConnection::make ([this]
    {
        outputs.clear(); // The next feedback opens them again, and then every ring gets its value.
        map.sendAllAgain();
    });
    startTimerHz (100);
}

void ControlSurface::timerCallback()
{
    const auto now = Time::getMillisecondCounterHiRes();
    for (const auto& key : midi.takeNotes())
    {
        if (testMode && key.port != testPort)
            continue;
        // A key goes up on the track where it went down.
        auto& playedOn = keyTracks[(size_t) key.note];
        if (playedOn >= 0)
            engine.setKey (playedOn, key.note, false);
        playedOn = key.down ? engine.keyboardTrack.load() : -1;
        if (key.down)
            engine.setKey (playedOn, key.note, true);
    }
    for (const auto& message : midi.takeControllers())
    {
        if (testMode && message.port != testPort)
            continue;
        const auto wasLearning = map.learning();
        if (const auto event = map.receive ({ message.port.toStdString(), message.channel, message.number }, message.value, now))
        {
            functions[event->target].set (event->value);
            moved = event->target;
        }
        if (wasLearning != map.learning())
            save();
    }
    if (lastLearning != map.learning())
    {
        lastLearning = map.learning();
        changed = true;
    }
    if (++ticks % 5 == 0)
        sendFeedback();
    if (ticks % 200 == 0)
        save(); // A learned button can still turn out to be a momentary one.
}

void ControlSurface::sendFeedback()
{
    const auto now = Time::getMillisecondCounterHiRes();
    for (size_t i = 0; i < functions.size(); ++i)
        if (const auto message = map.feedback (i, functions[i].get(), now))
            send (*message);
}

void ControlSurface::send (const ControlMap::Message& message)
{
    const auto& control = message.control;
    const String port (control.port);
    if (testMode)
    {
        sentInTest.add ("CC " + String (control.number) + " = " + String (message.value) + ", channel " + String (control.channel));
        changed = true;
        return;
    }

    auto found = outputs.find (port);
    if (found == outputs.end())
    {
        std::unique_ptr<MidiOutput> output;
        for (const auto& device : MidiOutput::getAvailableDevices())
            if (output == nullptr && device.name == port)
                output = MidiOutput::openDevice (device.identifier);
        Logger::writeToLog ("MIDI output " + port + (output != nullptr ? ": open" : ": did not open"));
        found = outputs.emplace (port, std::move (output)).first;
    }
    if (found->second != nullptr)
        found->second->sendMessageNow (MidiMessage::controllerEvent (control.channel, control.number, message.value));
}

void ControlSurface::learn (int target, bool thenTheRest)
{
    if (isPositiveAndBelow (target, (int) functions.size()))
        map.learn ((size_t) target, thenTheRest);
}

void ControlSurface::skip()         { map.skip(); }
void ControlSurface::stopLearning() { map.stopLearning(); }

void ControlSurface::forget (int target)
{
    if (isPositiveAndBelow (target, (int) functions.size()))
    {
        map.forget ((size_t) target);
        changed = true;
        save();
    }
}

void ControlSurface::load()
{
    const auto saved = JSON::parse (file);
    for (int i = 0; i < saved.size(); ++i)
    {
        const auto item = saved[i];
        const auto channel = (int) item["channel"], number = (int) item["number"];
        if (channel >= 1 && channel <= 16 && isPositiveAndBelow (number, 128))
            map.bind (item["control"].toString().toStdString(),
                      { { item["port"].toString().toStdString(), channel, number }, (bool) item["momentary"] });
    }
}

void ControlSurface::save()
{
    Array<var> list;
    for (size_t i = 0; i < functions.size(); ++i)
        if (const auto& binding = map.binding (i))
        {
            auto* item = new DynamicObject();
            item->setProperty ("control", String (functions[i].target.id));
            item->setProperty ("port", String (binding->control.port));
            item->setProperty ("channel", binding->control.channel);
            item->setProperty ("number", binding->control.number);
            item->setProperty ("momentary", binding->momentary);
            list.add (var (item));
        }
    const auto text = JSON::toString (list);
    if (text != (file.existsAsFile() ? file.loadFileAsString() : String ("[]")))
        file.replaceWithText (text);
}

var ControlSurface::takeMoved()
{
    if (! moved)
        return {};
    return String (functions[*std::exchange (moved, std::nullopt)].target.id);
}

var ControlSurface::takeChanges (bool evenIfUnchanged)
{
    if (! changed && ! evenIfUnchanged)
        return {};
    changed = false;

    Array<var> list;
    for (size_t i = 0; i < functions.size(); ++i)
    {
        auto* item = new DynamicObject();
        item->setProperty ("id", String (functions[i].target.id));
        item->setProperty ("group", functions[i].group);
        item->setProperty ("label", functions[i].label);
        item->setProperty ("knob", functions[i].target.kind == Kind::knob);
        if (const auto& binding = map.binding (i))
            item->setProperty ("control", String (binding->control.port) + ", CC " + String (binding->control.number) + ", channel " + String (binding->control.channel));
        else
            item->setProperty ("control", "");
        list.add (var (item));
    }
    auto* root = new DynamicObject();
    root->setProperty ("controls", list);
    root->setProperty ("learning", map.learning() ? (int) *map.learning() : -1);
    if (testMode)
    {
        Array<var> sent;
        for (const auto& text : sentInTest)
            sent.add (text);
        root->setProperty ("sent", sent);
    }
    return var (root);
}
