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
    for (auto slot : { effect3, effect2, effect1, instrument })
        remove (slot);
}

String PluginRack::load (Slot slot, const PluginDescription& description, const MemoryBlock& state, const std::function<void()>& beforeChange)
{
    String error;
    auto plugin = formats.createPluginInstance (description, rate, block, error);
    if (plugin == nullptr)
        return error.isNotEmpty() ? error : String ("The plugin did not load");

    plugin->setPlayHead (playHead);
    plugin->enableAllBuses();
    plugin->disableNonMainBuses();
    if (plugin->getMainBusNumOutputChannels() < 1)
        return "The plugin has no audio output";

    if (! state.isEmpty())
        plugin->setStateInformation (state.getData(), (int) state.getSize());

    if (slot == instrument)
        warmUp (*plugin);
    if (beforeChange)
        beforeChange();
    remove (slot);
    slots[slot].plugin = std::move (plugin);
    slots[slot].restored = ! state.isEmpty();
    ++slots[slot].revision;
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
    ++item.revision;
    if (detach (slot))
        item.plugin.reset();
    else
        item.plugin.release(); // The audio thread is stuck in the plugin. A leak is safer than a crash.
}

/** Plays a short chord that nobody hears. The first note of some synths takes 30 ms of work, for example in OsTIrus.
    That must happen here and not on the audio thread. */
void PluginRack::warmUp (AudioPluginInstance& synth)
{
    synth.setRateAndBufferSizeDetails (rate, block);
    synth.prepareToPlay (rate, block);
    AudioBuffer<float> buffer (jmax (2, synth.getTotalNumInputChannels(), synth.getTotalNumOutputChannels()), block);
    MidiBuffer midi;
    const auto play = [&] (double seconds, bool untilSilent)
    {
        const auto end = Time::getMillisecondCounterHiRes() + 1500.0; // A slow synth must not hold the app.
        for (int i = 0; i < roundToInt (seconds * rate / block) && Time::getMillisecondCounterHiRes() < end; ++i)
        {
            buffer.clear();
            synth.processBlock (buffer, midi);
            midi.clear();
            if (untilSilent && i > 4 && buffer.getMagnitude (0, block) < 0.0001f)
                return;
        }
    };
    play (0.1, false);
    for (int note : { 50, 57, 64 })
        midi.addEvent (MidiMessage::noteOn (1, note, (uint8) 84), 0);
    play (0.4, false);
    for (int note : { 50, 57, 64 })
        midi.addEvent (MidiMessage::noteOff (1, note), 0);
    midi.addEvent (MidiMessage::allSoundOff (1), 0);
    play (4.0, true); // The tail must not come out later.
    synth.releaseResources();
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

void PluginRack::keepPeak (Slot slot, const AudioBuffer<float>& audio, int numSamples) noexcept
{
    auto& peak = slots[slot].peak;
    peak = jmax (peak.load(), audio.getMagnitude (0, 0, numSamples), audio.getMagnitude (1, 0, numSamples));
}

/** Runs one plugin and measures its time. */
void PluginRack::run (Slot slot, AudioPluginInstance& item, AudioBuffer<float>& audio, MidiBuffer& midi) noexcept
{
    const auto begin = Time::getHighResolutionTicks();
    item.processBlock (audio, midi);
    const auto ms = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - begin) * 1000.0;
    auto& slowest = slots[slot].slowestMs;
    slowest = jmax (slowest.load(), ms);
}

/** Each effect works on its own buffer, because a plugin can have more than two channels. */
void PluginRack::runEffects (float* const* audio, int numSamples) noexcept
{
    for (auto slot : { effect1, effect2, effect3 })
    {
        auto* effect = slots[slot].live.load();
        auto& buffer = slots[slot].buffer;
        if (effect == nullptr || numSamples > buffer.getNumSamples())
            continue;

        AudioBuffer<float> through (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), numSamples);
        through.clear();
        for (int c = 0; c < 2; ++c)
            through.copyFrom (c, 0, audio[c], numSamples);
        if (effect->getMainBusNumInputChannels() == 1) // A mono effect hears both sides.
        {
            through.addFrom (0, 0, audio[1], numSamples);
            through.applyGain (0, 0, numSamples, 0.5f);
            through.clear (1, 0, numSamples);
        }
        noMidi.clear();
        run (slot, *effect, through, noMidi);
        if (effect->getMainBusNumOutputChannels() == 1)
            through.copyFrom (1, 0, through, 0, 0, numSamples);
        keepPeak (slot, through, numSamples);

        const auto from = slot == reverb ? reverbMixNow : 1.0f;
        const auto to = slot == reverb ? reverbMix.load() : 1.0f;
        if (slot == reverb)
            reverbMixNow = to;
        for (int c = 0; c < 2; ++c)
        {
            const auto* wet = through.getReadPointer (c);
            if (from >= 1.0f && to >= 1.0f)
            {
                FloatVectorOperations::copy (audio[c], wet, numSamples);
                continue;
            }
            for (int i = 0; i < numSamples; ++i)
            {
                const auto mix = from + (to - from) * (float) (i + 1) / (float) numSamples;
                audio[c][i] += mix * (wet[i] - audio[c][i]);
            }
        }
    }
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
        run (instrument, *player, view, midi);
        if (player->getMainBusNumOutputChannels() == 1)
            view.copyFrom (1, 0, view, 0, 0, numSamples);
        keepPeak (instrument, view, numSamples);
        runEffects (view.getArrayOfWritePointers(), numSamples);
        result = source.getArrayOfReadPointers();
    }
    ++passes;
    return result;
}

void PluginRack::processEffects (float* left, float* right, int numSamples) noexcept
{
    const std::array<float*, 2> audio { left, right };
    runEffects (audio.data(), numSamples);
    ++passes;
}
