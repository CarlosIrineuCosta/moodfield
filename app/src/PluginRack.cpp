#include "PluginRack.h"

using namespace juce;

struct PluginRack::Window final : DocumentWindow
{
    Window (AudioProcessor& plugin, Point<int> position)
        : DocumentWindow (plugin.getName(), Colour (0xff0b0d12), minimiseButton | closeButton)
    {
        setUsingNativeTitleBar (true);
        auto* editor = plugin.hasEditor() ? plugin.createEditorAndMakeActive() : nullptr;
        if (editor == nullptr)
            editor = new GenericAudioProcessorEditor (plugin);
        setContentOwned (editor, true);
        setResizable (editor->isResizable(), false);
        setTopLeftPosition (position);
        setVisible (true);
    }
    ~Window() override { clearContentComponent(); }
    void closeButtonPressed() override { setVisible (false); }
};

PluginRack::PluginRack()
{
    addDefaultFormatsToManager (formats);
}

PluginRack::~PluginRack()
{
    for (auto slot : { effect, instrument })
        remove (slot);
}

String PluginRack::load (Slot slot, const PluginDescription& description)
{
    String error;
    auto plugin = formats.createPluginInstance (description, rate, block, error);
    if (plugin == nullptr)
        return error.isNotEmpty() ? error : String ("The plugin did not load");

    plugin->enableAllBuses();
    plugin->disableNonMainBuses();
    if (plugin->getMainBusNumOutputChannels() < 1)
        return "The plugin has no audio output";

    remove (slot);
    slots[slot].plugin = std::move (plugin);
    attach (slot);
    return {};
}

void PluginRack::remove (Slot slot)
{
    auto& item = slots[slot];
    item.window.reset();
    if (item.plugin == nullptr)
        return;
    if (detach (slot))
        item.plugin.reset();
    else
        item.plugin.release(); // The audio thread is stuck in the plugin. A leak is safer than a crash.
}

void PluginRack::openWindow (Slot slot, Point<int> position)
{
    auto& item = slots[slot];
    if (item.plugin == nullptr)
        return;
    if (item.window == nullptr)
        item.window = std::make_unique<Window> (*item.plugin, position);
    item.window->setVisible (true);
    item.window->toFront (false);
}

void PluginRack::attach (Slot slot)
{
    auto& item = slots[slot];
    item.plugin->setRateAndBufferSizeDetails (rate, block);
    item.plugin->prepareToPlay (rate, block);
    item.buffer.setSize (jmax (2, item.plugin->getTotalNumInputChannels(), item.plugin->getTotalNumOutputChannels()), block);
    item.live = item.plugin.get();
}

bool PluginRack::detach (Slot slot)
{
    auto& item = slots[slot];
    item.live = nullptr;

    // Wait until the audio thread ends the pass that may still use the plugin.
    const auto before = passes.load();
    for (int i = 0; running && passes == before; ++i)
    {
        if (i > 400)
            return false;
        Thread::sleep (5);
    }
    item.plugin->releaseResources();
    return true;
}

void PluginRack::prepare (double sampleRate, int blockSize)
{
    running = false;
    rate = sampleRate;
    block = blockSize;
    for (auto slot : { instrument, effect })
        if (has (slot) && detach (slot))
            attach (slot);
    running = true;
}

void PluginRack::restart()
{
    for (auto slot : { instrument, effect })
        if (has (slot) && detach (slot))
            attach (slot);
}

const float* const* PluginRack::process (MidiBuffer& midi, int numSamples) noexcept
{
    const float* const* result = nullptr;
    auto* player = slots[instrument].live.load();
    auto& source = slots[instrument].buffer;
    if (player != nullptr && numSamples <= source.getNumSamples())
    {
        AudioBuffer<float> view (source.getArrayOfWritePointers(), source.getNumChannels(), numSamples);
        view.clear();
        player->processBlock (view, midi);
        if (player->getMainBusNumOutputChannels() == 1)
            view.copyFrom (1, 0, view, 0, 0, numSamples);
        result = source.getArrayOfReadPointers();

        auto* insert = slots[effect].live.load();
        auto& target = slots[effect].buffer;
        if (insert != nullptr && numSamples <= target.getNumSamples())
        {
            AudioBuffer<float> through (target.getArrayOfWritePointers(), target.getNumChannels(), numSamples);
            through.clear();
            for (int c = 0; c < 2; ++c)
                through.copyFrom (c, 0, view, c, 0, numSamples);
            noMidi.clear();
            insert->processBlock (through, noMidi);
            if (insert->getMainBusNumOutputChannels() == 1)
                through.copyFrom (1, 0, through, 0, 0, numSamples);
            result = target.getArrayOfReadPointers();
        }
    }
    ++passes;
    return result;
}
