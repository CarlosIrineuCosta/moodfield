// Plays Surge XT presets in memory, without an audio device or a window, and measures them.
// Usage: pad-scout <Surge XT.vst3> <list of .fxp files> <part> <parts> <result.tsv>
#include <juce_audio_processors_headless/juce_audio_processors_headless.h>
#include <juce_dsp/juce_dsp.h>

#include <array>
#include <cstdlib>
#include <iostream>
#include <numeric>

using namespace juce;

static constexpr double rate = 48000.0;
static constexpr int block = 512;
static constexpr int fftOrder = 14, fftSize = 1 << fftOrder;

static double decibels (double power) { return 10.0 * std::log10 (power + 1.0e-12); }

static double deviation (const std::vector<double>& x)
{
    const auto mean = std::accumulate (x.begin(), x.end(), 0.0) / (double) x.size();
    double sum = 0.0;
    for (auto v : x)
        sum += (v - mean) * (v - mean);
    return std::sqrt (sum / (double) x.size());
}

/** Surge keeps the same data in an .fxp file, after a header of 60 bytes, and in its plugin state. */
static bool loadPreset (AudioPluginInstance& synth, const File& file)
{
    MemoryBlock data;
    if (! file.loadFileAsData (data) || data.getSize() < 64)
        return false;
    MemoryBlock state;
    synth.getStateInformation (state);
    const auto xml = AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    auto* component = xml != nullptr ? xml->getChildByName ("IComponent") : nullptr;
    if (component == nullptr)
        return false;
    const MemoryBlock preset (static_cast<const char*> (data.getData()) + 60, data.getSize() - 60);
    component->deleteAllTextElements();
    component->addTextElement (preset.toBase64Encoding());
    xml->deleteAllChildElementsWithTagName ("IEditController");
    state.reset();
    AudioProcessor::copyXmlToBinary (*xml, state);
    synth.setStateInformation (state.getData(), (int) state.getSize());
    return true;
}

int main (int argc, char* argv[])
{
    if (argc != 6)
        return 1;
    ScopedJuceInitialiser_GUI juce;
    StringArray files;
    File (String (argv[2])).readLines (files);
    files.removeEmptyStrings();
    const auto part = std::atoi (argv[3]), parts = std::atoi (argv[4]);

    VST3PluginFormatHeadless format;
    OwnedArray<PluginDescription> found;
    format.findAllTypesForFile (found, String (argv[1]));
    String error;
    auto synth = found.isEmpty() ? nullptr : format.createInstanceFromDescription (*found[0], rate, block, error);
    if (synth == nullptr)
        return 2;
    synth->enableAllBuses();
    synth->disableNonMainBuses();
    synth->prepareToPlay (rate, block);
    const auto channels = jmax (2, synth->getTotalNumInputChannels(), synth->getTotalNumOutputChannels());
    AudioBuffer<float> buffer (channels, block);
    dsp::FFT fft (fftOrder);
    std::vector<float> spectrum ((size_t) fftSize * 2);

    FileOutputStream out { File (String (argv[5])) };
    out.setPosition (0);
    out.truncate();

    for (int f = part; f < files.size(); f += parts)
    {
        if (! loadPreset (*synth, File (files[f])))
            continue;

        MidiBuffer midi;
        const auto run = [&] (double seconds, std::vector<float>* left, std::vector<float>* right)
        {
            for (int n = (int) (seconds * rate / block); --n >= 0;)
            {
                buffer.clear();
                synth->processBlock (buffer, midi);
                midi.clear();
                if (left != nullptr)
                {
                    left->insert (left->end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + block);
                    right->insert (right->end(), buffer.getReadPointer (1), buffer.getReadPointer (1) + block);
                }
            }
        };
        run (0.3, nullptr, nullptr);

        std::vector<float> left, right;
        constexpr std::array chord { 38, 57, 64, 66 }; // D2 A3 E4 F#4
        for (auto note : chord)
            midi.addEvent (MidiMessage::noteOn (1, note, (uint8) 84), 0);
        run (14.0, &left, &right);
        for (auto note : chord)
            midi.addEvent (MidiMessage::noteOff (1, note), 0);
        run (3.0, nullptr, nullptr);
        midi.addEvent (MidiMessage::controllerEvent (1, 120, 0), 0);
        run (0.2, nullptr, nullptr);

        // Level in windows of a quarter of a second, and in short windows for rhythm.
        const auto levels = [&] (double window, double from, double to)
        {
            std::vector<double> result;
            const auto size = (size_t) (window * rate);
            for (auto start = (size_t) (from * rate); start + size <= jmin (left.size(), (size_t) (to * rate)); start += size)
            {
                double sum = 0.0;
                for (size_t i = start; i < start + size; ++i)
                    sum += (double) left[i] * left[i] + (double) right[i] * right[i];
                result.push_back (decibels (sum / (double) (2 * size)));
            }
            return result;
        };
        const auto mean = [] (const std::vector<double>& x) { return std::accumulate (x.begin(), x.end(), 0.0) / (double) x.size(); };

        float peak = 0.0f;
        double side = 0.0, mid = 0.0;
        bool finite = true;
        for (size_t i = 0; i < left.size(); ++i)
        {
            finite = finite && std::isfinite (left[i]) && std::isfinite (right[i]);
            peak = jmax (peak, std::abs (left[i]), std::abs (right[i]));
            side += (left[i] - right[i]) * (left[i] - right[i]);
            mid += (left[i] + right[i]) * (left[i] + right[i]);
        }
        if (! finite)
            continue;

        const auto slow = levels (0.25, 4.0, 14.0);
        const auto fast = levels (0.03, 4.0, 14.0);
        const auto all = levels (0.25, 0.0, 14.0);
        const auto loudest = *std::max_element (all.begin(), all.end());
        const auto attack = (double) (std::find_if (all.begin(), all.end(), [&] (double v) { return v > loudest - 9.0; }) - all.begin()) * 0.25;

        // Spectrum: centre, share above 4 kHz, and share of the energy on notes of D major.
        std::vector<double> centres;
        double total = 0.0, high = 0.0, low = 0.0, onScale = 0.0, tonal = 0.0;
        for (double start = 4.0; start + 0.35 < 14.0; start += 0.5)
        {
            std::fill (spectrum.begin(), spectrum.end(), 0.0f);
            for (int i = 0; i < fftSize; ++i)
                spectrum[(size_t) i] = (left[(size_t) (start * rate) + (size_t) i] + right[(size_t) (start * rate) + (size_t) i])
                                       * (0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) i / (float) fftSize));
            fft.performFrequencyOnlyForwardTransform (spectrum.data());
            double weighted = 0.0, sum = 0.0;
            for (int bin = 8; bin < fftSize / 2; ++bin)
            {
                const auto hz = bin * rate / fftSize;
                const auto power = (double) spectrum[(size_t) bin] * spectrum[(size_t) bin];
                sum += power;
                weighted += power * std::log2 (hz);
                if (hz > 4000.0) high += power;
                if (hz < 160.0)  low += power;
                if (hz > 200.0 && hz < 1200.0)
                {
                    const auto note = 69.0 + 12.0 * std::log2 (hz / 440.0);
                    const auto degree = ((int) std::lround (note) - 38 + 1200) % 12;
                    tonal += power;
                    if (std::abs (note - std::round (note)) < 0.35 && (degree == 0 || degree == 2 || degree == 4 || degree == 7 || degree == 9 || degree == 11))
                        onScale += power;
                }
            }
            total += sum;
            if (sum > 1.0e-9)
                centres.push_back (weighted / sum);
        }
        const auto centre = centres.empty() ? 0.0 : std::pow (2.0, mean (centres));
        const auto early = mean (levels (0.25, 3.0, 5.0)), late = mean (levels (0.25, 12.0, 14.0));

        out << files[f] << "\t" << Decibels::gainToDecibels (peak) << "\t" << mean (slow) << "\t" << late - early << "\t" << attack
            << "\t" << deviation (slow) << "\t" << deviation (fast) << "\t" << (centres.empty() ? 0.0 : deviation (centres) * 12.0)
            << "\t" << centre << "\t" << high / (total + 1.0e-12) << "\t" << low / (total + 1.0e-12) << "\t" << onScale / (tonal + 1.0e-12)
            << "\t" << side / (mid + side + 1.0e-12) << "\n";
        out.flush();
    }
    synth->releaseResources();
    return 0;
}
