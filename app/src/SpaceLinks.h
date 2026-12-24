#pragma once

#include "AppFolders.h"
#include "AudioEngine.h"

/** Connects the Space control of each track to the dry and wet control of the plugin in its reverb slot.
    It finds that control by its name. The player can also teach it: press Learn and move the control in the
    window of the plugin. The app remembers the answer for this plugin. If a plugin has no such control,
    Space mixes the sound before and after the plugin. */
class SpaceLinks final : private juce::Timer
{
public:
    SpaceLinks (AudioEngine&, const AppFolders&);

    void learn (int track);   // A second call stops it.
    juce::String nameOf (int track) const; // The linked control, or an empty string.
    bool isLearning (int track) const { return learning == track; }

    std::function<void()> onChange;

private:
    struct Link
    {
        juce::uint32 revision = 0;
        juce::AudioProcessorParameter* control = nullptr; // Belongs to the plugin of this revision.
        float space = -1.0f, value = 0.0f;
        juce::uint32 sentAt = 0;
    };
    void timerCallback() override;
    void connect (int track);
    void follow (int track);
    void checkLearning();
    void changed() { if (onChange) onChange(); }

    AudioEngine& engine;
    const juce::File file;
    std::map<juce::String, juce::String> taught; // Plugin and control.
    std::array<Link, AudioEngine::numTracks> links;
    int learning = -1;
    std::vector<float> before;
};
