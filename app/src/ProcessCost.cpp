#include "ProcessCost.h"

#include <algorithm>
#include <chrono>
#include <thread>

#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>

static double toSeconds (const FILETIME& a, const FILETIME& b)
{
    const auto ticks = [] (const FILETIME& t) { return ((unsigned long long) t.dwHighDateTime << 32) + t.dwLowDateTime; };
    return (double) (ticks (a) + ticks (b)) * 1.0e-7;
}

static std::vector<unsigned long> threadsOfApp()
{
    std::vector<unsigned long> ids;
    const auto snapshot = CreateToolhelp32Snapshot (TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return ids;
    THREADENTRY32 entry {};
    entry.dwSize = sizeof (entry);
    for (auto ok = Thread32First (snapshot, &entry); ok; ok = Thread32Next (snapshot, &entry))
        if (entry.th32OwnerProcessID == GetCurrentProcessId())
            ids.push_back (entry.th32ThreadID);
    CloseHandle (snapshot);
    return ids;
}

double ProcessCost::cpuSeconds()
{
    FILETIME created, ended, kernel, user;
    return GetProcessTimes (GetCurrentProcess(), &created, &ended, &kernel, &user) ? toSeconds (kernel, user) : 0.0;
}

double ProcessCost::memoryMb()
{
    PROCESS_MEMORY_COUNTERS_EX memory {};
    return GetProcessMemoryInfo (GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*) &memory, sizeof (memory)) ? (double) memory.PrivateUsage / 1048576.0 : 0.0;
}

int ProcessCost::numThreadsOfCpu() { return (int) std::thread::hardware_concurrency(); }

double ProcessCost::secondsNow()
{
    return std::chrono::duration<double> (std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct ProcessCost::NewThreads::Handle
{
    explicit Handle (unsigned long id) : handle (OpenThread (THREAD_QUERY_LIMITED_INFORMATION, FALSE, id)) {}
    ~Handle() { if (handle != nullptr) CloseHandle (handle); }
    HANDLE handle;
};

ProcessCost::NewThreads::NewThreads() : before (threadsOfApp()) {}

void ProcessCost::NewThreads::collect()
{
    for (const auto id : threadsOfApp())
        if (std::find (before.begin(), before.end(), id) == before.end())
            found.push_back (std::make_shared<Handle> (id));
    before.clear();
}

double ProcessCost::NewThreads::cpuSeconds() const
{
    double sum = 0.0;
    FILETIME created, ended, kernel, user;
    for (const auto& thread : found)
        if (thread->handle != nullptr && GetThreadTimes (thread->handle, &created, &ended, &kernel, &user))
            sum += toSeconds (kernel, user);
    return sum;
}
