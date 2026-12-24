#pragma once

#include <memory>
#include <vector>

/** What the app and its plugins need outside the audio callback. Some plugins do most of their work on their own threads,
    so the time inside the callback alone does not show how heavy they are. */
namespace ProcessCost
{
double cpuSeconds();     // All threads of the app since its start.
double memoryMb();
int numThreadsOfCpu();   // How many threads the processor can run at the same time.
double secondsNow();

/** Finds the threads that start while it lives. Those are the threads of the plugin that loads. */
class NewThreads
{
public:
    NewThreads();
    /** Call it when the plugin is ready. */
    void collect();
    /** The processor time of the found threads. */
    double cpuSeconds() const;

private:
    struct Handle;
    std::vector<unsigned long> before;
    std::vector<std::shared_ptr<Handle>> found;
};
}
