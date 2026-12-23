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

MainView::MainView (AudioEngine& e, MidiMonitor& m, PluginLibrary& l, const AppFolders& f)
    : engine (e),
      midi (m),
      library (l),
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
    openSavedDevice();
    browser.goToURL (WebBrowserComponent::getResourceProviderRoot());
    startTimerHz (10);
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
    const auto slot = (int) command["slot"] == 1 ? PluginRack::effect : PluginRack::instrument;

    if (name == "start")
        engine.start (source == "plugins" ? AudioEngine::Source::plugins
                      : source == "drone" ? AudioEngine::Source::drone : AudioEngine::Source::tone);
    else if (name == "loadPlugin")
        loadPlugin (command["id"].toString());
    else if (name == "removePlugin")
    {
        engine.removePlugin (slot);
        sendRack();
    }
    else if (name == "openPlugin")
        engine.plugins().openWindow (slot, getTopLevelComponent()->getPosition().translated (60 + 60 * slot, 80 + 60 * slot));
    else if (name == "stop")
        engine.stop();
    else if (name == "mute")
        engine.setMuted ((bool) command["value"]);
    else if (name == "oneNote")
        engine.setOneNote ((bool) command["value"]);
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

void MainView::loadPlugin (const String& id)
{
    for (const auto& type : library.plugins())
    {
        if (type.createIdentifierString() != id)
            continue;

        // A large plugin blocks this thread for a moment. Show its name first.
        sendRack (type.name);
        Timer::callAfterDelay (100, [safe = SafePointer (this), type]
        {
            if (safe == nullptr)
                return;
            const auto problem = safe->engine.loadPlugin (type.isInstrument ? PluginRack::instrument : PluginRack::effect, type);
            safe->rackError = problem.isEmpty() ? String() : type.name + ": " + problem;
            safe->sendRack();
        });
        return;
    }
}

void MainView::sendRack (const String& loading)
{
    auto* state = new DynamicObject();
    state->setProperty ("instrument", engine.plugins().name (PluginRack::instrument));
    state->setProperty ("effect", engine.plugins().name (PluginRack::effect));
    state->setProperty ("loading", loading);
    state->setProperty ("error", rackError);
    browser.emitEventIfBrowserIsVisible ("rack", var (state));
}

void MainView::sendState()
{
    sendRack();
    auto state = engine.describe();
    state.getDynamicObject()->setProperty ("error", error);
    browser.emitEventIfBrowserIsVisible ("state", state);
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
    if (const auto changes = library.takeChanges(); ! changes.isVoid())
        browser.emitEventIfBrowserIsVisible ("plugins", changes);
}
