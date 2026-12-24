#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <thread>

/** Lets the tracks use several cores. Each helper thread belongs to one track, and the audio thread does the rest.
    The audio thread never waits for a helper that did not start: it takes the work itself.
    It uses no lock and allocates nothing after the start. */
class TrackWorkers
{
public:
    static constexpr int maxJobs = 4;

    /** Without helpers the audio thread does everything. */
    TrackWorkers (int numHelpers, std::function<void (int)> job);
    ~TrackWorkers();

    /** Audio thread. Runs every job once and returns when all are done. */
    void run (int numJobs) noexcept;

private:
    enum State { idle, ready, busy };
    struct Helper;
    bool take (int index) noexcept;

    std::function<void (int)> work;
    std::array<std::atomic<int>, maxJobs> states {};
    std::array<std::unique_ptr<Helper>, maxJobs> helpers;
};
