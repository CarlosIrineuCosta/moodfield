#include "TrackWorkers.h"

#include <juce_audio_basics/juce_audio_basics.h>

#define NOMINMAX
#include <windows.h>
#include <avrt.h>
#include <immintrin.h>

struct TrackWorkers::Helper
{
    Helper (TrackWorkers& o, int i) : owner (o), index (i), thread ([this] { loop(); }) {}

    ~Helper()
    {
        stopping = true;
        SetEvent (wake);
        thread.join();
        CloseHandle (wake);
    }

    void loop()
    {
        // Windows gives this class of threads the same care as the audio thread.
        DWORD task = 0;
        const auto handle = AvSetMmThreadCharacteristicsW (L"Pro Audio", &task);
        if (handle != nullptr)
            AvSetMmThreadPriority (handle, AVRT_PRIORITY_CRITICAL);
        const juce::ScopedNoDenormals noDenormals;
        while (WaitForSingleObject (wake, INFINITE) == WAIT_OBJECT_0 && ! stopping)
            owner.take (index);
        if (handle != nullptr)
            AvRevertMmThreadCharacteristics (handle);
    }

    TrackWorkers& owner;
    const int index;
    HANDLE wake = CreateEventW (nullptr, FALSE, FALSE, nullptr);
    std::atomic<bool> stopping { false };
    std::thread thread; // The last member, because it uses the others.
};

TrackWorkers::TrackWorkers (int numHelpers, std::function<void (int)> job) : work (std::move (job))
{
    // The first track stays on the audio thread.
    for (int i = 1; i <= std::min (numHelpers, maxJobs - 1); ++i)
        helpers[(size_t) i] = std::make_unique<Helper> (*this, i);
}

TrackWorkers::~TrackWorkers() = default;

bool TrackWorkers::take (int index) noexcept
{
    auto& state = states[(size_t) index];
    auto expected = (int) ready;
    if (! state.compare_exchange_strong (expected, busy))
        return false; // Somebody else has it, or this wake-up came late.
    work (index);
    state = idle;
    return true;
}

void TrackWorkers::run (int numJobs) noexcept
{
    for (int i = 0; i < numJobs; ++i)
        states[(size_t) i] = ready;
    for (int i = 1; i < numJobs; ++i)
        if (helpers[(size_t) i] != nullptr)
            SetEvent (helpers[(size_t) i]->wake);
    for (int i = 0; i < numJobs; ++i)
        take (i);
    for (int i = 0; i < numJobs; ++i)
        for (int spins = 0; states[(size_t) i] != idle; ++spins)
            spins < 20000 ? _mm_pause() : (void) SwitchToThread();
}
