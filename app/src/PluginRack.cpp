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
    for (auto slot : { effect2, effect1, instrument })
        remove (slot);
}

String PluginRack::load (Slot slot, const PluginDescription& description, const MemoryBlock& state)
{
    String error;
    auto plugin = formats.createPluginInstance (description, rate, block, error);
    if (plugin == nullptr)
        return error.isNotEmpty() ? error : String ("The plugin did not load");

    plugin->enableAllBuses();
    plugin->disableNonMainBuses();
    if (plugin->getMainBusNumOutputChannels() < 1)
        return "The plugin has no audio output";

    if (! state.isEmpty())
        plugin->setStateInformation (state.getData(), (int) state.getSize());

    remove (slot);
    slots[slot].plugin = std::move (plugin);
    attach (slot);
    return {};
}

MemoryBlock PluginRack::getState (Slot slot) const
{
    MemoryBlock state;
    if (has (slot))
        slots[slot].plugin->getStateInformation (state);
    return state;
}

PluginDescription PluginRack::description (Slot slot) const
{
    return has (slot) ? slots[slot].plugin->getPluginDescription() : PluginDescription();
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

/** Plays a chord into memory and returns the level of its loudest quarter of a second. */
float PluginRack::measure (AudioPluginInstance& synth)
{
    synth.setRateAndBufferSizeDetails (rate, block);
    synth.prepareToPlay (rate, block);
    AudioBuffer<float> buffer (jmax (2, synth.getTotalNumInputChannels(), synth.getTotalNumOutputChannels()), block);
    MidiBuffer midi;
    for (int i = 0; i < roundToInt (0.1 * rate / block); ++i) // Surge drops notes while it changes the preset.
    {
        buffer.clear();
        synth.processBlock (buffer, midi);
        midi.clear();
    }
    for (int note : { 50, 57, 64 })
        midi.addEvent (MidiMessage::noteOn (1, note, (uint8) 84), 0);

    const auto blocksInWindow = jmax (1, roundToInt (0.25 * rate / block));
    double loudest = 0.0;
    for (int window = 0; window < 12; ++window) // Three seconds.
    {
        double sum = 0.0;
        for (int i = 0; i < blocksInWindow; ++i)
        {
            buffer.clear();
            synth.processBlock (buffer, midi);
            midi.clear();
            for (int c = 0; c < 2; ++c)
                sum += square ((double) buffer.getRMSLevel (c, 0, block)) / (2.0 * blocksInWindow);
        }
        if (std::isfinite (sum))
            loudest = jmax (loudest, sum);
    }
    for (int note : { 50, 57, 64 })
        midi.addEvent (MidiMessage::noteOff (1, note), 0);
    midi.addEvent (MidiMessage::allSoundOff (1), 0);
    buffer.clear();
    synth.processBlock (buffer, midi);
    synth.releaseResources();
    return (float) Decibels::gainToDecibels (std::sqrt (loudest), -100.0);
}

bool PluginRack::loadSurgePreset (const File& file, float* loudnessDb)
{
    // Surge keeps the same data in an .fxp file, after a header of 60 bytes, and in its plugin state.
    MemoryBlock data, state;
    if (! has (instrument) || ! file.loadFileAsData (data) || data.getSize() < 64
        || std::memcmp (static_cast<const char*> (data.getData()) + 16, "cjs3", 4) != 0)
        return false;

    auto& synth = *slots[instrument].plugin;
    synth.getStateInformation (state);
    const auto xml = AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    auto* component = xml != nullptr ? xml->getChildByName ("IComponent") : nullptr;
    if (component == nullptr)
        return false;

    component->deleteAllTextElements();
    component->addTextElement (MemoryBlock (static_cast<const char*> (data.getData()) + 60, data.getSize() - 60).toBase64Encoding());
    xml->deleteAllChildElementsWithTagName ("IEditController");
    state.reset();
    AudioProcessor::copyXmlToBinary (*xml, state);
    // Surge blocks its audio while it changes the preset. The other tracks must not wait for it.
    if (! detach (instrument))
        return false;
    synth.setStateInformation (state.getData(), (int) state.getSize());
    if (loudnessDb != nullptr)
    {
        *loudnessDb = measure (synth);
        synth.setStateInformation (state.getData(), (int) state.getSize()); // Forgets the measured notes.
    }
    attach (instrument);
    return true;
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
    MidiBuffer noNotes;
    item.plugin->setRateAndBufferSizeDetails (rate, block);
    item.plugin->prepareToPlay (rate, block);
    item.buffer.setSize (jmax (2, item.plugin->getTotalNumInputChannels(), item.plugin->getTotalNumOutputChannels()), block);

    // The first blocks after a change can be slow. Let them pass here, not on the audio thread.
    for (int i = 0; i < 8; ++i)
    {
        noNotes.clear();
        item.buffer.clear();
        item.plugin->processBlock (item.buffer, noNotes);
    }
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
    for (auto slot : allSlots)
        if (has (slot) && detach (slot))
            attach (slot);
    running = true;
}

void PluginRack::restart()
{
    for (auto slot : allSlots)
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

        auto* previous = &source;
        for (auto slot : { effect1, effect2 })
        {
            auto* insert = slots[slot].live.load();
            auto& target = slots[slot].buffer;
            if (insert == nullptr || numSamples > target.getNumSamples())
                continue;

            AudioBuffer<float> through (target.getArrayOfWritePointers(), target.getNumChannels(), numSamples);
            through.clear();
            for (int c = 0; c < 2; ++c)
                through.copyFrom (c, 0, *previous, c, 0, numSamples);
            noMidi.clear();
            insert->processBlock (through, noMidi);
            if (insert->getMainBusNumOutputChannels() == 1)
                through.copyFrom (1, 0, through, 0, 0, numSamples);
            previous = &target;
            result = target.getArrayOfReadPointers();
        }
    }
    ++passes;
    return result;
}
