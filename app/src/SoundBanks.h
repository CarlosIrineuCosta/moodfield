#pragma once

#include <juce_core/juce_core.h>

/** All presets that come with Surge XT, in banks by type. The first bank holds our own choice. */
class SoundBanks
{
public:
    struct Item
    {
        juce::String name, maker, id;     // The id of a preset is its path inside the data folder of Surge XT.
        std::optional<float> gainDb;      // Nothing means that the app measures the preset.
        juce::String file;
    };
    struct Bank { juce::String name; std::vector<Item> items; };

    /** Reads the folder, or forgets everything if it is not a folder. */
    void read (const juce::File& surgeData);
    const juce::File& folder() const { return data; }
    const Item* find (const juce::String& id) const;
    juce::var describe() const;

private:
    juce::File data;
    std::vector<Bank> banks;
};
