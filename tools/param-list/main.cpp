// Prints the parameters of known plugins, without an audio device or a window.
// Usage: param-list <plugins.xml> <plugin name> [plugin name ...]
#include <juce_audio_processors_headless/juce_audio_processors_headless.h>

#include <iostream>

using namespace juce;

int main (int argc, char* argv[])
{
    if (argc < 3)
        return 1;
    ScopedJuceInitialiser_GUI juce;
    std::vector<PluginDescription> known;
    const auto xml = parseXML (File::getCurrentWorkingDirectory().getChildFile (String (argv[1])));
    const auto* list = xml != nullptr ? xml->getChildByName ("KNOWNPLUGINS") : nullptr;
    if (list == nullptr)
        return 1;
    for (const auto* item : list->getChildWithTagNameIterator ("PLUGIN"))
        if (PluginDescription type; type.loadFromXml (*item))
            known.push_back (type);

    VST3PluginFormatHeadless format;
    for (int i = 2; i < argc; ++i)
        for (const auto& type : known)
        {
            if (type.name != argv[i])
                continue;
            String error;
            const auto plugin = format.createInstanceFromDescription (type, 48000.0, 512, error);
            std::cout << "== " << type.name << (plugin == nullptr ? ": " + error : String()) << std::endl;
            if (plugin == nullptr)
                continue;
            for (const auto* p : plugin->getParameters())
                std::cout << p->getParameterIndex() << "\t" << p->getName (64) << "\t" << p->getValue() << "\t" << p->getCurrentValueAsText() << "\n";
        }
    std::cout.flush();
    return 0;
}
