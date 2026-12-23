#include "AppFolders.h"

static std::filesystem::path toPath (const juce::File& file)
{
    return std::filesystem::path (file.getFullPathName().toWideCharPointer());
}

AppFolders AppFolders::find()
{
    const auto fromEnvironment = juce::SystemStats::getEnvironmentVariable ("MOODFIELD_DATA_DIR", {});
    if (fromEnvironment.isNotEmpty() && juce::File::isAbsolutePath (fromEnvironment))
        return { juce::File (fromEnvironment) };

    const auto working = juce::File::getCurrentWorkingDirectory().getChildFile ("userdata");
    if (working.isDirectory())
        return { working };

    // In a build tree, use the userdata folder of the project that contains the program.
    const auto program = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
    for (auto folder = program; folder.getParentDirectory() != folder; folder = folder.getParentDirectory())
        if (const auto candidate = folder.getChildFile ("userdata"); candidate.isDirectory())
            return { candidate };

    return { program.getChildFile ("userdata") };
}

moodfield::EnvConfig AppFolders::loadEnv() const
{
    moodfield::EnvConfig env;
    env.addFile (toPath (juce::File::getCurrentWorkingDirectory().getChildFile (".env")));
    env.addFile (toPath (data.getSiblingFile (".env")));
    env.addFile (toPath (data.getChildFile (".env")));
    return env;
}
