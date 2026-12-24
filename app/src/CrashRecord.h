#pragma once

#include <juce_core/juce_core.h>

/** Writes down why the program ended, for the time when a plugin takes it down.
    A crash leaves a small dump file. A plugin that calls exit leaves the names of the modules that called it.
    When neither is there, another program ended this one, or a plugin used TerminateProcess. */
namespace CrashRecord
{
/** Call once at the start. It also logs if the last run did not close normally. */
void start (const juce::File& folder);

/** Call at the end of a normal shutdown. */
void finish();

/** Logs the memory use. The timer of the app calls it each minute. */
void logMemory();

/** For the tests: "crash" or "exit". */
void fail (const juce::String& how);
}
