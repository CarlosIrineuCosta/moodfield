// Reads one plugin file and writes its description. A plugin that crashes stops only this process.
// Usage: moodfield-scanner <plugin file> <result.xml>
#include <juce_audio_processors_headless/juce_audio_processors_headless.h>

#include <windows.h>

#include <cstdlib>

int wmain (int argc, wchar_t* argv[])
{
    // A crash must end the process at once, without a dialog.
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);

    juce::ScopedJuceInitialiser_GUI juce;
    if (argc != 3)
        return 1;
    const juce::String plugin (argv[1]), output (argv[2]);

    // The app test uses these names to check the crash and time limit handling.
    if (plugin.endsWith ("moodfield-test-crash.vst3"))
        std::abort();
    if (plugin.endsWith ("moodfield-test-hang.vst3"))
        juce::Thread::sleep (600000);

    juce::VST3PluginFormatHeadless format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile (found, plugin);

    juce::XmlElement result ("PLUGINS");
    for (const auto* description : found)
        result.addChildElement (description->createXml().release());

    return result.writeTo (juce::File (output)) ? 0 : 1;
}
